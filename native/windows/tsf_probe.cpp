#include "tsf_probe.h"
#include "identity.h"
#include "platform.h"
#include <msctf.h>
#include <richedit.h>
#include <wrl/client.h>
#include <stdexcept>
#include <sstream>
#include <fstream>

namespace gray {
namespace {
using Microsoft::WRL::ComPtr;
void Check(HRESULT result, const char* operation) {
  if (FAILED(result)) { std::ostringstream error; error << operation << ": 0x" << std::hex << static_cast<unsigned long>(result); throw std::runtime_error(error.str()); }
}
void Need(bool condition, const char* operation) { if (!condition) throw std::runtime_error(operation); }
void Pump(DWORD milliseconds) {
  const auto until = GetTickCount64()+milliseconds;
  do {
    MSG message{};
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&message); DispatchMessageW(&message); }
    Sleep(5);
  } while (GetTickCount64() < until);
}
void Key(ITfKeystrokeMgr* keys, UINT key) {
  BYTE state[256]{}; SetKeyboardState(state);
  const LPARAM detail = 1 | (static_cast<LPARAM>(MapVirtualKeyW(key, MAPVK_VK_TO_VSC)) << 16);
  BOOL tested = FALSE, eaten = FALSE;
  Check(keys->TestKeyDown(key, detail, &tested), "TestKeyDown");
  if (!tested) { std::ostringstream error; error << "registered_TSF_did_not_handle_key: " << key; throw std::runtime_error(error.str()); }
  Check(keys->KeyDown(key, detail, &eaten), "KeyDown");
  Need(!!eaten, "TSF_key_not_consumed");
  Pump(15);
  const auto up = detail | (static_cast<LPARAM>(3) << 30);
  tested = FALSE;
  Check(keys->TestKeyUp(key, up, &tested), "TestKeyUp");
  if (tested) Check(keys->KeyUp(key, up, &eaten), "KeyUp");
  Pump(15);
}
void Type(ITfKeystrokeMgr* keys, const std::string& text) { for (unsigned char c : text) Key(keys, c >= 'a' && c <= 'z' ? c-'a'+'A' : c); }
std::wstring Text(HWND control) {
  auto length = SendMessageW(control, WM_GETTEXTLENGTH, 0, 0);
  std::wstring value(length+1, L'\0'); SendMessageW(control, WM_GETTEXT, value.size(), reinterpret_cast<LPARAM>(value.data())); value.resize(length); return value;
}
std::vector<std::wstring> Candidates(ITfUIElementMgr* manager) {
  ComPtr<IEnumTfUIElements> list;
  Check(manager->EnumUIElements(&list), "EnumUIElements");
  for (;;) {
    ComPtr<ITfUIElement> element; ULONG fetched = 0;
    if (list->Next(1, &element, &fetched) != S_OK || !fetched) return {};
    ComPtr<ITfCandidateListUIElement> candidates;
    if (FAILED(element.As(&candidates))) continue;
    UINT count = 0; Check(candidates->GetCount(&count), "GetCount");
    std::vector<std::wstring> result;
    for (UINT i = 0; i < count; ++i) { BSTR value = nullptr; Check(candidates->GetString(i, &value), "GetString"); result.emplace_back(value, SysStringLen(value)); SysFreeString(value); }
    if (!result.empty()) return result;
  }
}
}

nlohmann::json CheckInstalledTSF(const std::filesystem::path& package, const std::filesystem::path& data,
    const std::function<void(HWND, const std::filesystem::path&)>& capture) {
  Check(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED), "CoInitializeEx");
  ComPtr<ITfThreadMgr> manager;
  Check(CoCreateInstance(CLSID_TF_ThreadMgr, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&manager)), "CreateThreadMgr");
  TfClientId client = TF_CLIENTID_NULL; Check(manager->Activate(&client), "ActivateThreadMgr");
  HMODULE rich_edit = LoadLibraryExW(L"Msftedit.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
  Need(rich_edit != nullptr, "RichEdit_unavailable");
  HWND window = CreateWindowExW(0, L"STATIC", L"Gray-IME · 隔离输入验证", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 50, 50, 760, 360, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
  HWND edit = CreateWindowExW(WS_EX_CLIENTEDGE, MSFTEDIT_CLASS, L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_MULTILINE, 20, 20, 700, 220, window, nullptr, GetModuleHandleW(nullptr), nullptr);
  Need(window && edit, "test_editor_creation_failed");
  SendMessageW(edit, EM_SETEDITSTYLE, SES_USECTF, SES_USECTF);
  // 只激活本线程所属的隔离桌面窗口，绝不调用 SwitchDesktop。
  SetForegroundWindow(window); SetActiveWindow(window); SetFocus(edit); Pump(100);
  Need(GetFocus() == edit, "private_editor_focus_failed");
  HKL previous_layout = GetKeyboardLayout(0);
  HKL layouts[64]{}; const int count = GetKeyboardLayoutList(64, layouts);
  for (int i = 0; i < count; ++i) if (LOWORD(reinterpret_cast<ULONG_PTR>(layouts[i])) == Language) { ActivateKeyboardLayout(layouts[i], 0); break; }
  ComPtr<ITfInputProcessorProfileMgr> profiles;
  Check(CoCreateInstance(CLSID_TF_InputProcessorProfiles, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&profiles)), "CreateProfiles");
  Check(profiles->ActivateProfile(TF_PROFILETYPE_INPUTPROCESSOR, Language, TextServiceCLSID, TextServiceProfile, nullptr, TF_IPPMF_FORPROCESS), "ActivateGrayIME");
  Pump(200);
  TF_INPUTPROCESSORPROFILE active{};
  Check(profiles->GetActiveProfile(GUID_TFCAT_TIP_KEYBOARD, &active), "GetActiveProfile");
  Need(IsEqualCLSID(active.clsid, TextServiceCLSID), "different_TSF_is_active");
  auto module = GetModuleHandleW(L"grayimex64.dll"); wchar_t module_path[32768]{};
  Need(module && GetModuleFileNameW(module, module_path, 32768) && std::filesystem::equivalent(module_path, package/L"grayimex64.dll"), "installed_TSF_module_not_loaded");
  ComPtr<ITfDocumentMgr> document; Check(manager->GetFocus(&document), "GetDocumentFocus"); Need(document != nullptr, "RichEdit_has_no_TSF_context");
  Check(manager->SetFocus(document.Get()),"SetDocumentFocus");
  ComPtr<ITfKeystrokeMgr> keys; Check(manager.As(&keys), "GetKeystrokeMgr");
  ComPtr<ITfUIElementMgr> elements; Check(manager.As(&elements), "GetUIElementMgr");
  CLSID foreground{}; const auto foreground_result = keys->GetForeground(&foreground);
  wchar_t foreground_text[40]{}; StringFromGUID2(foreground,foreground_text,40);
  ComPtr<ITfContext> context; Check(document->GetTop(&context),"GetTopContext");
  auto compartment = [](IUnknown* source,REFGUID guid) {
    ComPtr<ITfCompartmentMgr> compartments; ComPtr<ITfCompartment> value;
    VARIANT result{};
    if (source && SUCCEEDED(source->QueryInterface(IID_PPV_ARGS(&compartments))) && SUCCEEDED(compartments->GetCompartment(guid,&value)) && SUCCEEDED(value->GetValue(&result)) && result.vt==VT_I4) return result.lVal;
    return LONG(-1);
  };
  BOOL thread_focus=FALSE; manager->IsThreadFocus(&thread_focus);
  std::ofstream(data/L"tsf-state.json") << nlohmann::json{{"foreground_hr",foreground_result},{"foreground",UTF8(foreground_text)},{"thread_focus",!!thread_focus},{"keyboard_open",compartment(manager.Get(),GUID_COMPARTMENT_KEYBOARD_OPENCLOSE)},{"keyboard_disabled",compartment(context.Get(),GUID_COMPARTMENT_KEYBOARD_DISABLED)},{"empty_context",compartment(context.Get(),GUID_COMPARTMENT_EMPTYCONTEXT)}}.dump();
  Type(keys.Get(), "nihao"); Key(keys.Get(), VK_SPACE); Pump(100);
  Need(Text(edit) == L"你好", "TSF_RichEdit_commit_failed");
  Type(keys.Get(), "liushim");
  auto local = Candidates(elements.Get()); Need(!local.empty(), "TSF_candidates_missing");
  auto result = local; const auto until = GetTickCount64()+4500;
  while ((result.size() < 2 || result[1] != L"流式喵") && GetTickCount64() < until) { Pump(20); result = Candidates(elements.Get()); }
  Need(result.size() > 1 && result[0] == local[0] && result[1] == L"流式喵", "TSF_streamed_candidates_failed");
  capture(window, data/L"tsf-editor-candidates.png");
  Key(keys.Get(), '2'); Pump(100);
  const auto committed = Text(edit); Need(committed == L"你好流式喵", "TSF_streamed_selection_commit_failed");
  capture(window, data/L"tsf-editor-committed.png");
  HWND password = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_PASSWORD, 20, 260, 360, 28, window, nullptr, GetModuleHandleW(nullptr), nullptr);
  Need(password != nullptr, "password_control_creation_failed");
  SetFocus(password); Pump(50);
  BOOL eaten = FALSE; Check(keys->TestKeyDown('A', 1, &eaten), "PasswordTestKeyDown");
  Need(!eaten, "password_control_must_bypass_IME");
  nlohmann::json report{{"check","registered_TSF_RichEdit"},{"module",UTF8(module_path)},{"commit",UTF8(committed)},{"password_bypassed",true},{"candidates",nlohmann::json::array()}};
  for (const auto& value : result) report["candidates"].push_back(UTF8(value));
  DestroyWindow(window);
  profiles->DeactivateProfile(TF_PROFILETYPE_INPUTPROCESSOR, Language, TextServiceCLSID, TextServiceProfile, nullptr, TF_IPPMF_FORPROCESS);
  ActivateKeyboardLayout(previous_layout, 0);
  document.Reset(); elements.Reset(); keys.Reset(); profiles.Reset(); manager->Deactivate(); manager.Reset();
  FreeLibrary(rich_edit); CoUninitialize();
  return report;
}
}
