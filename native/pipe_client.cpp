#include "pipe_client.h"
#include <array>
#include <memory>
#include <stdexcept>
#include <string>

namespace gray {
namespace {
void WriteAll(HANDLE handle, const char* data, DWORD size) {
  while (size) {
    DWORD written = 0;
    if (!WriteFile(handle, data, size, &written, nullptr) || !written) throw std::runtime_error("pipe_write_failed");
    data += written;
    size -= written;
  }
}
void ReadAll(HANDLE handle, char* data, DWORD size) {
  while (size) {
    DWORD read = 0;
    if (!ReadFile(handle, data, size, &read, nullptr) || !read) throw std::runtime_error("pipe_read_failed");
    data += read;
    size -= read;
  }
}
}

PipeClient::PipeClient(const std::wstring& name) : owner_(GetCurrentThreadId()) {
  const auto path = L"\\\\.\\pipe\\" + name;
  if (!WaitNamedPipeW(path.c_str(), 5000)) throw std::runtime_error("pipe_unavailable");
  handle_ = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                        SECURITY_SQOS_PRESENT | SECURITY_ANONYMOUS, nullptr);
  if (handle_ == INVALID_HANDLE_VALUE) throw std::runtime_error("pipe_open_failed");
  MSG message{};
  PeekMessageW(&message, nullptr, 0, 0, PM_NOREMOVE);
}

PipeClient::~PipeClient() {
  if (worker_.joinable()) {
    CancelSynchronousIo(worker_.native_handle());
    worker_.join();
  }
  if (handle_ != INVALID_HANDLE_VALUE) CloseHandle(handle_);
}

void PipeClient::SendAsync(Json request) {
  if (worker_.joinable()) throw std::runtime_error("request_already_pending");
  worker_ = std::thread([this, request = std::move(request)] {
    const auto post = [this](Json value) {
      auto result = std::make_unique<Json>(std::move(value));
      // 读取线程只投递消息，所有引擎调用仍在 owner_ 所属线程执行。
      if (!PostThreadMessageW(owner_, kResultMessage, 0, reinterpret_cast<LPARAM>(result.get()))) return false;
      result.release();
      return true;
    };
    try {
      auto body = request.dump();
      if (body.size() > 6 * 1024 * 1024) throw std::runtime_error("request_too_large");
      DWORD size = static_cast<DWORD>(body.size());
      WriteAll(handle_, reinterpret_cast<const char*>(&size), sizeof(size));
      WriteAll(handle_, body.data(), size);
      for (;;) {
        ReadAll(handle_, reinterpret_cast<char*>(&size), sizeof(size));
        if (!size || size > 6 * 1024 * 1024) throw std::runtime_error("invalid_response_size");
        body.resize(size);
        ReadAll(handle_, body.data(), size);
        auto result = Json::parse(body);
        const bool partial = result.value("status", "") == "partial";
        if (!post(std::move(result))) return;
        if (!partial) break;
      }
    } catch (const std::exception& error) {
      post({{"status", "transport_error"}, {"error", error.what()}});
    }
  });
}

Json PipeClient::Wait(const std::function<void(const Json&)>& on_partial) {
  MSG message{};
  while (GetMessageW(&message, nullptr, 0, 0) > 0) {
    if (message.message == kResultMessage) {
      std::unique_ptr<Json> result(reinterpret_cast<Json*>(message.lParam));
      if (result->value("status", "") == "partial") {
        if (on_partial) on_partial(*result);
        continue;
      }
      worker_.join();
      return *result;
    }
    TranslateMessage(&message);
    DispatchMessageW(&message);
  }
  throw std::runtime_error("message_loop_stopped");
}

void PipeClient::Disconnect() {
  if (worker_.joinable()) throw std::runtime_error("disconnect_with_pending_request");
  if (handle_ != INVALID_HANDLE_VALUE) CloseHandle(handle_);
  handle_ = INVALID_HANDLE_VALUE;
}
}
