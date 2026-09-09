#include "assist_task.h"
#include <chrono>
#include <stdexcept>

namespace gray {
namespace {
void Transfer(HANDLE pipe, char* data, DWORD size, bool write, const std::atomic_bool& cancelled) {
  while (size) {
    if (cancelled.load()) throw std::runtime_error("cancelled");
    DWORD transferred = 0;
    bool ok = write ? !!WriteFile(pipe, data, size, &transferred, nullptr) : !!ReadFile(pipe, data, size, &transferred, nullptr);
    if (!ok || !transferred) throw std::runtime_error("pipe_disconnected");
    data += transferred;
    size -= transferred;
  }
}
}
AssistTask::AssistTask(const std::wstring& pipe, Json request, Callback callback) : state_(std::make_shared<State>()) {
  worker_ = std::thread([state = state_, pipe, request = std::move(request), callback = std::move(callback)] {
    HANDLE handle = INVALID_HANDLE_VALUE;
    try {
      const auto path = L"\\\\.\\pipe\\" + pipe;
      const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
      while (!state->cancelled.load() && std::chrono::steady_clock::now() < deadline) {
        handle = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, SECURITY_SQOS_PRESENT | SECURITY_ANONYMOUS, nullptr);
        if (handle != INVALID_HANDLE_VALUE) break;
        WaitNamedPipeW(path.c_str(), 50);
        Sleep(25);
      }
      if (handle == INVALID_HANDLE_VALUE) throw std::runtime_error("helper_unavailable");
      auto payload = request.dump();
      if (payload.size() > 6*1024*1024) throw std::runtime_error("request_too_large");
      DWORD size = static_cast<DWORD>(payload.size());
      Transfer(handle, reinterpret_cast<char*>(&size), sizeof(size), true, state->cancelled);
      Transfer(handle, payload.data(), size, true, state->cancelled);
      for (;;) {
        Transfer(handle, reinterpret_cast<char*>(&size), sizeof(size), false, state->cancelled);
        if (!size || size > 6*1024*1024) throw std::runtime_error("invalid_response_size");
        payload.resize(size);
        Transfer(handle, payload.data(), size, false, state->cancelled);
        auto response = Json::parse(payload);
        if (response.value("id", "") != request.value("id", "")) throw std::runtime_error("response_id_mismatch");
        const bool partial = response.value("status", "") == "partial";
        if (!state->cancelled.load()) callback(std::move(response));
        if (!partial) break;
      }
    } catch (const std::exception& error) {
      if (!state->cancelled.load()) callback({{"version", 1}, {"id", request.value("id", "")}, {"status", "transport_error"}, {"error", error.what()}});
    }
    if (handle != INVALID_HANDLE_VALUE) CloseHandle(handle);
    state->done.store(true);
  });
}
void AssistTask::Cancel() {
  state_->cancelled.store(true);
  if (worker_.joinable()) CancelSynchronousIo(worker_.native_handle());
}
AssistTask::~AssistTask() {
  Cancel();
  if (worker_.joinable()) worker_.join();
}
}
