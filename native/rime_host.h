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
  ~RimeHost();
  RimeHost(const RimeHost&) = delete;
  RimeHost& operator=(const RimeHost&) = delete;
  void SetInput(const std::string& input);
  std::vector<Candidate> Candidates();
  Json PredictRequest(const std::string& context);
  bool Apply(const Json& response);
  std::string Select(size_t index);
  std::string Space();
  void Freeze();
  void ChangeFocus();
  int FinishAndExportLearning(const std::filesystem::path& file);
  std::string Version() const;
 private:
  void CheckThread() const;
  std::string ReadCommit();
  void Invalidate();
  std::string GetInput() const;
  RimeApi* api_ = nullptr;
  RimeSessionId session_ = 0;
  std::thread::id owner_;
  std::string data_, logs_;
  uint64_t revision_ = 0, focus_ = 1;
  int64_t input_event_ms_ = 0, deadline_ms_ = 0;
  int last_sequence_ = 0;
  bool frozen_ = false;
  Json active_, candidates_;
  Json accepted_suggestions_ = Json::array();
  std::unordered_map<std::string, Candidate> origins_;
};
}
