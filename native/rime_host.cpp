#include "rime_host.h"
#include <rime_levers_api.h>
#include <chrono>
#include <sstream>
#include <stdexcept>

namespace gray {
namespace {
int64_t NowMS() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}
bool SafeField(const std::string& value) { return value.find_first_of("\n\r\t") == std::string::npos; }
}

RimeHost::RimeHost(const std::filesystem::path& data, const std::filesystem::path& logs)
    : owner_(std::this_thread::get_id()), data_(data.u8string()), logs_(logs.u8string()) {
  api_ = rime_get_api();
  if (!RIME_API_AVAILABLE(api_, set_input)) throw std::runtime_error("unsupported_rime_api");
  RIME_STRUCT(RimeTraits, traits);
  traits.shared_data_dir = data_.c_str();
  traits.user_data_dir = data_.c_str();
  traits.log_dir = logs_.c_str();
  traits.app_name = "rime.gray-probe";
  traits.distribution_name = "Gray-IME probe";
  traits.distribution_code_name = "gray-probe";
  traits.distribution_version = "0.1";
  traits.min_log_level = 2;
  const char* modules[] = {"default", "lua", nullptr};
  traits.modules = modules;
  api_->setup(&traits);
  api_->initialize(&traits);
  api_->start_maintenance(true);
  api_->join_maintenance_thread();
  session_ = api_->create_session();
  if (!session_ || !api_->select_schema(session_, "gray_probe")) throw std::runtime_error("rime_schema_failed");
}

RimeHost::RimeHost(RimeApi* api, RimeSessionId session)
    : api_(api), session_(session), owns_engine_(false), owner_(std::this_thread::get_id()) {}

RimeHost::~RimeHost() {
  if (owns_engine_) {
    if (session_) api_->destroy_session(session_);
    if (api_) api_->finalize();
  }
}

void RimeHost::CheckThread() const {
  if (owner_ != std::this_thread::get_id()) throw std::runtime_error("wrong_engine_thread");
}

void RimeHost::Invalidate() {
  ++revision_;
  active_ = nullptr;
  accepted_suggestions_ = Json::array();
  last_sequence_ = 0;
  frozen_ = false;
  input_event_ms_ = NowMS();
}

void RimeHost::SetInput(const std::string& input) {
  CheckThread();
  Invalidate();
  api_->clear_composition(session_);
  api_->set_property(session_, "gray_prediction", "");
  if (!api_->set_input(session_, input.c_str())) throw std::runtime_error("set_input_failed");
}

std::string RimeHost::GetInput() const {
  const char* input = api_->get_input(session_);
  return input ? input : "";
}

std::vector<Candidate> RimeHost::Candidates() {
  CheckThread();
  RIME_STRUCT(RimeContext, context);
  if (!api_->get_context(session_, &context)) throw std::runtime_error("get_context_failed");
  std::vector<Candidate> result;
  try {
    char buffer[65536]{};
    api_->get_property(session_, "gray_candidate_spans", buffer, sizeof(buffer));
    auto spans = Json::parse(buffer);
    if (spans.size() < static_cast<size_t>(context.menu.num_candidates)) throw std::runtime_error("candidate_metadata_missing");
    for (int i = 0; i < context.menu.num_candidates; ++i) {
      const auto& candidate = context.menu.candidates[i];
      result.push_back({candidate.text, candidate.comment ? candidate.comment : "", spans[i].at("start"), spans[i].at("end"), spans[i].at("kind"), spans[i].at("native_index")});
    }
  } catch (...) { api_->free_context(&context); throw; }
  api_->free_context(&context);
  return result;
}

void RimeHost::InputChanged() {
  CheckThread();
  Invalidate();
  api_->set_property(session_, "gray_prediction", "cleared");
}

Json RimeHost::PredictRequest(const std::string& context, int timeout_ms) {
  CheckThread();
  api_->set_property(session_, "gray_prediction", "cleared");
  accepted_suggestions_ = Json::array();
  last_sequence_ = 0;
  const auto local = Candidates();
  RIME_STRUCT(RimeStatus, status);
  std::string schema;
  if (api_->get_status(session_, &status)) { schema = status.schema_id ? status.schema_id : ""; api_->free_status(&status); }
  active_ = {{"id", "snapshot-"+std::to_string(++revision_)}, {"session", std::to_string(session_)}, {"focus_epoch", focus_},
             {"composition_version", revision_}, {"candidate_version", revision_}, {"input", GetInput()},
             {"caret", api_->get_caret_pos(session_)}, {"schema", schema},
             {"scene", {{"target", "probe-window"}, {"epoch", focus_}, {"config", "fixture-v1"}}}};
  candidates_ = Json::array();
  origins_.clear();
  for (size_t i = 0; i < local.size(); ++i) {
    if (local[i].kind != "native") continue;
    const auto id = "c"+std::to_string(i);
    origins_.emplace(id, local[i]);
    candidates_.push_back({{"id", id}, {"text", local[i].text}, {"start", local[i].start}, {"end", local[i].end}});
  }
  deadline_ms_ = input_event_ms_ + timeout_ms;
  return {{"version", 1}, {"id", "request-"+std::to_string(revision_)}, {"kind", "predict"},
          {"deadline_unix_ms", deadline_ms_}, {"predict", {{"snapshot", active_}, {"candidates", candidates_}, {"context", context}}}};
}

bool RimeHost::Apply(const Json& response) {
  CheckThread();
  try {
    if (frozen_ || active_.is_null() || NowMS() > deadline_ms_ || response.value("version", 0) != 1 ||
        !response.contains("snapshot") || response.at("snapshot") != active_ ||
        response.at("snapshot").at("input") != GetInput() || response.at("snapshot").at("caret") != api_->get_caret_pos(session_)) return false;
    const auto status = response.value("status", "");
    if (status != "ok" && status != "partial") { active_ = nullptr; return false; }
    const auto suggestions = response.value("suggestions", Json::array());
    const int sequence = response.value("sequence", 0);
    if (!suggestions.is_array() || suggestions.size() > 8 || sequence != static_cast<int>(suggestions.size())) return false;
    if (sequence <= last_sequence_) { if (status == "ok") active_ = nullptr; return false; }
    for (size_t i = 0; i < accepted_suggestions_.size(); ++i) {
      if (suggestions[i] != accepted_suggestions_[i]) return false;
    }
    const auto input = GetInput();
    if (!SafeField(input)) return false;
    std::ostringstream payload;
    payload << input;
    for (const auto& suggestion : suggestions) {
      const auto id = suggestion.value("candidate_id", std::string{});
      const bool has_proposal = suggestion.contains("proposal") && !suggestion.at("proposal").is_null();
      if ((!id.empty()) == has_proposal) return false;
      int start = candidates_.empty() ? 0 : candidates_[0].at("start").get<int>();
      int end = static_cast<int>(api_->get_caret_pos(session_));
      int native_index = -1;
      std::string kind, text, code;
      if (!id.empty()) {
        const auto found = origins_.find(id);
        if (found == origins_.end()) return false;
        kind = "existing";
        text = found->second.text;
        start = found->second.start;
        end = found->second.end;
        native_index = found->second.native_index;
      } else {
        const auto& proposal = suggestion.at("proposal");
        kind = "new";
        text = proposal.at("text").get<std::string>();
        for (const auto& syllable : proposal.at("syllables")) {
          if (!code.empty()) code += ' ';
          code += syllable.get<std::string>();
        }
      }
      if (text.empty() || !SafeField(text) || !SafeField(code)) return false;
      payload << '\n' << start << '\t' << end << '\t' << kind << '\t' << text << '\t' << code << '\t' << native_index;
    }
    const auto before = Candidates();
    // 每个完整建议到达后更新有效前缀，不等待流式数组结束，也不发送按键。
    api_->set_property(session_, "gray_prediction", payload.str().c_str());
    const auto after = Candidates();
    if (!before.empty() && (after.empty() || before[0].text != after[0].text || before[0].start != after[0].start || before[0].end != after[0].end)) throw std::runtime_error("local_first_changed");
    accepted_suggestions_ = suggestions;
    last_sequence_ = sequence;
    if (status == "ok") active_ = nullptr;
    if (before.size() != after.size()) return true;
    for (size_t i = 0; i < before.size(); ++i) {
      if (before[i].text != after[i].text || before[i].comment != after[i].comment || before[i].start != after[i].start || before[i].end != after[i].end || before[i].native_index != after[i].native_index) return true;
    }
    return false;
  } catch (const Json::exception&) {
    // 不完整的模型或管道数据不能使本地输入进程退出。
    return false;
  }
}

std::string RimeHost::ReadCommit() {
  RIME_STRUCT(RimeCommit, commit);
  if (!api_->get_commit(session_, &commit)) return "";
  std::string text = commit.text ? commit.text : "";
  api_->free_commit(&commit);
  return text;
}

std::string RimeHost::Select(size_t index) {
  CheckThread();
  frozen_ = true;
  if (!api_->select_candidate_on_current_page(session_, index)) throw std::runtime_error("native_selection_failed");
  Invalidate();
  return ReadCommit();
}

std::string RimeHost::Space() {
  CheckThread();
  frozen_ = true;
  api_->process_key(session_, ' ', 0);
  Invalidate();
  return ReadCommit();
}

void RimeHost::Freeze() { CheckThread(); frozen_ = true; }
void RimeHost::ChangeFocus() {
  CheckThread();
  ++focus_;
  Invalidate();
  api_->set_property(session_, "gray_prediction", "cleared");
}

int RimeHost::FinishAndExportLearning(const std::filesystem::path& file) {
  CheckThread();
  // 先结束本探针持有的会话，让词典管理器独占读取自己的测试数据库。
  api_->destroy_session(session_);
  session_ = 0;
  auto* module = api_->find_module("levers");
  if (!module || !module->get_api) throw std::runtime_error("levers_unavailable");
  auto* levers = reinterpret_cast<RimeLeversApi*>(module->get_api());
  return levers->export_user_dict("gray_probe", file.u8string().c_str());
}

std::string RimeHost::Version() const { return api_->get_version(); }
}
