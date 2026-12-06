#pragma once
#include <shobjidl.h>
#include <wrl/client.h>
#include <fstream>
#include "../windows/assist_task.h"
#include "../windows/platform.h"

namespace gray {
inline std::filesystem::path SettingsFileDialog(HWND owner, bool save, bool personal = false) {
  Microsoft::WRL::ComPtr<IFileDialog> dialog;
  const auto cls = save ? CLSID_FileSaveDialog : CLSID_FileOpenDialog;
  if (FAILED(CoCreateInstance(cls,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&dialog))))
    throw std::runtime_error("无法打开文件选择窗口");
  DWORD flags=0; dialog->GetOptions(&flags);
  dialog->SetOptions(flags | FOS_FORCEFILESYSTEM | (save ? FOS_OVERWRITEPROMPT : FOS_FILEMUSTEXIST));
  const COMDLG_FILTERSPEC filters[]={{personal ? L"Gray-IME 个人模型 (*.dpapi)" : L"Gray-IME 配置 (*.json)",personal ? L"*.dpapi" : L"*.json"}};
  dialog->SetFileTypes(1,filters); dialog->SetDefaultExtension(personal ? L"dpapi" : L"json");
  dialog->SetTitle(personal ? (save ? L"导出个人模型" : L"导入个人模型") : (save ? L"导出 Gray-IME 配置" : L"导入 Gray-IME 配置"));
  if (save) dialog->SetFileName(personal ? L"Gray-IME-personalization.dpapi" : L"Gray-IME-settings.json");
  const auto shown=dialog->Show(owner);
  if (shown==HRESULT_FROM_WIN32(ERROR_CANCELLED)) return {};
  Microsoft::WRL::ComPtr<IShellItem> item;
  PWSTR name=nullptr;
  if (FAILED(shown) || FAILED(dialog->GetResult(&item)) || FAILED(item->GetDisplayName(SIGDN_FILESYSPATH,&name)))
    throw std::runtime_error("无法读取所选文件路径");
  std::filesystem::path path(name); CoTaskMemFree(name); return path;
}

inline Json ReadSettingsFile(const std::filesystem::path& path) {
  std::ifstream input(path,std::ios::binary | std::ios::ate);
  const auto size=input.tellg();
  if (!input || size<=0 || size>128*1024) throw std::runtime_error("配置文件为空、不可读取或超过 128 KiB");
  std::string content(static_cast<size_t>(size),'\0'); input.seekg(0);
  if (!input.read(content.data(),size)) throw std::runtime_error("配置文件读取失败");
  auto document=Json::parse(content);
  if (!document.is_object() || document.value("format","")!="gray-ime-settings" || document.value("version",0)!=1 ||
      !document.contains("options") || !document["options"].is_object() || !document.contains("appearance"))
    throw std::runtime_error("不是受支持的 Gray-IME 配置文件");
  return document;
}

inline void WriteSettingsFile(const std::filesystem::path& path,const Json& document) {
  const auto content=document.dump(2)+"\n";
  auto temporary=path; temporary+=L"."+std::to_wstring(GetCurrentProcessId())+L"."+std::to_wstring(GetTickCount64())+L".tmp";
  auto file=CreateFileW(temporary.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
  if (file==INVALID_HANDLE_VALUE) throw std::runtime_error("无法写入所选目录");
  DWORD written=0;
  const bool complete=WriteFile(file,content.data(),static_cast<DWORD>(content.size()),&written,nullptr) && written==content.size() && FlushFileBuffers(file);
  CloseHandle(file);
  if (!complete || !MoveFileExW(temporary.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
    DeleteFileW(temporary.c_str()); throw std::runtime_error("导出文件写入失败");
  }
}
}
