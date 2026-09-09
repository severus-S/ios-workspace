#pragma once
#include <windows.h>
#include <stdexcept>
#include <string>

namespace gray {
// 后台验证可显式选择独立实例；正常安装不设置此环境变量。
inline std::wstring InstanceSuffix() {
  wchar_t value[65]{};
  auto length = GetEnvironmentVariableW(L"GRAY_IME_INSTANCE", value, 65);
  if (!length) return {};
  if (length >= 65) throw std::runtime_error("invalid_instance_name");
  for (auto c : std::wstring(value)) {
    if (!(c >= L'a' && c <= L'z') && !(c >= L'A' && c <= L'Z') && !(c >= L'0' && c <= L'9') && c != L'-' && c != L'_') throw std::runtime_error("invalid_instance_name");
  }
  return L"-" + std::wstring(value);
}
}
