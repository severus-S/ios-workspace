#pragma once
#include <windows.h>
#include <filesystem>

namespace gray {
inline std::filesystem::path InstalledDirectory(const std::filesystem::path& fallback) {
  // 私有桌面探针和显式隔离实例继续使用自己的程序目录。
  if (GetEnvironmentVariableW(L"GRAY_IME_INSTANCE",nullptr,0) || GetEnvironmentVariableW(L"GRAY_IME_DATA_DIR",nullptr,0)) return fallback;
  HKEY key=nullptr;
  if (RegOpenKeyExW(HKEY_LOCAL_MACHINE,L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\Gray-IME",0,KEY_READ|KEY_WOW64_64KEY,&key)!=ERROR_SUCCESS) return fallback;
  wchar_t path[32768]{};DWORD bytes=sizeof(path);
  const auto result=RegGetValueW(key,nullptr,L"InstallLocation",RRF_RT_REG_SZ,nullptr,path,&bytes);
  RegCloseKey(key);
  std::error_code error;
  if (result==ERROR_SUCCESS && path[0] && std::filesystem::is_regular_file(std::filesystem::path(path)/L"GrayIMEServer.exe",error)) return path;
  return fallback;
}
}
