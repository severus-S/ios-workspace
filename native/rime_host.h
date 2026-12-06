#pragma once
#include <rime_api.h>
#include <json.hpp>
#include <filesystem>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace gray {
using Json = nlohmann::json;
struct Candidate {
  std::string text;
  std::string comment;
  int start;
  int end;
  std::string kind;
  int native_index;
};

class RimeHost {
 public:
  RimeHost(const std::filesystem::path& data, const std::filesystem::path& logs);
  // 前端持有真实会话，引擎生命周期仍由前端管理。
  RimeHost(RimeApi* api, RimeSessionId session);
  ~RimeHost();
  RimeHost(const RimeHost&) = delete;
  RimeHost& operator=(const RimeHost&) = delete;
  void SetInput(const std::string& input);
  std::vector<Candidate> Candidates();
  Json PredictRequest(const std::string& context, int timeout_ms = 3000, bool allow_corrections = true, bool allow_associations = false,
                      bool cloud_first = false);
  void InputChanged(bool local = false);
  bool Apply(const Json& response);
  bool Expire();
  std::string Select(size_t index);
  std::string Space();
  bool NextPage();
  void Freeze();
  void ChangeFocus();
  int FinishAndExportLearning(const std::filesystem::path& file);
  std::string Version() const;
  std::string GetInput() const;
  std::string Preview() const;
  Json Diagnostics() const;
  void SetLocalPool(int limit, bool allow_corrections = true);
  Json RankCandidates();
  std::string RankPrefix(int start);
  bool ApplyRank(const Json& pool, const Json& order);
  Json SelectedRank(int page_index);
 private:
  void CheckThread() const;
  std::string ReadCommit();
  void Invalidate();
  bool RevertPrediction();
  std::vector<Candidate> NativeCandidates();
  RimeApi* api_ = nullptr;
  RimeSessionId session_ = 0;
  bool owns_engine_ = true;
  std::thread::id owner_;
  std::string data_, logs_;
  uint64_t revision_ = 0, focus_ = 1;
  int64_t input_event_ms_ = 0, deadline_ms_ = 0;
  int last_sequence_ = 0;
  uint64_t last_applied_revision_ = 0;
  bool frozen_ = false;
  bool cloud_first_ = false;
  Json active_, candidates_;
  Json accepted_suggestions_ = Json::array();
  std::vector<char> rank_metadata_;
};
}
