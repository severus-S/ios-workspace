#pragma once
#include <windows.h>
#include <deque>
#include <functional>
#include <future>
#include <mutex>
#include <stdexcept>

namespace gray {
// 消息只用于唤醒队列，不接收其他进程传来的指针。
class DispatchQueue {
 public:
  void Bind(HWND window, UINT message) { window_ = window; message_ = message; owner_ = GetCurrentThreadId(); }
  bool Post(std::function<void()> action) {
    std::lock_guard lock(mutex_);
    if (closed_) return false;
    actions_.push_back(std::move(action));
    return PostMessageW(window_, message_, 0, 0) != FALSE;
  }
  void Invoke(std::function<void()> action) {
    if (GetCurrentThreadId() == owner_) { action(); return; }
    auto task = std::make_shared<std::packaged_task<void()>>(std::move(action));
    auto completed = task->get_future();
    if (!Post([task] { (*task)(); })) throw std::runtime_error("dispatch_closed");
    completed.get();
  }
  void Drain() {
    for (;;) {
      std::function<void()> action;
      { std::lock_guard lock(mutex_); if (closed_ || actions_.empty()) return; action = std::move(actions_.front()); actions_.pop_front(); }
      action();
    }
  }
  void Close() { std::lock_guard lock(mutex_); closed_ = true; actions_.clear(); }
 private:
  std::mutex mutex_;
  std::deque<std::function<void()>> actions_;
  HWND window_ = nullptr;
  UINT message_ = 0;
  DWORD owner_ = 0;
  bool closed_ = false;
};
}
