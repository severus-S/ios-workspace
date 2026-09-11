#pragma once
#include "command_line.h"
#include <shlobj.h>
#include <filesystem>
#pragma comment(lib, "ole32.lib")

namespace gray {
inline bool RedirectedUserFiles() {
  // 显式测试目录不属于桌面用户实例，必须继续留在原来的隔离环境。
  if (GetEnvironmentVariableW(L"GRAY_IME_INSTANCE",nullptr,0) || GetEnvironmentVariableW(L"GRAY_IME_DATA_DIR",nullptr,0)) return false;
  PWSTR roaming=nullptr;
  if (FAILED(SHGetKnownFolderPath(FOLDERID_RoamingAppData,0,nullptr,&roaming))) return false;
  const auto probe=std::filesystem::path(roaming)/(L"gray-ime-view-"+std::to_wstring(GetCurrentProcessId())+L".tmp");
  CoTaskMemFree(roaming);
  HANDLE file=CreateFileW(probe.c_str(),GENERIC_READ|GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_DELETE,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_TEMPORARY|FILE_FLAG_DELETE_ON_CLOSE,nullptr);
  if (file==INVALID_HANDLE_VALUE) return false;
  wchar_t resolved[32768]{};
  const auto size=GetFinalPathNameByHandleW(file,resolved,32768,FILE_NAME_NORMALIZED);
  CloseHandle(file);
  if (!size || size>=32768) return false;
  // 子进程可能没有包身份，但仍继承 MSIX 文件虚拟化，按实际文件路径判断。
  const std::wstring physical(resolved);
  return physical.find(L"\\Packages\\")!=std::wstring::npos && physical.find(L"\\LocalCache\\Roaming\\")!=std::wstring::npos;
}
inline bool RelaunchOnDesktop(bool wait,DWORD& result) {
  if (!RedirectedUserFiles()) return false;
  wchar_t path[32768]{};
  const auto length=GetModuleFileNameW(nullptr,path,32768);
  if (!length || length>=32768) { result=ERROR_BAD_PATHNAME; return true; }
  const auto broker=std::filesystem::path(path).parent_path()/L"gray-desktop.exe";
  auto command=QuoteArgument(broker.wstring())+(wait?L" --wait ":L" --detach ")+QuoteArgument(path);
  const auto arguments=JoinArguments(CommandArguments());
  if (!arguments.empty()) command+=L" "+arguments;
  STARTUPINFOW startup{sizeof(startup)};startup.dwFlags=STARTF_USESHOWWINDOW;startup.wShowWindow=SW_HIDE;
  PROCESS_INFORMATION child{};
  if (!CreateProcessW(broker.c_str(),command.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,nullptr,&startup,&child)) { result=GetLastError();return true; }
  CloseHandle(child.hThread);WaitForSingleObject(child.hProcess,INFINITE);
  GetExitCodeProcess(child.hProcess,&result);CloseHandle(child.hProcess);return true;
}
}
