#include <windows.h>
#include <atlbase.h>
#include <atlcom.h>
#include <exdisp.h>
#include <shlobj.h>
#include <shlguid.h>
#include <shldisp.h>
#include <sddl.h>
#include "command_line.h"
#include <filesystem>

namespace {
struct Handle {
  HANDLE value=INVALID_HANDLE_VALUE;
  ~Handle() { if (value && value!=INVALID_HANDLE_VALUE) CloseHandle(value); }
};
struct Reply { DWORD error=0; DWORD exit_code=0; };

HRESULT Dispatch(const std::wstring& executable,const std::wstring& arguments) {
  CComPtr<IShellWindows> windows;auto result=windows.CoCreateInstance(CLSID_ShellWindows);
  CComPtr<IDispatch> desktop;CComVariant location(CSIDL_DESKTOP),empty;long handle=0;
  if (SUCCEEDED(result)) result=windows->FindWindowSW(&location,&empty,SWC_DESKTOP,&handle,SWFO_NEEDDISPATCH,&desktop);
  CComQIPtr<IServiceProvider> provider(desktop);CComPtr<IShellBrowser> browser;
  if (SUCCEEDED(result)) result=provider?provider->QueryService(SID_STopLevelBrowser,IID_PPV_ARGS(&browser)):E_NOINTERFACE;
  CComPtr<IShellView> view;if (SUCCEEDED(result)) result=browser->QueryActiveShellView(&view);
  CComPtr<IDispatch> background;if (SUCCEEDED(result)) result=view->GetItemObject(SVGIO_BACKGROUND,IID_PPV_ARGS(&background));
  CComQIPtr<IShellFolderViewDual> folder(background);CComPtr<IDispatch> application;
  if (SUCCEEDED(result)) result=folder?folder->get_Application(&application):E_NOINTERFACE;
  CComQIPtr<IShellDispatch2> shell(application);
  if (SUCCEEDED(result)) result=shell?shell->ShellExecute(CComBSTR(executable.c_str()),CComVariant(arguments.c_str()),CComVariant(std::filesystem::path(executable).parent_path().c_str()),CComVariant(L"open"),CComVariant(SW_HIDE)):E_NOINTERFACE;
  return result;
}

DWORD Worker(const std::vector<std::wstring>& args) {
  if (args.size()<4) return ERROR_BAD_ARGUMENTS;
  Handle pipe{CreateFileW(args[1].c_str(),GENERIC_WRITE,0,nullptr,OPEN_EXISTING,0,nullptr)};
  if (pipe.value==INVALID_HANDLE_VALUE) return GetLastError();
  auto command=gray::JoinArguments(args,3);
  STARTUPINFOW startup{sizeof(startup)};startup.dwFlags=STARTF_USESHOWWINDOW;startup.wShowWindow=SW_HIDE;
  PROCESS_INFORMATION child{};Reply reply;
  if (!CreateProcessW(args[3].c_str(),command.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,std::filesystem::path(args[3]).parent_path().c_str(),&startup,&child)) reply.error=GetLastError();
  else {
    CloseHandle(child.hThread);
    if (args[2]==L"--wait") { WaitForSingleObject(child.hProcess,INFINITE);GetExitCodeProcess(child.hProcess,&reply.exit_code); }
    CloseHandle(child.hProcess);
  }
  DWORD size=0;WriteFile(pipe.value,&reply,sizeof(reply),&size,nullptr);
  return reply.error?reply.error:reply.exit_code;
}

DWORD Launch(const std::vector<std::wstring>& args) {
  if (args.size()<2 || (args[0]!=L"--wait" && args[0]!=L"--detach") || !std::filesystem::path(args[1]).is_absolute()) return ERROR_BAD_ARGUMENTS;
  GUID id{};if (FAILED(CoCreateGuid(&id))) return ERROR_GEN_FAILURE;
  wchar_t identifier[40]{};StringFromGUID2(id,identifier,40);
  const std::wstring name=L"\\\\.\\pipe\\gray-ime-desktop-"+std::wstring(identifier);
  Handle token; if (!OpenProcessToken(GetCurrentProcess(),TOKEN_QUERY,&token.value)) return GetLastError();
  DWORD bytes=0;GetTokenInformation(token.value,TokenUser,nullptr,0,&bytes);std::vector<BYTE> buffer(bytes);
  if (!GetTokenInformation(token.value,TokenUser,buffer.data(),bytes,&bytes)) return GetLastError();
  LPWSTR sid=nullptr;if (!ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER*>(buffer.data())->User.Sid,&sid)) return GetLastError();
  const auto acl=L"D:P(A;;GA;;;"+std::wstring(sid)+L")";LocalFree(sid);
  PSECURITY_DESCRIPTOR descriptor=nullptr;
  if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(acl.c_str(),SDDL_REVISION_1,&descriptor,nullptr)) return GetLastError();
  SECURITY_ATTRIBUTES security{sizeof(security),descriptor,FALSE};
  Handle pipe{CreateNamedPipeW(name.c_str(),PIPE_ACCESS_INBOUND|FILE_FLAG_OVERLAPPED|FILE_FLAG_FIRST_PIPE_INSTANCE,PIPE_TYPE_BYTE|PIPE_READMODE_BYTE|PIPE_WAIT|PIPE_REJECT_REMOTE_CLIENTS,1,0,sizeof(Reply),0,&security)};
  LocalFree(descriptor);if (pipe.value==INVALID_HANDLE_VALUE) return GetLastError();
  Handle event{CreateEventW(nullptr,TRUE,FALSE,nullptr)};if (!event.value) return GetLastError();
  OVERLAPPED operation{};operation.hEvent=event.value;
  if (!ConnectNamedPipe(pipe.value,&operation) && GetLastError()!=ERROR_IO_PENDING) return GetLastError();
  wchar_t self[32768]{};const auto length=GetModuleFileNameW(nullptr,self,32768);
  if (!length || length>=32768) return ERROR_BAD_PATHNAME;
  const auto dispatched=Dispatch(self,L"--worker "+gray::QuoteArgument(name)+L" "+gray::JoinArguments(args));
  if (FAILED(dispatched)) { CancelIoEx(pipe.value,nullptr);return static_cast<DWORD>(dispatched); }
  // 先确认桌面工作进程已接通，再等待真正的安装或部署退出码。
  if (WaitForSingleObject(event.value,15000)!=WAIT_OBJECT_0) { CancelIoEx(pipe.value,nullptr);return ERROR_TIMEOUT; }
  DWORD transferred=0;if (!GetOverlappedResult(pipe.value,&operation,&transferred,FALSE)) return GetLastError();
  Reply reply;ResetEvent(event.value);operation={};operation.hEvent=event.value;
  if (!ReadFile(pipe.value,&reply,sizeof(reply),&transferred,&operation)) {
    if (GetLastError()!=ERROR_IO_PENDING) return GetLastError();
    if (!GetOverlappedResult(pipe.value,&operation,&transferred,TRUE)) return GetLastError();
  }
  if (transferred!=sizeof(reply)) return ERROR_INVALID_DATA;
  return reply.error?reply.error:reply.exit_code;
}
}

int WINAPI wWinMain(HINSTANCE,HINSTANCE,PWSTR,int) {
  const auto args=gray::CommandArguments();
  if (!args.empty() && args[0]==L"--worker") return Worker(args);
  const auto initialized=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
  if (FAILED(initialized)) return static_cast<int>(initialized);
  const auto result=Launch(args);CoUninitialize();return result;
}
