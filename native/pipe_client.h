#pragma once
#include <windows.h>
#include <json.hpp>
#include <thread>
#include <functional>

namespace gray {
using Json = nlohmann::json;
class PipeClient {
 public:
  static constexpr UINT kResultMessage = WM_APP + 41;
  explicit PipeClient(const std::wstring& name);
  ~PipeClient();
  PipeClient(const PipeClient&) = delete;
  PipeClient& operator=(const PipeClient&) = delete;
  void SendAsync(Json request);
  Json Wait(const std::function<void(const Json&)>& on_partial = {});
  void Disconnect();
 private:
  HANDLE handle_ = INVALID_HANDLE_VALUE;
  DWORD owner_ = 0;
  std::thread worker_;
};
}
