#include <windows.h>
#include <msctf.h>
#include <wrl/client.h>
#include <iostream>
#include <json.hpp>
#include "identity.h"
#include "platform.h"

namespace {
std::wstring GUIDText(REFGUID value) { wchar_t text[40]{}; StringFromGUID2(value, text, 40); return text; }
std::wstring ServerPath(REGSAM view) {
  const auto key = L"Software\\Classes\\CLSID\\"+GUIDText(gray::TextServiceCLSID)+L"\\InprocServer32";
  HKEY handle = nullptr;
  if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, key.c_str(), 0, KEY_READ|view, &handle) != ERROR_SUCCESS) return {};
  wchar_t path[32768]{}; DWORD bytes = sizeof(path);
  RegGetValueW(handle, nullptr, nullptr, RRF_RT_REG_SZ, nullptr, path, &bytes); RegCloseKey(handle);
  return path;
}
}

int wmain(int argc, wchar_t** argv) {
  CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  Microsoft::WRL::ComPtr<ITfInputProcessorProfileMgr> profiles;
  HRESULT hr = CoCreateInstance(CLSID_TF_InputProcessorProfiles, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&profiles));
  if (FAILED(hr)) return 1;
  std::wstring command = argc > 1 ? argv[1] : L"--inspect";
  BOOL changed = TRUE;
  if (command == L"--enable" || command == L"--disable") {
    Microsoft::WRL::ComPtr<ITfInputProcessorProfiles> user_profiles;
    hr = profiles.As(&user_profiles);
    if (SUCCEEDED(hr)) hr = user_profiles->EnableLanguageProfile(gray::TextServiceCLSID,gray::Language,gray::TextServiceProfile,command == L"--enable");
    changed = SUCCEEDED(hr);
    const auto input = LoadLibraryExW(L"input.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    using Install = BOOL (WINAPI*)(LPCWSTR, DWORD);
    auto install = input ? reinterpret_cast<Install>(GetProcAddress(input, "InstallLayoutOrTip")) : nullptr;
    // 只改变本输入法的启用状态，不设置默认输入法或重建用户的语言列表。
    const auto profile = L"0x0804:"+GUIDText(gray::TextServiceCLSID)+GUIDText(gray::TextServiceProfile);
    changed = changed && install && install(profile.c_str(), command == L"--disable" ? 0x00000001 : 0);
    if (input) FreeLibrary(input);
  } else if (command != L"--inspect") { return 2; }
  TF_INPUTPROCESSORPROFILE profile{};
  hr = profiles->GetProfile(TF_PROFILETYPE_INPUTPROCESSOR, gray::Language, gray::TextServiceCLSID, gray::TextServiceProfile, nullptr, &profile);
  nlohmann::json report{{"registered",SUCCEEDED(hr)},{"enabled",SUCCEEDED(hr) && !!(profile.dwFlags & TF_IPP_FLAG_ENABLED)},
      {"enumerated_enabled",SUCCEEDED(hr) && !!(profile.dwFlags & TF_IPP_FLAG_ENABLED)},
      {"clsid",gray::UTF8(GUIDText(gray::TextServiceCLSID))},{"profile",gray::UTF8(GUIDText(gray::TextServiceProfile))},
      {"x64_dll",gray::UTF8(ServerPath(KEY_WOW64_64KEY))},{"x86_dll",gray::UTF8(ServerPath(KEY_WOW64_32KEY))},{"operation_ok",!!changed}};
  Microsoft::WRL::ComPtr<ITfInputProcessorProfiles> legacy;
  BOOL user_enabled = FALSE;
  if (SUCCEEDED(profiles.As(&legacy))) {
    if (SUCCEEDED(legacy->IsEnabledLanguageProfile(gray::TextServiceCLSID,gray::Language,gray::TextServiceProfile,&user_enabled))) report["enabled"] = !!user_enabled;
    CLSID default_class{}; GUID default_profile{};
    if (SUCCEEDED(legacy->GetDefaultLanguageProfile(gray::Language, GUID_TFCAT_TIP_KEYBOARD, &default_class, &default_profile))) report["default_clsid"] = gray::UTF8(GUIDText(default_class));
  }
  std::cout << report.dump() << '\n';
  legacy.Reset(); profiles.Reset(); CoUninitialize();
  return changed && (command == L"--inspect" || command == L"--disable" || user_enabled) ? 0 : 1;
}
