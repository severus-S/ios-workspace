#pragma once
#include "assist_task.h"
#include <chrono>
#include <condition_variable>
#include <deque>
#include <mutex>

namespace gray {
// The local path keeps one worker and one connection. Replacing the pending
// request never changes a Rime or TSF object from the worker thread.
class LocalRankPipe {
 public:
  using Clock = std::chrono::steady_clock;
  LocalRankPipe(const std::wstring& pipe) : path_(L"\\\\.\\pipe\\"+pipe), worker_([this]{ Run(); }) {}
  ~LocalRankPipe() {
    {
      std::lock_guard lock(mutex_);
      closing_ = true;
    }
    ready_.notify_one();
    worker_.join();
  }
  void Submit(Json request, Clock::time_point until, AssistTask::Callback callback, bool feedback = false) {
    {
      std::lock_guard lock(mutex_);
      Work task{std::move(request),until,std::move(callback)};
      if (feedback) {
        if (feedback_.size() >= 16) feedback_.pop_front();
        feedback_.push_back(std::move(task));
      } else latest_ = std::move(task);
    }
    ready_.notify_one();
  }
  void Cancel() {
    std::lock_guard lock(mutex_);
    latest_ = {};
  }
 private:
  struct Work { Json request; Clock::time_point until{}; AssistTask::Callback callback; };
  void Run() {
    HANDLE pipe = INVALID_HANDLE_VALUE, event = CreateEventW(nullptr,TRUE,FALSE,nullptr);
    if (!event) return;
    for (;;) {
      Work task;
      {
        std::unique_lock lock(mutex_);
        ready_.wait(lock,[this]{ return closing_ || latest_.callback || !feedback_.empty(); });
        if (closing_) break;
        if (latest_.callback) { task = std::move(latest_); latest_ = {}; }
        else { task = std::move(feedback_.front()); feedback_.pop_front(); }
      }
      Json response = {{"status","error"},{"error","local_pipe_unavailable"}};
      if (Clock::now() < task.until) {
        if (pipe == INVALID_HANDLE_VALUE) {
          pipe = CreateFileW(path_.c_str(),GENERIC_READ|GENERIC_WRITE,0,nullptr,OPEN_EXISTING,
                FILE_FLAG_OVERLAPPED|SECURITY_SQOS_PRESENT|SECURITY_ANONYMOUS,nullptr);
        }
        if (pipe != INVALID_HANDLE_VALUE) {
          try {
            std::string payload = task.request.dump();
            DWORD count = static_cast<DWORD>(payload.size());
            if (count > 512*1024) throw std::runtime_error("local_request_too_large");
            Transfer(pipe,event,reinterpret_cast<char*>(&count),sizeof(count),true,task.until);
            Transfer(pipe,event,payload.data(),count,true,task.until);
            Transfer(pipe,event,reinterpret_cast<char*>(&count),sizeof(count),false,task.until);
            if (!count || count > 512*1024) throw std::runtime_error("invalid_local_response");
            payload.resize(count);
            Transfer(pipe,event,payload.data(),count,false,task.until);
            response = Json::parse(payload);
            if (response.value("id","")!=task.request.value("id","")) throw std::runtime_error("local_response_mismatch");
          } catch (...) {
            CloseHandle(pipe); pipe = INVALID_HANDLE_VALUE;
            response = {{"status","error"},{"error","local_pipe_timeout_or_disconnect"}};
          }
        }
      } else response["error"] = "local_queue_deadline";
      if (task.callback) task.callback(std::move(response));
    }
    if (pipe != INVALID_HANDLE_VALUE) CloseHandle(pipe);
    CloseHandle(event);
  }
  static void Transfer(HANDLE pipe,HANDLE event,char* data,DWORD size,bool write,Clock::time_point until) {
    while (size) {
      const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(until-Clock::now()).count();
      if (remaining < 0) throw std::runtime_error("local_pipe_deadline");
      OVERLAPPED io{}; io.hEvent = event;
      ResetEvent(event);
      DWORD transferred = 0;
      const BOOL ok = write ? WriteFile(pipe,data,size,&transferred,&io) : ReadFile(pipe,data,size,&transferred,&io);
      if (!ok) {
        if (GetLastError()!=ERROR_IO_PENDING) throw std::runtime_error("local_pipe_closed");
        if (WaitForSingleObject(event,static_cast<DWORD>(remaining+1))!=WAIT_OBJECT_0) {
          CancelIoEx(pipe,&io);
          GetOverlappedResult(pipe,&io,&transferred,TRUE);
          throw std::runtime_error("local_pipe_deadline");
        }
        if (!GetOverlappedResult(pipe,&io,&transferred,FALSE)) throw std::runtime_error("local_pipe_closed");
      }
      if (!transferred) throw std::runtime_error("local_pipe_closed");
      data += transferred; size -= transferred;
    }
  }
  std::wstring path_;
  std::mutex mutex_;
  std::condition_variable ready_;
  Work latest_;
  std::deque<Work> feedback_;
  bool closing_ = false;
  std::thread worker_;
};
}
