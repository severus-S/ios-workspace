#pragma once
#include "assist_task.h"
#include "dispatch.h"
#include "../rime_host.h"
#include <map>
#include <memory>

namespace gray {
// 按键、计时和应用结果均由前端消息线程调用。
class PredictionController {
 public:
  PredictionController(RimeApi* api, const std::filesystem::path& directory);
  ~PredictionController();
  void Add(DWORD id, RimeSessionId session);
  void Remove(DWORD id);
  void Clear();
  void Focus(DWORD id, bool focused);
  void BeforeKey(DWORD id, int key, bool release, bool shortcut);
  void AfterKey(DWORD id, bool release);
  void Freeze(DWORD id);
  void Commit(DWORD id, const std::string& text);
  bool Refresh(DWORD id);
  void Reload();
 private:
  struct Session {
    RimeSessionId rime = 0;
    std::unique_ptr<RimeHost> engine;
    std::unique_ptr<AssistTask> task;
    Json pending;
    Json latest;
    std::wstring context;
    uint64_t generation = 0;
    ULONGLONG due = 0;
    bool changed_input = false;
  };
  void Cancel(Session& session);
  void Tick();
  void Start(DWORD id, Session& session);
  void ApplySchema(Session& session);
  void WriteDiagnostics(Session& session, const Json& response);
  static LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam);
  RimeApi* api_;
  HWND window_ = nullptr;
  DWORD active_ = 0;
  bool enabled_ = false;
  bool local_model_ = false;
  bool allow_corrections_ = true;
  int debounce_ms_ = 120, timeout_ms_ = 3000, context_chars_ = 512;
  int request_interval_ms_ = 1000;
  AssistTask* in_flight_ = nullptr;
  ULONGLONG last_start_ = 0;
  uint64_t requests_started_ = 0;
  std::filesystem::path directory_;
  uint64_t config_request_ = 0;
  std::wstring pipe_;
  std::shared_ptr<DispatchQueue> dispatch_;
  std::map<DWORD, Session> sessions_;
  std::vector<std::unique_ptr<AssistTask>> retired_;
};
}
