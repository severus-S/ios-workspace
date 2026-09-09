#include "prediction_controller.h"
#include "platform.h"
#include <algorithm>
#include <fstream>

namespace gray {
namespace { constexpr UINT kDispatch = WM_APP + 4211, kReload = WM_APP + 4212; }

PredictionController::PredictionController(RimeApi* api, const std::filesystem::path& directory)
    : api_(api), directory_(directory), pipe_(AssistPipeName()), dispatch_(std::make_shared<DispatchQueue>()) {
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
  if (state.task) { state.task->Cancel(); retired_.push_back(std::move(state.task)); }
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
    Cancel(found->second); found->second.context.clear(); found->second.engine->ChangeFocus();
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
  const bool editing = !shortcut && ((key >= 'a' && key <= 'z') || key == '\'' || key == 0xff08);
  if (!editing) Freeze(id);
  state.changed_input = editing;
  if (editing) state.engine->InputChanged();
  // 光标移动、粘贴或应用快捷键会使此前的上屏语境失效。
  if (shortcut || (key >= 0xff50 && key <= 0xff58)) state.context.clear();
}
void PredictionController::AfterKey(DWORD id, bool release) {
  if (release) return;
  auto found = sessions_.find(id); if (found == sessions_.end()) return;
  auto& state = found->second;
  if (enabled_ && active_ == id && state.changed_input && !api_->get_option(state.rime, "ascii_mode")) {
    auto input = api_->get_input(state.rime);
    if (input && *input) state.due = GetTickCount64() + debounce_ms_;
    if (!state.latest.is_null()) state.pending = state.latest;
  }
  state.changed_input = false;
}
void PredictionController::Commit(DWORD id, const std::string& text) {
  auto found = sessions_.find(id); if (found == sessions_.end()) return;
  auto& context = found->second.context;
  context += Wide(text);
  if (context.size() > static_cast<size_t>(context_chars_)) context.erase(0, context.size()-context_chars_);
  if (!context.empty() && context[0] >= 0xdc00 && context[0] <= 0xdfff) context.erase(0, 1);
}
void PredictionController::Start(DWORD id, Session& state) {
  state.due = 0;
  try {
    auto request = state.engine->PredictRequest(UTF8(state.context), timeout_ms_, allow_corrections_);
    const auto generation = ++state.generation;
    state.latest = nullptr; state.pending = nullptr;
    last_start_ = GetTickCount64(); ++requests_started_;
    auto dispatch = dispatch_;
    state.task = std::make_unique<AssistTask>(pipe_, std::move(request), [this, dispatch, id, generation](Json response) {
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
  if (active_ != id || found == sessions_.end() || found->second.pending.is_null()) return false;
  auto result = std::move(found->second.pending); found->second.pending = nullptr;
  // 只在客户端准备更新候选窗时修改引擎，避免显示与数字键索引之间存在轮询间隙。
  const bool changed = found->second.engine->Apply(result);
  if (result.value("preview", std::string{}).empty()) WriteDiagnostics(found->second, result);
  return changed;
}
void PredictionController::WriteDiagnostics(Session& state, const Json& response) {
  try {
    auto report = state.engine->Diagnostics();
    report["status"] = response.value("status", "error");
    report["error"] = response.value("error", "");
    report["format_rejections"] = response.value("rejections", Json::array());
    report["requests_started"] = requests_started_;
    report["minimum_interval_ms"] = request_interval_ms_;
    report["online_enabled"] = enabled_;
    const auto temporary = directory_/L"prediction-status.json.tmp";
    { std::ofstream file(temporary); file << report.dump(2) << '\n'; if (!file.good()) return; }
    MoveFileExW(temporary.c_str(),(directory_/L"prediction-status.json").c_str(),MOVEFILE_REPLACE_EXISTING);
  } catch (...) { }
}
void PredictionController::Tick() {
  if (in_flight_ && in_flight_->Done()) in_flight_ = nullptr;
  retired_.erase(std::remove_if(retired_.begin(), retired_.end(), [](auto& task) { return task->Done(); }), retired_.end());
  auto found = sessions_.find(active_);
  const auto now = GetTickCount64();
  if (!in_flight_ && found != sessions_.end() && found->second.due && now >= found->second.due && now >= last_start_ + request_interval_ms_) Start(active_, found->second);
}
void PredictionController::Reload() {
  const auto revision = ++config_request_; auto dispatch = dispatch_;
  retired_.push_back(std::make_unique<AssistTask>(pipe_, Json{{"version",1},{"kind","config_get"},{"id","frontend-config-"+std::to_string(revision)}},
      [this, dispatch, revision](Json response) {
        dispatch->Post([this, revision, response = std::move(response)] {
          if (revision != config_request_ || response.value("status", "") != "ok") return;
          const auto& options = response.at("config").at("options");
          enabled_ = options.value("enabled", false); debounce_ms_ = options.value("debounce_ms", 120);
          request_interval_ms_ = options.value("request_interval_ms",1000);
          allow_corrections_ = options.value("allow_corrections",true);
          local_model_ = options.value("local_model_enabled",false) && response.value("local_model",Json::object()).value("installed",false);
          timeout_ms_ = options.value("timeout_ms", 3000); context_chars_ = options.value("context_chars", 512);
          for (auto& [id, state] : sessions_) { Cancel(state); state.engine->Freeze(); state.context.clear(); ApplySchema(state); }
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
