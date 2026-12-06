#include "prediction_controller.h"
#include "platform.h"
#include <algorithm>
#include <fstream>
#include <chrono>

namespace gray {
namespace {
constexpr UINT kDispatch = WM_APP + 4211, kReload = WM_APP + 4212;
using Clock = LocalRankPipe::Clock;
double Milliseconds(Clock::duration d) { return std::chrono::duration<double,std::milli>(d).count(); }
int64_t Deadline(Clock::time_point limit) {
  const auto stamp = std::chrono::system_clock::now()+ (limit-Clock::now());
  return std::chrono::duration_cast<std::chrono::milliseconds>(stamp.time_since_epoch()).count()+1;
}
}

PredictionController::PredictionController(RimeApi* api, const std::filesystem::path& directory)
    : api_(api), directory_(directory), pipe_(AssistPipeName()), rank_pipe_(pipe_), dispatch_(std::make_shared<DispatchQueue>()) {
  WNDCLASSW cls{};
  cls.hInstance = GetModuleHandleW(nullptr); cls.lpfnWndProc = WindowProc; cls.lpszClassName = L"GrayIMEPredictionController";
  RegisterClassW(&cls);
  window_ = CreateWindowExW(0, cls.lpszClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, cls.hInstance, this);
  if (!window_) throw std::runtime_error("prediction_window_failed");
  dispatch_->Bind(window_, kDispatch);
  SetTimer(window_, 1, 25, nullptr);
  EnsureHelper(directory, pipe_);
  Reload();
}
PredictionController::~PredictionController() {
  dispatch_->Close();
  Clear();
  for (auto& task : retired_) task->Cancel();
  KillTimer(window_, 1); DestroyWindow(window_);
}
void PredictionController::Add(DWORD id, RimeSessionId session) {
  auto& state = sessions_[id];
  state.rime = session; state.engine = std::make_unique<RimeHost>(api_, session);
  ApplySchema(state);
  state.engine->SetLocalPool(ranking_mode_=="local" ? rank_pool_ : 0,allow_corrections_);
}
void PredictionController::ApplySchema(Session& state) {
  const auto input = api_->get_input(state.rime);
  if (input && *input) return;
  const std::string desired = local_model_ ? "gray_wanxiang" : "rime_ice";
  RIME_STRUCT(RimeStatus, status);
  bool differs = false;
  if (api_->get_status(state.rime,&status)) { differs = status.schema_id && desired != status.schema_id; api_->free_status(&status); }
  if (differs) { Cancel(state); state.engine->ChangeFocus(); api_->select_schema(state.rime,desired.c_str()); }
}
void PredictionController::Cancel(Session& state) {
  ++state.generation; state.due = 0; state.pending = nullptr; state.latest = nullptr;
  InvalidateContext(state);
  if (state.task) { state.task->Cancel(); retired_.push_back(std::move(state.task)); }
  CancelLocal(state);
}
void PredictionController::CancelLocal(Session& state) {
  if (state.rank_waiting) rank_pipe_.Cancel();
  state.rank_waiting = false; state.rank_started = false;
  state.rank_pool = nullptr; state.rank_result = nullptr;
}
void PredictionController::Remove(DWORD id) {
  auto found = sessions_.find(id); if (found == sessions_.end()) return;
  Cancel(found->second); sessions_.erase(found);
  if (active_ == id) active_ = 0;
}
void PredictionController::Clear() {
  for (auto& [id, state] : sessions_) Cancel(state);
  sessions_.clear(); active_ = 0;
}
void PredictionController::Focus(DWORD id, bool focused) {
  if (active_ && active_ != id) Freeze(active_);
  auto found = sessions_.find(id);
  if (found != sessions_.end()) {
    Cancel(found->second); found->second.engine->ChangeFocus();
    auto& state = found->second;
    state.receipt.clear(); state.selection = nullptr;
    state.rank_scope.clear(); state.rank_app.clear(); state.rank_text = {}; state.rank_trusted = false;
  }
  active_ = focused ? id : 0;
}
void PredictionController::Freeze(DWORD id) {
  auto found = sessions_.find(id); if (found == sessions_.end()) return;
  Cancel(found->second); found->second.engine->Freeze(); found->second.changed_input = false;
}
void PredictionController::BeforeKey(DWORD id, int key, bool release, bool shortcut) {
  if (release || key == 0) return;
  auto found = sessions_.find(id); if (found == sessions_.end()) return;
  // 连接可能晚于焦点通知建立；真实按键同样是当前输入会话的依据。
  // key=0 仅用于读取状态，不能把后台会话变成活动会话。
  if (key != 0 && active_ != id) Focus(id, true);
  auto& state = found->second;
  ApplySchema(state);
  if (ranking_mode_=="local") {
    state.key_time = Clock::now();
    state.previous_input = state.engine->GetInput();
    state.previous_caret = api_->get_caret_pos(state.rime);
    if (key!=0xff60) state.selection = nullptr; // TSF uses Select to collect an already-completed mouse commit.
    const bool editing = !shortcut && ((key >= 'a' && key <= 'z') || key == '\'' || key == 0xff08);
    if (!editing) {
      if (!shortcut && key == ' ') BeforeSelection(id,-1,true);
      else if (!shortcut && key >= '0' && key <= '9') BeforeSelection(id,key=='0' ? 9 : key-'1');
      else Freeze(id);
    }
    // Other keys can also change the composition. AfterKey compares Rime's state.
    return;
  }
  const bool editing = !shortcut && ((key >= 'a' && key <= 'z') || key == '\'' || key == 0xff08);
  if (!editing) Freeze(id);
  state.changed_input = editing;
  if (editing) { state.engine->InputChanged(); InvalidateContext(state); }
}
void PredictionController::AfterKey(DWORD id, bool release) {
  if (release) return;
  auto found = sessions_.find(id); if (found == sessions_.end()) return;
  auto& state = found->second;
  if (ranking_mode_=="local") {
    const auto input = state.engine->GetInput();
    if (active_ != id || (input==state.previous_input && api_->get_caret_pos(state.rime)==state.previous_caret)) return;
    Cancel(state);
    state.engine->InputChanged(true);
    state.receipt.clear();
    if (input.empty() || input.find_first_not_of("abcdefghijklmnopqrstuvwxyz'")!=std::string::npos ||
        api_->get_option(state.rime,"ascii_mode") || state.rank_scope=="protected") return;
    state.rank_deadline = state.key_time + std::chrono::milliseconds(rank_budget_);
    state.rank_pool = state.engine->RankCandidates();
    state.rime_ms = Milliseconds(Clock::now()-state.key_time);
    state.context_ms = 0;
    if (state.rank_pool.empty() || Clock::now()>=state.rank_deadline) return;
    state.rank_waiting = true;
    // Reuse the committed context during the composition. A new TSF context
    // is requested after a commit, a focus change, or an external edit.
    if (state.rank_scope=="ok" || state.rank_scope=="unavailable") StartLocal(id,state);
    return;
  }
  if (enabled_ && active_ == id && state.changed_input && !api_->get_option(state.rime, "ascii_mode")) {
    auto input = api_->get_input(state.rime);
    if (input && *input) state.due = GetTickCount64() + debounce_ms_;
    if (!state.latest.is_null()) state.pending = state.latest;
  }
  state.changed_input = false;
}
bool PredictionController::Waiting(DWORD id) const {
  const auto found = sessions_.find(id);
  return found!=sessions_.end() && found->second.rank_waiting;
}
void PredictionController::BeforeSelection(DWORD id,int index,bool implicit) {
  auto found = sessions_.find(id);
  if (found==sessions_.end()) return;
  auto& state = found->second;
  state.selection = nullptr;
  if (ranking_mode_=="local" && !state.receipt.empty() && !state.rank_waiting) {
    auto picked = state.engine->SelectedRank(index);
    if (picked.is_object()) {
      picked["receipt"] = state.receipt; picked["implicit"] = implicit;
      state.selection = std::move(picked);
    }
  }
  Freeze(id);
}
bool PredictionController::Commit(DWORD id, const std::string& text,const std::wstring& token) {
  auto found = sessions_.find(id); if (found == sessions_.end()) return ranking_mode_!="local";
  auto& state = found->second;
  const auto allowed = ranking_mode_!="local" || (state.rank_trusted && state.rank_scope=="ok"
      && text.find_first_of("0123456789")==std::string::npos);
  if (state.selection.is_object() && !token.empty() && state.selection.value("text","")==text) {
    state.selected_rank = state.selection.value("rank",0);
    while (staged_.size()>=16) staged_.erase(staged_.begin());
    staged_[token] = {Clock::now()+std::chrono::seconds(5),std::move(state.selection)};
  }
  state.selection = nullptr;
  state.receipt.clear();
  state.rank_scope.clear(); state.rank_app.clear(); state.rank_text = {}; state.rank_trusted = false;
  if (ranking_mode_=="local") {
    // A partial candidate can leave the remaining composition active. If
    // another ranking is pending, it must use the post-commit TSF context.
    ++state.generation; state.rank_started = false; state.rank_result = nullptr;
    rank_pipe_.Cancel();
  }
  InvalidateContext(state);
  return allowed;
}
void PredictionController::ExternalContextChange(DWORD id) {
  auto found = sessions_.find(id);
  if (found==sessions_.end() || ranking_mode_!="local") return;
  auto& state = found->second;
  ++state.generation;
  rank_pipe_.Cancel();
  InvalidateContext(state);
  state.rank_scope.clear(); state.rank_app.clear(); state.rank_text={}; state.rank_trusted=false;
  state.rank_result=nullptr; state.rank_started=false; state.receipt.clear();
}
bool PredictionController::ConfirmCommit(const std::wstring& message) {
  if (ranking_mode_!="local" || message.rfind(L"commit\t",0)!=0) return false;
  const auto end = message.find(L'\t',7);
  if (end==std::wstring::npos) return false;
  const auto token = message.substr(7,end-7);
  auto found = staged_.find(token);
  if (found==staged_.end()) return false;
  auto entry = std::move(found->second);
  staged_.erase(found);
  if (Clock::now()>=entry.expires || entry.selection.value("text","")!=UTF8(message.substr(end+1))) return false;
  entry.selection.erase("text");
  entry.selection.erase("rank");
  rank_pipe_.Submit({{"version",1},{"kind","rank_feedback"},{"id","feedback-"+UTF8(token)},{"rank_feedback",std::move(entry.selection)}},
                    Clock::now()+std::chrono::milliseconds(80),[](Json){},true);
  return true;
}
void PredictionController::InvalidateContext(Session& state) {
  state.context = {}; state.context_ready = false; state.context_requested = false;
  state.context_deadline = 0; state.context_status = "unavailable";
  state.context_token = (state.context_token % 65535) + 1;
}
DWORD PredictionController::ContextRequest(DWORD id) {
  const auto found = sessions_.find(id); const auto now = GetTickCount64();
  if (ranking_mode_=="local" && active_==id && found!=sessions_.end()) {
    auto& state = found->second;
    if (!state.rank_waiting || state.rank_started || state.context_requested || Clock::now()>=state.rank_deadline) return 0;
    state.context_requested = true;
    return (state.context_token<<16) | 0x8000 | static_cast<DWORD>(rank_context_+1);
  }
  if (!enabled_ || active_ != id || found == sessions_.end() || in_flight_) return 0;
  auto& state = found->second;
  if (!state.due || now < state.due || now < last_start_+request_interval_ms_ || state.context_requested || state.context_ready) return 0;
  state.context_requested = true; state.context_deadline = now+1000;
  return (state.context_token << 16) | static_cast<DWORD>(context_chars_+1);
}
void PredictionController::UpdateTextContext(DWORD id, DWORD token, const Json& context) {
  const auto found = sessions_.find(id);
  if (active_ != id || found == sessions_.end()) return;
  auto& state = found->second;
  if (ranking_mode_=="local") {
    if (!state.context_requested || state.context_token!=token || !state.rank_waiting) return;
    const auto status = context.value("status","unavailable");
    state.rank_scope = status=="ok" || status=="protected" ? status : "unavailable";
    state.rank_trusted = status=="ok" && context.value("learning_safe",false);
    state.rank_app = context.value("app","");
    if (status=="ok") state.rank_text = LimitTextContext(Wide(context.value("before","")),Wide(context.value("after","")),rank_context_);
    state.context_ms = Milliseconds(Clock::now()-state.key_time)-state.rime_ms;
    StartLocal(id,state);
    return;
  }
  if (!state.context_requested || state.context_token != token || !state.due) return;
  state.context_status = context.value("status", "unavailable");
  if (state.context_status == "ok") {
    state.context = LimitTextContext(Wide(context.value("before", "")),Wide(context.value("after", "")),context_chars_);
    state.context.truncated = state.context.truncated || context.value("truncated",false);
  }
  state.context_ready = true;
}
void PredictionController::StartLocal(DWORD id, Session& state) {
  if (state.rank_started || !state.rank_waiting) return;
  if (Clock::now()>=state.rank_deadline || state.rank_scope=="protected") return;
  state.rank_started = true;
  const auto generation = state.generation;
  const auto context = state.rank_scope=="ok" ? state.rank_text : TextContext{};
  const auto input = state.engine->GetInput();
  int span=static_cast<int>(input.size());
  for (const auto& candidate : state.rank_pool) span=(std::min)(span,candidate.value("start",0));
  const auto prefix=state.engine->RankPrefix(span);
  const auto before=LimitTextContext(context.before+Wide(prefix),context.after,rank_context_);
  state.context_status = state.rank_scope;
  auto dispatch = dispatch_;
  rank_pipe_.Submit({{"version",1},{"id","local-"+std::to_string(++rank_requests_)},{"kind","local_rank"},
      {"deadline_unix_ms",Deadline(state.rank_deadline)},{"local_rank",{{"composition",input},{"candidates",state.rank_pool},
      {"before",UTF8(before.before)},{"after",UTF8(before.after)},{"app",state.rank_app},
      {"trusted",state.rank_trusted},{"scope",state.rank_scope}}}}, state.rank_deadline,
    [this,dispatch,id,generation](Json response) {
      dispatch->Post([this,id,generation,response=std::move(response)]() mutable {
        const auto found = sessions_.find(id);
        if (found==sessions_.end() || active_!=id || found->second.generation!=generation || !found->second.rank_waiting) {
          ++stale_results_; return;
        }
        found->second.rank_result = std::move(response);
      });
    });
}
void PredictionController::Start(DWORD id, Session& state) {
  state.due = 0;
  try {
    auto request = state.engine->PredictRequest(UTF8(state.context.before), timeout_ms_, allow_corrections_, allow_associations_, cloud_first_);
    request["predict"]["context_after"] = UTF8(state.context.after);
    const auto generation = ++state.generation;
    state.latest = nullptr; state.pending = nullptr;
    last_start_ = GetTickCount64(); ++requests_started_;
    auto dispatch = dispatch_;
    auto snapshot = request["predict"]["snapshot"];
    state.task = std::make_unique<AssistTask>(pipe_, std::move(request), [this, dispatch, id, generation, snapshot = std::move(snapshot), cloud_first = cloud_first_](Json response) {
      // AssistTask 已核对请求 ID；连接中断时补回该请求的快照以回退候选。
      const auto status = response.value("status", "");
      if (cloud_first && (status == "transport_error" || status == "error")) {
        response["status"] = "error";
        if (!response.contains("snapshot")) response["snapshot"] = snapshot;
      }
      dispatch->Post([this, id, generation, response = std::move(response)]() mutable {
        auto found = sessions_.find(id);
        if (found != sessions_.end() && found->second.generation == generation && active_ == id) {
          const auto status = response.value("status", "");
          if (status == "partial" || status == "ok" || status == "error") {
            found->second.latest = response;
            found->second.pending = std::move(response);
          } else { WriteDiagnostics(found->second, response); }
        }
      });
    });
    in_flight_ = state.task.get();
  } catch (const std::exception& error) { state.engine->Freeze(); WriteDiagnostics(state,{{"status","error"},{"error",error.what()}}); }
}
bool PredictionController::Refresh(DWORD id) {
  auto found = sessions_.find(id);
  if (active_ != id || found == sessions_.end()) return false;
  if (ranking_mode_=="local") {
    auto& state = found->second;
    if (!state.rank_waiting) return false;
    if (state.rank_result.is_null() && state.rank_scope!="protected" && Clock::now()<state.rank_deadline) return false;
    const auto start = Clock::now();
    auto response = state.rank_result.is_object() ? std::move(state.rank_result) : Json::object();
    state.rank_result = nullptr;
    state.rank_waiting = false;
    const auto local = response.value("local_rank",Json::object());
    bool published = false;
    if (local.is_object() && response.value("status","")=="ok" && start<=state.rank_deadline) {
      try { published = state.engine->ApplyRank(state.rank_pool,local.value("order",Json::array())); } catch (...) {}
      if (published) state.receipt = local.value("receipt","");
    }
    if (!published) ++fallback_count_;
    const auto elapsed = Milliseconds(Clock::now()-state.key_time);
    publish_latencies_.push_back(elapsed);
    if (publish_latencies_.size()>120) publish_latencies_.pop_front();
    auto metrics = local.value("metrics",Json::object());
    std::vector<double> timings(publish_latencies_.begin(),publish_latencies_.end());
    std::sort(timings.begin(),timings.end());
    const auto delay = [&timings](size_t p){ return timings[(timings.size()*p+99)/100-1]; };
    metrics["status"] = published ? "ok" : "fallback";
    metrics["fallback_reason"] = published ? "" : response.value("error",state.rank_scope=="protected" ? "protected_scope" : "publish_deadline");
    metrics["candidate_pool_size"] = rank_pool_;
    metrics["rime_generation_ms"] = state.rime_ms;
    metrics["context_extraction_ms"] = state.context_ms;
    metrics["candidate_publish_ms"] = Milliseconds(Clock::now()-start);
    metrics["total_latency_ms"] = elapsed;
    metrics["latency_p50_ms"] = delay(50); metrics["latency_p95_ms"] = delay(95); metrics["latency_p99_ms"] = delay(99);
    metrics["fallback_count"] = fallback_count_; metrics["stale_results_discarded"] = stale_results_;
    metrics["selected_candidate_rank"] = state.selected_rank;
    WriteDiagnostics(state,metrics);
    return true;
  }
  if (found->second.pending.is_null()) return found->second.engine->Expire();
  auto result = std::move(found->second.pending); found->second.pending = nullptr;
  // 只在客户端准备更新候选窗时修改引擎，避免显示与数字键索引之间存在轮询间隙。
  const bool changed = found->second.engine->Apply(result);
  const bool expired = found->second.engine->Expire();
  if (result.value("preview", std::string{}).empty()) WriteDiagnostics(found->second, result);
  return changed || expired;
}
void PredictionController::WriteDiagnostics(Session& state, const Json& response) {
  try {
    auto report = state.engine->Diagnostics();
    if (ranking_mode_=="local") {
      if (Clock::now()-last_diagnostics_<std::chrono::milliseconds(250)) return;
      last_diagnostics_ = Clock::now();
      report.update(response);
      report["model_format"] = "ORT";
    }
    report["ranking_mode"] = ranking_mode_;
    if (ranking_mode_=="local") report["tail_access"] = "rime_pagination";
    report["status"] = response.value("status", "error");
    report["error"] = response.value("error", "");
    report["format_rejections"] = response.value("rejections", Json::array());
    report["requests_started"] = requests_started_;
    report["minimum_interval_ms"] = request_interval_ms_;
    report["online_enabled"] = enabled_;
    report["local_model_enabled"] = local_model_;
    report["allow_associations"] = allow_associations_;
    report["server_pid"] = GetCurrentProcessId();
    report["program_directory"] = UTF8(ProgramDirectory().wstring());
    RIME_STRUCT(RimeStatus, status);
    if (api_->get_status(state.rime,&status)) {
      report["schema_id"] = status.schema_id ? status.schema_id : "";
      report["composing"] = !!status.is_composing;
      api_->free_status(&status);
    }
    RIME_STRUCT(RimeContext, context);
    if (api_->get_context(state.rime,&context)) {
      report["page_size"] = context.menu.page_size;
      report["visible_candidates"] = context.menu.num_candidates;
      api_->free_context(&context);
    }
    report["context_status"] = state.context_status;
    report["context_before_chars"] = CharacterOffsets(state.context.before).size()-1;
    report["context_after_chars"] = CharacterOffsets(state.context.after).size()-1;
    report["context_truncated"] = state.context.truncated;
    const auto temporary = directory_/L"prediction-status.json.tmp";
    { std::ofstream file(temporary); file << report.dump(2) << '\n'; if (!file.good()) return; }
    MoveFileExW(temporary.c_str(),(directory_/L"prediction-status.json").c_str(),MOVEFILE_REPLACE_EXISTING);
  } catch (...) { }
}
void PredictionController::Tick() {
  for (auto it=staged_.begin(); it!=staged_.end();) {
    if (Clock::now()>=it->second.expires) it=staged_.erase(it); else ++it;
  }
  if (in_flight_ && in_flight_->Done()) in_flight_ = nullptr;
  retired_.erase(std::remove_if(retired_.begin(), retired_.end(), [](auto& task) { return task->Done(); }), retired_.end());
  auto found = sessions_.find(active_);
  const auto now = GetTickCount64();
  if (!in_flight_ && found != sessions_.end() && found->second.due && now >= found->second.due && now >= last_start_ + request_interval_ms_) {
    auto& state = found->second;
    if (context_chars_ == 0) { state.context_status = "disabled"; Start(active_,state); }
    else if (state.context_ready && state.context_status == "ok") Start(active_,state);
    else if (state.context_ready || (state.context_deadline && now >= state.context_deadline)) {
      state.due = 0;
      WriteDiagnostics(state,{{"status","skipped"},{"error","text_context_"+state.context_status}});
    } else if (!state.context_deadline) state.context_deadline = now+1000;
  }
}
void PredictionController::Reload() {
  const auto revision = ++config_request_; auto dispatch = dispatch_;
  retired_.push_back(std::make_unique<AssistTask>(pipe_, Json{{"version",1},{"kind","config_get"},{"id","frontend-config-"+std::to_string(revision)}},
      [this, dispatch, revision](Json response) {
        dispatch->Post([this, revision, response = std::move(response)] {
          if (revision != config_request_ || response.value("status", "") != "ok") return;
          const auto& options = response.at("config").at("options");
          ranking_mode_ = options.value("ranking_mode",std::string("local"));
          enabled_ = ranking_mode_=="online" && options.value("enabled",false);
          const auto rank = options.value("ranking",Json::object());
          rank_pool_ = rank.value("pool",64); if (!rank_pool_) rank_pool_=64;
          rank_budget_ = rank.value("budget_ms",30); if (!rank_budget_) rank_budget_=30;
          rank_context_ = rank.value("context_chars",48); if (!rank_context_) rank_context_=48;
          debounce_ms_ = options.value("debounce_ms", 600);
          request_interval_ms_ = options.value("request_interval_ms",1000);
          allow_corrections_ = options.value("allow_corrections",true);
          allow_associations_ = options.value("allow_associations",true);
          cloud_first_ = options.value("cloud_first",false);
          local_model_ = options.value("local_model_enabled",false) && response.value("local_model",Json::object()).value("installed",false);
          timeout_ms_ = options.value("timeout_ms", 3000); context_chars_ = options.value("context_chars", 1000);
          staged_.clear();
          for (auto& [id, state] : sessions_) {
            Cancel(state); state.receipt.clear(); state.rank_scope.clear(); state.rank_text = {};
            state.engine->Freeze(); ApplySchema(state);
            state.engine->SetLocalPool(ranking_mode_=="local" ? rank_pool_ : 0,allow_corrections_);
          }
        });
      }));
}
LRESULT CALLBACK PredictionController::WindowProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
  auto self = reinterpret_cast<PredictionController*>(GetWindowLongPtrW(window, GWLP_USERDATA));
  if (message == WM_NCCREATE) { self = static_cast<PredictionController*>(reinterpret_cast<CREATESTRUCTW*>(lparam)->lpCreateParams); SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self)); }
  if (self) {
    if (message == kDispatch) { self->dispatch_->Drain(); return 0; }
    if (message == WM_TIMER) { self->Tick(); return 0; }
    if (message == kReload) { self->Reload(); return 0; }
  }
  return DefWindowProcW(window, message, wparam, lparam);
}
}
