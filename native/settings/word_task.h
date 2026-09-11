#pragma once
#include <WeaselIPC.h>
#include "../windows/assist_task.h"
#include "../windows/platform.h"

namespace gray {
inline Json ManageWords(const std::filesystem::path& directory,const std::wstring& command) {
  if (!WaitNamedPipeW(weasel::GetPipeName().c_str(),1500)) throw std::runtime_error("word_engine_unavailable");
  weasel::Client client;
  if (!client.Connect()) throw std::runtime_error("word_engine_unavailable");
  const auto request=Json{{"directory",directory.u8string()},{"command",UTF8(command)}}.dump();
  std::wstring response;
  if (!client.ManageLearning(Wide(request),response)) throw std::runtime_error("word_engine_unavailable");
  return Json::parse(UTF8(response));
}

// 使用输入引擎现有管道，由引擎线程独占读写学习库。
class WordTask {
 public:
  WordTask(std::filesystem::path directory,std::wstring command,std::function<void(Json)> callback) : state_(std::make_shared<State>()) {
    worker_=std::thread([state=state_,directory=std::move(directory),command=std::move(command),callback=std::move(callback)] {
      Json response;
      try { response=ManageWords(directory,command); }
      catch (const std::exception& error) { response={{"status","error"},{"error",error.what()}}; }
      if (!state->cancelled.load()) callback(std::move(response));
      state->done.store(true);
    });
  }
  ~WordTask() { state_->cancelled.store(true); if (worker_.joinable()) { CancelSynchronousIo(worker_.native_handle()); worker_.join(); } }
  bool Done() const { return state_->done.load(); }
 private:
  struct State { std::atomic_bool cancelled{false},done{false}; };
  std::shared_ptr<State> state_;
  std::thread worker_;
};
}
