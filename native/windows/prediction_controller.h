#pragma once
#include "assist_task.h"
#include "dispatch.h"
#include "local_rank_pipe.h"
#include "../rime_host.h"
#include "text_context.h"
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
  bool Commit(DWORD id, const std::string& text, const std::wstring& token);
  void ExternalContextChange(DWORD id);
  bool ConfirmCommit(const std::wstring& message);
  void BeforeSelection(DWORD id, int index, bool implicit = false);
  bool Waiting(DWORD id) const;
  bool Refresh(DWORD id);
  DWORD ContextRequest(DWORD id);
  void UpdateTextContext(DWORD id, DWORD token, const Json& context);
  void Reload();
 private:
  struct Session {
    RimeSessionId rime = 0;
    std::unique_ptr<RimeHost> engine;
    std::unique_ptr<AssistTask> task;
    Json pending;
    Json latest;
    TextContext context;
    std::string context_status = "unavailable";
    DWORD context_token = 0;
    bool context_ready = false, context_requested = false;
    ULONGLONG context_deadline = 0;
    uint64_t generation = 0;
    ULONGLONG due = 0;
    bool changed_input = false;
    std::string previous_input, rank_scope, rank_app, receipt;
    TextContext rank_text;
    size_t previous_caret = 0;
    Json rank_pool, rank_result, selection;
    bool rank_waiting = false, rank_started = false, rank_trusted = false;
    int selected_rank = 0;
    LocalRankPipe::Clock::time_point key_time{}, rank_deadline{};
    double rime_ms = 0, context_ms = 0;
  };
  void Cancel(Session& session);
  void Tick();
  void Start(DWORD id, Session& session);
  void ApplySchema(Session& session);
  void WriteDiagnostics(Session& session, const Json& response);
  void InvalidateContext(Session& session);
  void StartLocal(DWORD id, Session& state);
  void CancelLocal(Session& state);
  static LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam);
  RimeApi* api_;
  HWND window_ = nullptr;
  DWORD active_ = 0;
  bool enabled_ = false;
  std::string ranking_mode_ = "local";
  int rank_pool_ = 64, rank_budget_ = 30, rank_context_ = 48;
  bool local_model_ = false;
  bool allow_corrections_ = true;
  bool allow_associations_ = true;
  bool cloud_first_ = false;
  int debounce_ms_ = 600, timeout_ms_ = 3000, context_chars_ = 1000;
  int request_interval_ms_ = 1000;
  AssistTask* in_flight_ = nullptr;
  ULONGLONG last_start_ = 0;
  uint64_t requests_started_ = 0;
  std::filesystem::path directory_;
  uint64_t config_request_ = 0;
  std::wstring pipe_;
  LocalRankPipe rank_pipe_;
  std::shared_ptr<DispatchQueue> dispatch_;
  std::map<DWORD, Session> sessions_;
  std::vector<std::unique_ptr<AssistTask>> retired_;
  struct ConfirmedSelection { LocalRankPipe::Clock::time_point expires; Json selection; };
  std::map<std::wstring, ConfirmedSelection> staged_;
  uint64_t fallback_count_ = 0, stale_results_ = 0, rank_requests_ = 0;
  LocalRankPipe::Clock::time_point last_diagnostics_{};
  std::deque<double> publish_latencies_;
};
}
