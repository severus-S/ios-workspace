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
    const size_t start = static_cast<size_t>(context.menu.page_no) * context.menu.page_size;
    if (spans.size() < start+static_cast<size_t>(context.menu.num_candidates)) throw std::runtime_error("candidate_metadata_missing");
    for (int i = 0; i < context.menu.num_candidates; ++i) {
      const auto& candidate = context.menu.candidates[i];
      const auto& span = spans[start+i];
      result.push_back({candidate.text, candidate.comment ? candidate.comment : "", span.at("start"), span.at("end"), span.at("kind"), span.at("native_index")});
    }
  } catch (...) { api_->free_context(&context); throw; }
  api_->free_context(&context);
  return result;
}

void RimeHost::SetLocalPool(int limit,bool allow_corrections) {
  CheckThread();
  api_->set_property(session_,"gray_local_pool",std::to_string(limit).c_str());
  api_->set_property(session_,"gray_allow_corrections",allow_corrections ? "1" : "0");
}

Json RimeHost::RankCandidates() {
  CheckThread();
  RIME_STRUCT(RimeContext, context);
  if (api_->get_context(session_,&context)) api_->free_context(&context);
  if (rank_metadata_.empty()) rank_metadata_.resize(320*1024);
  if (!api_->get_property(session_,"gray_rank_candidates",rank_metadata_.data(),rank_metadata_.size())) return Json::array();
  auto rows = Json::parse(rank_metadata_.data(),nullptr,false);
  return rows.is_array() ? std::move(rows) : Json::array();
}

bool RimeHost::ApplyRank(const Json& pool, const Json& order) {
  CheckThread();
  if (frozen_ || !order.is_array() || order.empty() || pool.size()!=order.size() || pool.size()>128 || RankCandidates()!=pool) return false;
  bool used[128]{};
  std::string payload;
  for (const auto& value : order) {
    if (!value.is_number_integer()) return false;
    const int id = value.get<int>();
    if (id < 0 || static_cast<size_t>(id)>=pool.size() || used[id] || pool[id].value("id",-1)!=id) return false;
    used[id] = true;
    payload += std::to_string(id) + ",";
  }
  api_->set_property(session_,"gray_local_order",payload.c_str());
  if (RankCandidates()==pool) return true;
  api_->set_property(session_,"gray_local_order","cleared");
  return false;
}

std::string RimeHost::RankPrefix(int start) {
  CheckThread();
  if (start<=0) return {};
  RIME_STRUCT(RimeContext, context);
  if (!api_->get_context(session_,&context)) return {};
  const auto length=context.composition.sel_start;
  const std::string preedit=context.composition.preedit ? context.composition.preedit : "";
  api_->free_context(&context);
  return length>0 && static_cast<size_t>(length)<=preedit.size() ? preedit.substr(0,length) : std::string{};
}

Json RimeHost::SelectedRank(int page_index) {
  CheckThread();
  int page_number = 0, page_size = 0, count = 0;
  RIME_STRUCT(RimeContext, context);
  if (!api_->get_context(session_,&context)) return nullptr;
  if (page_index < 0) page_index = context.menu.highlighted_candidate_index;
  page_number = context.menu.page_no; page_size = context.menu.page_size; count = context.menu.num_candidates;
  api_->free_context(&context);
  if (page_number < 0 || page_index < 0 || page_index >= count || page_size <= 0 || page_number*page_size+count>384) return nullptr;
  try {
    const auto page = Candidates();
    const auto& chosen = page.at(page_index);
    if (chosen.native_index < 0) return nullptr;
    Json skipped = Json::array();
    for (int i=0; i<page_index && skipped.size()<12; ++i) {
      if (page[i].native_index>=0) skipped.push_back(page[i].native_index);
    }
    return {{"chosen",chosen.native_index},{"text",chosen.text},{"skipped",skipped},{"rank",page_number*page_size+page_index+1}};
  } catch (...) { return nullptr; }
}

void RimeHost::InputChanged(bool local) {
  CheckThread();
  ++revision_;
  if (cloud_first_) active_ = nullptr;
  frozen_ = false;
  input_event_ms_ = NowMS();
  if (!local) api_->set_property(session_, "gray_prediction", "cleared");
  api_->set_property(session_, "gray_local_order", "");
  api_->set_property(session_, "gray_preview", "");
}

std::vector<Candidate> RimeHost::NativeCandidates() {
  RIME_STRUCT(RimeContext, context);
  if (api_->get_context(session_, &context)) api_->free_context(&context);
  char buffer[65536]{};
  api_->get_property(session_, "gray_native_candidates", buffer, sizeof(buffer));
  const auto rows = Json::parse(buffer);
  std::vector<Candidate> result;
  for (const auto& row : rows) result.push_back({row.at("text"), row.value("comment", ""), row.at("start"), row.at("end"), "native", row.at("native_index")});
  return result;
}

std::string RimeHost::Preview() const {
  char buffer[1024]{}; api_->get_property(session_, "gray_preview", buffer, sizeof(buffer)); return buffer;
}
Json RimeHost::Diagnostics() const {
  char buffer[4096]{}; api_->get_property(session_, "gray_diagnostics", buffer, sizeof(buffer));
  try { return Json::parse(buffer); } catch (...) { return Json::object(); }
}

Json RimeHost::PredictRequest(const std::string& context, int timeout_ms, bool allow_corrections, bool allow_associations, bool cloud_first) {
  CheckThread();
  cloud_first_ = cloud_first;
  api_->set_property(session_, "gray_cloud_first", cloud_first ? "1" : "0");
  api_->set_property(session_, "gray_allow_corrections", allow_corrections ? "1" : "0");
  api_->set_property(session_, "gray_allow_associations", allow_associations ? "1" : "0");
  // 语义候选只用于发起请求时的输入；继续输入后不能靠放宽读音校验复用旧联想。
  const auto association_key = GetInput() + "\t" + std::to_string(api_->get_caret_pos(session_));
  api_->set_property(session_, "gray_association_input", association_key.c_str());
  accepted_suggestions_ = Json::array();
  last_sequence_ = 0;
  const auto local = NativeCandidates();
  RIME_STRUCT(RimeStatus, status);
  std::string schema;
  if (api_->get_status(session_, &status)) { schema = status.schema_id ? status.schema_id : ""; api_->free_status(&status); }
  active_ = {{"id", "snapshot-"+std::to_string(++revision_)}, {"session", std::to_string(session_)}, {"focus_epoch", focus_},
             {"composition_version", revision_}, {"candidate_version", revision_}, {"input", GetInput()},
             {"caret", api_->get_caret_pos(session_)}, {"schema", schema},
             {"scene", {{"target", "input-session-"+std::to_string(session_)}, {"epoch", focus_}, {"config", schema}}}};
  candidates_ = Json::array();
  for (size_t i = 0; i < local.size(); ++i) {
    if (local[i].kind != "native") continue;
    const auto id = "c"+std::to_string(i);
    candidates_.push_back({{"id", id}, {"text", local[i].text}, {"start", local[i].start}, {"end", local[i].end}});
  }
  const auto raw = GetInput();
  const auto caret = static_cast<size_t>(api_->get_caret_pos(session_));
  const auto start = local.empty() ? 0 : static_cast<size_t>(local.front().start);
  std::string prefix;
  RIME_STRUCT(RimeContext, composition);
  if (api_->get_context(session_, &composition)) {
    const std::string preedit = composition.composition.preedit ? composition.composition.preedit : "";
    if (start > 0 && composition.composition.sel_start > 0 && static_cast<size_t>(composition.composition.sel_start) <= preedit.size()) prefix = preedit.substr(0, composition.composition.sel_start);
    api_->free_context(&composition);
  }
  deadline_ms_ = NowMS() + timeout_ms;
  return {{"version", 1}, {"id", "request-"+std::to_string(revision_)}, {"kind", "predict"},
          {"deadline_unix_ms", deadline_ms_}, {"predict", {{"snapshot", active_}, {"candidates", candidates_}, {"context", context},
          {"pending_input", start <= caret && caret <= raw.size() ? raw.substr(start, caret-start) : raw}, {"composition_prefix", prefix}, {"allow_corrections", allow_corrections}, {"allow_associations", allow_associations}}}};
}

bool RimeHost::RevertPrediction() {
  active_ = nullptr;
  char payload[4096]{};
  api_->get_property(session_, "gray_prediction", payload, sizeof(payload));
  const bool changed = *payload || !Preview().empty();
  if (changed) {
    api_->set_property(session_, "gray_prediction", "cleared");
    api_->set_property(session_, "gray_preview", "");
  }
  return changed;
}

bool RimeHost::Expire() {
  CheckThread();
  return cloud_first_ && !frozen_ && !active_.is_null() && NowMS() > deadline_ms_ && RevertPrediction();
}

bool RimeHost::Apply(const Json& response) {
  CheckThread();
  try {
    if (frozen_ || active_.is_null() || NowMS() > deadline_ms_ || response.value("version", 0) != 1 ||
        !response.contains("snapshot") || response.at("snapshot") != active_ || GetInput().empty()) return false;
    const auto status = response.value("status", "");
    if (status != "ok" && status != "partial" && status != "error") return false;
    const auto suggestions = response.value("suggestions", Json::array());
    if (cloud_first_) {
      if (GetInput() != active_.at("input") || api_->get_caret_pos(session_) != active_.at("caret")) return false;
      if (status == "error" || (status == "ok" && suggestions.is_array() && suggestions.empty())) return RevertPrediction();
    }
    const int sequence = response.value("sequence", 0);
    if (!suggestions.is_array() || suggestions.size() > 8 || sequence < last_sequence_ || suggestions.size() < accepted_suggestions_.size()) return false;
    if (sequence == last_sequence_ && revision_ == last_applied_revision_) {
      // 缓存响应的终态可以和最后一条增量共用序号。
      if (cloud_first_ && status == "ok" && suggestions == accepted_suggestions_) active_ = nullptr;
      return false;
    }
    for (size_t i = 0; i < accepted_suggestions_.size(); ++i) {
      if (suggestions[i] != accepted_suggestions_[i]) return false;
    }
    const auto input = GetInput();
    if (!SafeField(input)) return false;
    std::ostringstream payload;
    payload << input;
    const auto current = NativeCandidates();
    const int start = current.empty() ? 0 : current.front().start;
    const int end = static_cast<int>(api_->get_caret_pos(session_));
    if (start >= end) return false;
    for (const auto& suggestion : suggestions) {
      const auto text = suggestion.at("text").get<std::string>();
      if (text.empty() || !SafeField(text)) return false;
      payload << '\n' << start << '\t' << end << '\t' << text;
    }
    const auto before = Candidates();
    const auto before_preview = Preview();
    auto preview = response.value("preview", std::string{});
    const auto requested_input = active_.at("input").get<std::string>();
    if (!SafeField(preview) || input.compare(0, requested_input.size(), requested_input) != 0) preview.clear();
    api_->set_property(session_, "gray_preview", preview.c_str());
    // 预览独立于可选候选，完整行才参与本地匹配和选词。
    if (!suggestions.empty() || status != "partial") api_->set_property(session_, "gray_prediction", payload.str().c_str());
    const auto after = Candidates();
    if (!cloud_first_ && !before.empty() && (after.empty() || before[0].text != after[0].text || before[0].start != after[0].start || before[0].end != after[0].end)) throw std::runtime_error("local_first_changed");
    accepted_suggestions_ = suggestions;
    last_sequence_ = sequence;
    last_applied_revision_ = revision_;
    if (cloud_first_ && status == "ok") active_ = nullptr;
    if (before_preview != preview) return true;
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

bool RimeHost::NextPage() {
  CheckThread();
  return api_->change_page(session_,false);
}

void RimeHost::Freeze() { CheckThread(); frozen_ = true; api_->set_property(session_, "gray_preview", ""); }
void RimeHost::ChangeFocus() {
  CheckThread();
  ++focus_;
  Invalidate();
  api_->set_property(session_, "gray_local_order", "");
  api_->set_property(session_, "gray_prediction", "cleared");
  api_->set_property(session_, "gray_preview", "");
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
