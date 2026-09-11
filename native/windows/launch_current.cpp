#include "install_directory.h"
#include <string>

int WINAPI wWinMain(HINSTANCE,HINSTANCE,PWSTR arguments,int) {
  wchar_t image[32768]{};const auto length=GetModuleFileNameW(nullptr,image,32768);
  if (!length || length>=32768) return ERROR_BAD_PATHNAME;
  const std::filesystem::path self(image),name=self.filename();
  if (name!=L"GrayIMEServer.exe" && name!=L"GrayIMEDeployer.exe" && name!=L"gray-settings.exe") return ERROR_INVALID_NAME;
  const auto target=gray::InstalledDirectory(self.parent_path())/name;
  if (_wcsicmp(target.c_str(),self.c_str())==0) return ERROR_FILE_NOT_FOUND;
  if (std::wstring(arguments)==L"--gray-target") {
    const auto output=target.wstring()+L"\r\n";
    const auto size=WideCharToMultiByte(CP_UTF8,0,output.data(),static_cast<int>(output.size()),nullptr,0,nullptr,nullptr);
    std::string utf8(size,'\0');WideCharToMultiByte(CP_UTF8,0,output.data(),static_cast<int>(output.size()),utf8.data(),size,nullptr,nullptr);
    DWORD written=0;WriteFile(GetStdHandle(STD_OUTPUT_HANDLE),utf8.data(),size,&written,nullptr);return 0;
  }
  // 保留原参数和工作目录，旧入口只转交给已注册的当前安装版本。
  auto command=L"\""+target.wstring()+L"\" "+arguments;
  STARTUPINFOW startup{sizeof(startup)};startup.dwFlags=STARTF_USESHOWWINDOW;startup.wShowWindow=SW_HIDE;
  PROCESS_INFORMATION process{};
  if (!CreateProcessW(target.c_str(),command.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,target.parent_path().c_str(),&startup,&process)) return GetLastError();
  CloseHandle(process.hThread);
  DWORD result=0;
  if (name==L"GrayIMEDeployer.exe") { WaitForSingleObject(process.hProcess,INFINITE);GetExitCodeProcess(process.hProcess,&result); }
  CloseHandle(process.hProcess);return result;
}
