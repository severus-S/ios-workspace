#pragma once
#include <windows.h>
#include <json.hpp>
#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <thread>

namespace gray {
using Json = nlohmann::json;
class AssistTask {
 public:
  using Callback = std::function<void(Json)>;
  AssistTask(const std::wstring& pipe, Json request, Callback callback);
  ~AssistTask();
  AssistTask(const AssistTask&) = delete;
  AssistTask& operator=(const AssistTask&) = delete;
  void Cancel();
  bool Done() const { return state_->done.load(); }
 private:
  struct State { std::atomic_bool cancelled{false}, done{false}; };
  std::shared_ptr<State> state_;
  std::thread worker_;
};
}
