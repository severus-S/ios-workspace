#pragma once
#include "platform.h"
#include <rime_api.h>
#include <objbase.h>
#include <stdexcept>

namespace gray {
// 独立引擎会话使切换方案、取消组合或后台重连不丢失已确认的学习记录。
class LearningJournal {
 public:
  explicit LearningJournal(RimeApi* api) : api_(api) {
    GUID id{}; wchar_t value[40]{};
    if (FAILED(CoCreateGuid(&id))) throw std::runtime_error("learning_identity_failed");
    StringFromGUID2(id,value,40); prefix_ = std::wstring(value+1,36);
    session_ = api_->create_session();
    if (!session_ || !api_->select_schema(session_,"gray_learning_internal")) {
      if (session_) api_->destroy_session(session_);
      throw std::runtime_error("learning_schema_unavailable");
    }
  }
  ~LearningJournal() { if (session_) api_->destroy_session(session_); }
  std::wstring Token() { return prefix_ + L"-" + std::to_wstring(++sequence_); }
  int Count(const std::wstring& text) {
    if (!Apply(L"count\tquery\t"+text)) return -1;
    char value[32]{}; api_->get_property(session_,"gray_learning_count",value,sizeof(value));
    return std::stoi(value);
  }
  std::wstring Manage(const std::wstring& command) {
    if (command.size()>1024 || command.find_first_of(L"\r\n")!=std::wstring::npos) return L"{\"status\":\"error\",\"error\":\"invalid_word_request\"}";
    api_->set_property(session_,"gray_word_result","");
    api_->set_property(session_,"gray_word_command","");
    const auto payload=UTF8(command);
    api_->set_property(session_,"gray_word_command",payload.c_str());
    char result[65536]{};
    api_->get_property(session_,"gray_word_result",result,sizeof(result));
    return Wide(result);
  }
  bool Apply(const std::wstring& command) {
    if (command.size()>1024 || command.find_first_of(L"\r\n")!=std::wstring::npos) return false;
    api_->set_property(session_,"gray_learning_result","");
    api_->set_property(session_,"gray_learning_command","");
    const auto payload=UTF8(command);
    api_->set_property(session_,"gray_learning_command",payload.c_str());
    char result[16]{};
    api_->get_property(session_,"gray_learning_result",result,sizeof(result));
    return std::string(result)=="ok";
  }
 private:
  RimeApi* api_;
  RimeSessionId session_=0;
  std::wstring prefix_;
  uint64_t sequence_=0;
};
}
