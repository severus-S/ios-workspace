#include <windows.h>
#include <commctrl.h>
#include <gdiplus.h>
#include <WeaselIPC.h>
#include <ResponseParser.h>
#include "windows/assist_task.h"
#include "windows/platform.h"
#include "windows/tsf_probe.h"
#include "windows/text_context.h"
#include "settings/word_task.h"
#include <chrono>
#include <fstream>
#include <future>
#include <iostream>
#include <stdexcept>

namespace {
using gray::Json;
void Require(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
struct Child {
  PROCESS_INFORMATION process{};
  ~Child() {
    // 只回收本探针在隔离桌面中创建的进程，异常时也不遗留测试窗口。
    if (process.hProcess && WaitForSingleObject(process.hProcess, 0) == WAIT_TIMEOUT) TerminateProcess(process.hProcess, 1);
    if (process.hThread) CloseHandle(process.hThread);
    if (process.hProcess) CloseHandle(process.hProcess);
  }
};
void Launch(const std::filesystem::path& program, const std::wstring& arguments, const std::wstring& desktop, Child& child) {
  auto command = gray::QuoteArgument(program.wstring()) + L" " + arguments;
  STARTUPINFOW startup{sizeof(startup)};
  startup.lpDesktop = const_cast<wchar_t*>(desktop.c_str());
  startup.dwFlags = STARTF_USESHOWWINDOW; startup.wShowWindow = SW_HIDE;
  Require(!!CreateProcessW(program.c_str(), command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, program.parent_path().c_str(), &startup, &child.process), "cannot_start_test_process");
}
Json Control(Json request) {
  static int sequence = 0;
  request["version"] = 1; request["id"] = "frontend-probe-" + std::to_string(++sequence);
  std::promise<Json> promise; auto result = promise.get_future();
  gray::AssistTask task(gray::AssistPipeName(), std::move(request), [&promise](Json response) { promise.set_value(std::move(response)); });
  Require(result.wait_for(std::chrono::seconds(8)) == std::future_status::ready, "control_timeout");
  auto response = result.get();
  if (response.value("status", "") != "ok") throw std::runtime_error(response.dump());
  return response;
}
struct Input {
  weasel::Client client;
  weasel::Context context;
  weasel::Status status;
  weasel::UIStyle style;
  std::wstring commit;
  std::wstring learning_id;
  std::wstring before, after;
  void Read() {
    commit.clear(); context.clear(); learning_id.clear();
    weasel::ResponseParser parser(&commit, &context, &status, nullptr, &style, &learning_id);
    Require(client.GetResponseData(std::ref(parser)), "invalid_frontend_response");
  }
  void Key(int key) {
    Require(client.ProcessKeyEvent(weasel::KeyEvent(key, 0)), "key_not_handled"); Read(); before+=commit;
    if (!commit.empty() && !learning_id.empty()) Require(client.UpdateLearning(L"commit\t"+learning_id+L"\t"+commit),"learning_commit_ack_failed");
  }
  void Type(const std::string& letters) { for (unsigned char c : letters) Key(c); }
  void Clear() { client.ClearComposition(); client.FocusOut(); client.FocusIn(); before.clear(); after.clear(); }
  void ProvideContext() {
    const auto request=client.ContextRequest();if (!request) return;
    const auto text=gray::LimitTextContext(before,after,(request&0x7fff)-1);
    Require(client.UpdateTextContext(request>>16,gray::Wide(Json{{"status","ok"},{"before",gray::UTF8(text.before)},{"after",gray::UTF8(text.after)},{"truncated",text.truncated},{"learning_safe",true},{"app","gray-frontend-probe.exe"}}.dump())),"context_ipc_failed");
  }
  Json Candidates() {
    Json result = Json::array();
    for (size_t i = 0; i < context.cinfo.candies.size(); ++i) result.push_back({{"text",gray::UTF8(context.cinfo.candies[i].str)},{"comment",gray::UTF8(context.cinfo.comments[i].str)}});
    return result;
  }
  bool Wait(const std::wstring& word, DWORD milliseconds = 5000) {
    const auto deadline = GetTickCount64()+milliseconds;
    while (GetTickCount64() < deadline) {
      Sleep(20);
      ProvideContext();
      if (!client.RefreshCandidates()) continue;
      Read();
      // 预览也会触发刷新，必须等目标词真正成为 AI 候选，不能命中原有本地词。
      for (size_t i = 0; i < context.cinfo.candies.size(); ++i)
        if (context.cinfo.candies[i].str == word && context.cinfo.comments[i].str.find(L"AI") != std::wstring::npos) return true;
    }
    return false;
  }
};

void CaptureWindow(HWND window, const std::filesystem::path& file) {
  RECT rect{}; GetWindowRect(window, &rect);
  HDC source = GetDC(window); HDC memory = CreateCompatibleDC(source);
  HBITMAP bitmap = CreateCompatibleBitmap(source, rect.right-rect.left, rect.bottom-rect.top);
  auto previous = SelectObject(memory, bitmap);
  bool captured = !!PrintWindow(window, memory, 2);
  SelectObject(memory, previous); DeleteDC(memory); ReleaseDC(window, source);
  Require(captured, "settings_capture_failed");
  Gdiplus::GdiplusStartupInput startup;
  ULONG_PTR token = 0; Require(Gdiplus::GdiplusStartup(&token, &startup, nullptr) == Gdiplus::Ok, "image_encoder_failed");
  {
    Gdiplus::Bitmap image(bitmap, nullptr);
    UINT count = 0, bytes = 0; Gdiplus::GetImageEncodersSize(&count, &bytes);
    std::vector<BYTE> encoders(bytes);
    auto records = reinterpret_cast<Gdiplus::ImageCodecInfo*>(encoders.data());
    Gdiplus::GetImageEncoders(count, bytes, records);
    bool saved = false;
    for (UINT i = 0; i < count; ++i) if (wcscmp(records[i].MimeType, L"image/png") == 0) saved = image.Save(file.c_str(), &records[i].Clsid, nullptr) == Gdiplus::Ok;
    Require(saved, "settings_capture_save_failed");
  }
  DeleteObject(bitmap); Gdiplus::GdiplusShutdown(token);
}

void CheckEmojiSelection(Input& input,Json& report) {
  for (const auto key : {'1',' ','2'}) {
    input.Clear();input.Type("jsj");const auto local=input.Candidates();
    const auto until=GetTickCount64()+1800;bool preview=false;
    while (GetTickCount64()<until) {
      input.ProvideContext();
      if (input.client.RefreshCandidates()) {input.Read();preview=preview || !input.context.aux.str.empty();}
      Sleep(10);
    }
    const auto displayed=input.Candidates();
    Require(displayed.size()>1 && displayed[0]["text"]==local[0]["text"],"emoji_changed_local_first");
    const auto expected=displayed[key=='2' ? 1 : 0]["text"].get<std::string>();
    input.Key(key);
    report["checks"].push_back({{"check","emoji_display_matches_selection"},{"key",std::string(1,key)},{"displayed",displayed},{"expected",expected},{"committed",gray::UTF8(input.commit)},{"preview_seen",preview}});
    Require(gray::UTF8(input.commit)==expected,"displayed_candidate_did_not_match_commit");
  }
}

void CheckSettings(const std::filesystem::path& package, const std::filesystem::path& data, const std::wstring& desktop, Json& report) {
  Child settings;
  Launch(package/L"gray-settings.exe", L"--data-dir "+gray::QuoteArgument(data.wstring())+L" --pipe "+gray::QuoteArgument(gray::AssistPipeName()), desktop, settings);
  HWND window = nullptr;
  const auto deadline = GetTickCount64()+8000;
  while (!window && GetTickCount64() < deadline) { window = FindWindowW(L"GrayIMESettingsWindow", nullptr); Sleep(30); }
  Require(window != nullptr, "settings_window_missing");
  DWORD owner = 0; GetWindowThreadProcessId(window, &owner);
  Require(owner == settings.process.dwProcessId, "unexpected_settings_window");
  auto field = [window](int id) { return GetDlgItem(window, id); };
  wchar_t url[4096]{};
  while (GetTickCount64() < deadline) { SendMessageW(field(102), WM_GETTEXT, 4096, reinterpret_cast<LPARAM>(url)); if (*url) break; Sleep(30); }
  Require(*url != 0, "settings_did_not_load");
  SendMessageW(window, WM_COMMAND, MAKEWPARAM(106, BN_CLICKED), reinterpret_cast<LPARAM>(field(106)));
  while (SendMessageW(field(105), CB_GETCOUNT, 0, 0) != 2 && GetTickCount64() < deadline) Sleep(30);
  Require(SendMessageW(field(105), CB_GETCOUNT, 0, 0) == 2, "model_list_ui_failed");
  auto set = [&field](int id, const wchar_t* value) { SendMessageW(field(id), WM_SETTEXT, 0, reinterpret_cast<LPARAM>(value)); };
  set(105, L"fixture-manual"); set(108, L"3210"); set(109, L"640");
  set(110, L"90"); set(111, L"300"); set(112, L"high");
  set(304, L"1200");
  SendMessageW(field(305), BM_SETCHECK, BST_UNCHECKED, 0);
  Require(SendMessageW(field(307),BM_GETCHECK,0,0)==BST_CHECKED,"association_default_missing");
  SendMessageW(field(307), BM_SETCHECK, BST_UNCHECKED, 0);
  Require(SendMessageW(field(308),BM_GETCHECK,0,0)==BST_UNCHECKED,"cloud_first_default_changed");
  SendMessageW(field(308),BM_SETCHECK,BST_CHECKED,0);
  SendMessageW(window, WM_COMMAND, MAKEWPARAM(112, CBN_EDITCHANGE), reinterpret_cast<LPARAM>(field(112)));
  SendMessageW(field(113), BM_SETCHECK, BST_CHECKED, 0);
  SendMessageW(window, WM_COMMAND, MAKEWPARAM(113, BN_CLICKED), reinterpret_cast<LPARAM>(field(113)));
  SendMessageW(window, WM_COMMAND, MAKEWPARAM(115, BN_CLICKED), reinterpret_cast<LPARAM>(field(115)));
  Json options;
  for (int attempt = 0; attempt < 50; ++attempt) {
    Sleep(30); options = Control({{"kind","config_get"}})["config"]["options"];
    if (options.value("model", "") == "fixture-manual") break;
  }
  Require(options["model"] == "fixture-manual" && options["timeout_ms"] == 3210 && options["max_output_tokens"] == 640 && options["debounce_ms"] == 90 && options["context_chars"] == 300, "settings_ui_save_failed");
  Require(options["extra_body"]["reasoning_effort"] == "high" && options["extra_body"]["thinking"]["type"] == "disabled", "thinking_controls_failed");
  Require(options["request_interval_ms"] == 1200 && options["allow_corrections"] == false && options["allow_associations"] == false && options["cloud_first"] == true, "prediction_controls_failed");
  // 窗口只在本探针创建的桌面内显示，不切换用户正在使用的桌面。
  ShowWindow(window, SW_SHOWNOACTIVATE); UpdateWindow(window); Sleep(100);
  CaptureWindow(window, data/L"settings-preview.png");
  SendMessageW(window, WM_COMMAND, MAKEWPARAM(202, BN_CLICKED), 0); Sleep(50);
  CaptureWindow(window, data/L"settings-generation.png");
  SendMessageW(window, WM_COMMAND, MAKEWPARAM(203, BN_CLICKED), 0); Sleep(50);
  CaptureWindow(window, data/L"settings-advanced.png");
  SendMessageW(window,WM_COMMAND,MAKEWPARAM(204,BN_CLICKED),0); Sleep(80);
  CaptureWindow(window,data/L"settings-local.png");
  Require(SendMessageW(field(301),BM_GETCHECK,0,0) == BST_UNCHECKED,"local_model_not_optional");
  Require(!std::filesystem::exists(data/L"wanxiang-lts-zh-hans.gram"),"model_downloaded_without_request");
  SendMessageW(window,WM_COMMAND,MAKEWPARAM(205,BN_CLICKED),0);
  const auto appearance_deadline=GetTickCount64()+8000;
  while (SendMessageW(field(406),CB_GETCOUNT,0,0)<2 && GetTickCount64()<appearance_deadline) Sleep(30);
  Require(SendMessageW(field(406),CB_GETCOUNT,0,0)>=2,"appearance_themes_missing");
  set(401,L"7");set(402,L"17");
  SendMessageW(field(405),BM_SETCHECK,BST_UNCHECKED,0);
  SendMessageW(field(406),CB_SETCURSEL,0,0);SendMessageW(field(407),CB_SETCURSEL,0,0);
  SendMessageW(window,WM_COMMAND,MAKEWPARAM(115,BN_CLICKED),reinterpret_cast<LPARAM>(field(115)));
  std::wstring deployment_status;
  const auto deployment_deadline=GetTickCount64()+30000;
  while (GetTickCount64()<deployment_deadline) {
    wchar_t status[1024]{};SendMessageW(field(117),WM_GETTEXT,1024,reinterpret_cast<LPARAM>(status));deployment_status=status;
    if (deployment_status.find(L"已保存并应用")!=std::wstring::npos) break;
    Sleep(40);
  }
  Require(deployment_status.find(L"已保存并应用")!=std::wstring::npos,"appearance_deployment_failed");
  const auto appearance=Control({{"kind","appearance_get"}})["appearance"];
  Require(appearance["options"]["page_size"]==7 && appearance["options"]["font_point"]==17 && appearance["options"]["horizontal"]==false,"appearance_ui_save_failed");
  CaptureWindow(window,data/L"settings-appearance.png");
  report["checks"].push_back({{"check","appearance_save_and_deploy"},{"appearance",appearance["options"]}});
  SendMessageW(window,WM_COMMAND,MAKEWPARAM(206,BN_CLICKED),0); Sleep(50);
  Require(IsWindowVisible(field(501)) && IsWindowVisible(field(502)) && SendMessageW(field(503),BM_GETCHECK,0,0)==BST_UNCHECKED,"settings_transfer_ui_missing");
  CaptureWindow(window,data/L"settings-transfer.png");
  auto archive=Control({{"kind","settings_export"}}).at("settings_archive");
  Require(!archive.contains("api_key") && archive["options"]==options,"settings_export_defaults_failed");
  auto keyed=Control({{"kind","settings_export"},{"include_key",true}}).at("settings_archive");
  Require(keyed.value("api_key","")=="fixture-only-not-a-real-key","settings_export_explicit_key_failed");
  archive["options"]["allow_associations"]=true;
  const auto imported=Control({{"kind","settings_import"},{"settings_archive",archive}});
  Require(imported["config"]["options"]["allow_associations"]==true && imported["config"]["has_key"]==true && imported["appearance"]["options"]==appearance["options"],"settings_archive_roundtrip_failed");
  report["checks"].push_back({{"check","settings_archive_default_no_key_explicit_key_and_import"}});
  PostMessageW(window, WM_CLOSE, 0, 0);
  Require(WaitForSingleObject(settings.process.hProcess, 4000) == WAIT_OBJECT_0, "settings_close_failed");
  report["checks"].push_back({{"check","settings_model_list_custom_model_and_parameters"},{"options",options},{"screenshot",gray::UTF8((data/L"settings-preview.png").wstring())}});
  std::cout << "settings_ui OK\n" << std::flush;
}

void CheckEnhancement(Input& input, const std::filesystem::path& package,
                      const std::filesystem::path& data, const std::wstring& desktop,
                      const std::string& endpoint, Json& report) {
  auto appearance = Control({{"kind","appearance_get"}})["appearance"]["options"];
  appearance["page_size"] = 8;
  Control({{"kind","appearance_save"},{"appearance_update",appearance}});
  Child deployer;
  Launch(package/L"GrayIMEDeployer.exe",L"/deploy",desktop,deployer);
  Require(WaitForSingleObject(deployer.process.hProcess,90000)==WAIT_OBJECT_0,"enhancement_deploy_timeout");
  DWORD deploy_result=1; GetExitCodeProcess(deployer.process.hProcess,&deploy_result);
  Require(deploy_result==0,"enhancement_deploy_failed");
  input.client.StartSession(); input.Read(); input.client.FocusIn();
  auto view = Control({{"kind","config_get"}});
  Require(view["local_model"].value("installed",false),"enhancement_model_missing");
  auto options = view["config"]["options"];
  options["ranking_mode"]="online";
  options["enabled"]=true; options["api_url"]=endpoint; options["model"]="fixture-fast";
  options["allow_associations"]=true;
  auto controller=FindWindowExW(HWND_MESSAGE,nullptr,L"GrayIMEPredictionController",nullptr);
  Require(controller!=nullptr,"enhancement_controller_missing");
  for (bool enabled : {true,false}) {
    input.Clear(); options["local_model_enabled"]=enabled;
    Control({{"kind","config_save"},{"config_update",{{"options",options},{"key_action","replace"},{"api_key","fixture-only-not-a-real-key"}}}});
    PostMessageW(controller,WM_APP+4212,0,0); Sleep(300);
    input.Type("yi");
    Require(input.status.schema_id==(enabled ? L"gray_wanxiang" : L"rime_ice"),"enhancement_schema_not_switched");
    report["checks"].push_back({{"check","enhancement_page_size"},{"enabled",enabled},{"count",input.context.cinfo.candies.size()},{"schema",gray::UTF8(input.status.schema_id)}});
    Require(input.context.cinfo.candies.size()==8,"enhancement_page_size_not_applied");
    input.Clear(); input.Type("liushim");
    Require(input.Wait(L"流式喵"),"enhancement_online_prediction_missing");
    Require(input.context.cinfo.candies.size()>1 && input.context.cinfo.candies[1].str==L"流式喵","enhancement_ai_order_wrong");
    input.Key('2'); Require(input.commit==L"流式喵","enhancement_ai_commit_failed");
    report["checks"].push_back({{"check","enhancement_online_prediction"},{"enabled",enabled},{"committed",gray::UTF8(input.commit)}});
    Require(!input.learning_id.empty() && input.client.UpdateLearning(L"undo\t"+input.learning_id+L"\t"),"enhancement_learning_undo_failed");
    input.Clear(); input.Type("llm"); const auto local_first=input.context.cinfo.candies[0].str;
    Require(input.Wait(L"大语言模型"),"enhancement_association_missing");
    Require(input.context.cinfo.candies[0].str==local_first && input.context.cinfo.candies[1].str==L"大语言模型","enhancement_association_order_wrong");
    input.Key('2'); Require(input.commit==L"大语言模型","enhancement_association_commit_failed");
    Require(input.client.UpdateLearning(L"undo\t"+input.learning_id+L"\t"),"enhancement_association_learning_undo_failed");
    report["checks"].push_back({{"check","enhancement_semantic_association"},{"enabled",enabled},{"committed",gray::UTF8(input.commit)}});
    input.Clear(); input.Type("zangsongdefulilian");
    Require(input.context.cinfo.candies[0].str==L"葬送的芙莉莲","enhancement_lexicon_missing");
  }
  report["status"]="ok"; report["scope"]="enhancement";
}

void CheckPersonal(Input& input,const std::filesystem::path& package,const std::filesystem::path& data,const std::wstring& desktop,Json& report) {
  Child settings;Launch(package/L"gray-settings.exe",L"--data-dir "+gray::QuoteArgument(data.wstring())+L" --pipe "+gray::QuoteArgument(gray::AssistPipeName()),desktop,settings);
  HWND window=nullptr;const auto ready=GetTickCount64()+8000;
  while (!window && GetTickCount64()<ready) { window=FindWindowW(L"GrayIMESettingsWindow",nullptr);Sleep(25); }
  Require(window!=nullptr,"personal_settings_missing");
  const auto field=[window](int id) {return GetDlgItem(window,id);};
  const auto text=[&field](int id) { wchar_t value[2048]{};SendMessageW(field(id),WM_GETTEXT,2048,reinterpret_cast<LPARAM>(value));return std::wstring(value); };
  const auto wait=[&](const std::function<bool()>& check) {const auto deadline=GetTickCount64()+6000;while (GetTickCount64()<deadline) {if (check()) return;Sleep(25);}throw std::runtime_error("personal_ui_timeout: "+gray::UTF8(text(117)));};
  const auto click=[window,&field](int id) {SendMessageW(window,WM_COMMAND,MAKEWPARAM(id,BN_CLICKED),reinterpret_cast<LPARAM>(field(id)));};
  const auto query=[&](const std::wstring& search,const std::wstring& expected) {SendMessageW(field(601),WM_SETTEXT,0,reinterpret_cast<LPARAM>(search.c_str()));wait([&] {return text(82)==expected && IsWindowEnabled(field(604));});};
  wait([&] {return text(108)!=L"";}); click(207);
  wait([&] {return SendMessageW(field(602),LVM_GETITEMCOUNT,0,0)==50 && IsWindowEnabled(field(608));});
  click(608);wait([&] {return text(81).find(L"第 51")!=std::wstring::npos;});
  query(L"huisetiankong",L"灰色天空");
  query(L"刘氏",L"刘氏");
  SendMessageW(field(603),WM_SETTEXT,0,reinterpret_cast<LPARAM>(L"700"));click(604);
  wait([&] {return IsWindowEnabled(field(605)) && text(603)==L"700";});
  input.Clear();input.Type("liushi");Require(input.context.cinfo.candies[0].str==L"刘氏","personal_ui_weight_not_applied");
  input.Key(' ');Require(input.commit==L"刘氏","personal_ui_commit_wrong");
  click(609);wait([&] {return text(603)==L"701" && text(83).find(L"本机使用 1 次")!=std::wstring::npos;});
  ShowWindow(window,SW_SHOWNOACTIVATE); UpdateWindow(window); Sleep(100);
  CaptureWindow(window,data/L"settings-personal.png");
  click(605);wait([&] {return text(603)==L"1" && !IsWindowEnabled(field(605));});
  PostMessageW(window,WM_COMMAND,MAKEWPARAM(606,BN_CLICKED),reinterpret_cast<LPARAM>(field(606)));
  HWND confirmation=nullptr;wait([&] {confirmation=FindWindowW(L"#32770",L"清除学习记录");return confirmation!=nullptr;});
  SendMessageW(confirmation,WM_COMMAND,IDYES,0);
  wait([&] {return text(603)==L"0" && text(83).find(L"本机使用 0 次")!=std::wstring::npos && !IsWindowEnabled(field(606));});
  auto cleared=gray::ManageWords(data,L"query\t0\t刘氏");Require(cleared["total"]==1 && cleared["rows"][0]["uses"]==0,"personal_ui_clear_removed_import");
  const auto token=L"personal-probe-"+std::to_wstring(GetCurrentProcessId());
  Require(input.client.UpdateLearning(L"commit\t"+token+L"\t误学测试词"),"personal_bad_word_fixture_failed");
  query(L"误学测试词",L"误学测试词");
  PostMessageW(window,WM_COMMAND,MAKEWPARAM(606,BN_CLICKED),reinterpret_cast<LPARAM>(field(606)));
  confirmation=nullptr;wait([&] {confirmation=FindWindowW(L"#32770",L"清除学习记录");return confirmation!=nullptr;});SendMessageW(confirmation,WM_COMMAND,IDYES,0);
  wait([&] {return text(81)==L"没有匹配的个人词";});
  report["checks"].push_back({{"check","personal_words_ui_search_pagination_frequency_counts_and_clear"},{"frequency_after_manual_edit",700},{"frequency_after_use",701},{"actual_uses",1},{"import_preserved_after_clear",true}});
  PostMessageW(window,WM_CLOSE,0,0);Require(WaitForSingleObject(settings.process.hProcess,4000)==WAIT_OBJECT_0,"personal_settings_close_failed");
  report["status"]="ok";report["scope"]="personal";
}
}

int wmain(int argc, wchar_t** argv) {
  if (argc != 4 && argc != 5) return 2;
  SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
  const std::filesystem::path package = std::filesystem::absolute(argv[1]);
  const std::filesystem::path data = std::filesystem::absolute(argv[2]);
  const std::string endpoint = gray::UTF8(argv[3]);
  Json report = {{"fixture",true},{"checks",Json::array()}};
  std::filesystem::create_directories(data);
  if (argc==5 && std::wstring(argv[4])==L"--personal-only") {
    std::ofstream words(data/L"gray_user_words.dict.yaml",std::ios::binary);
    words<<"---\nname: gray_user_words\nversion: 'personal-fixture'\n...\n刘氏\tliu shi\n灰色天空\thui se tian kong\n";
    for (int i=0;i<60;++i) words<<"分页测试"<<i<<"\tfen ye ce shi\n";
    std::ofstream(data/L"gray_user_phrases.txt",std::ios::binary)<<"流失\tliushi\t1\n";
  }
  const auto desktop_name = L"GrayIME-QA-" + std::to_wstring(GetCurrentProcessId());
  HDESK previous_desktop = GetThreadDesktop(GetCurrentThreadId());
  HDESK desktop = CreateDesktopW(desktop_name.c_str(), nullptr, nullptr, 0, GENERIC_ALL, nullptr);
  Child server;
  int code = 1;
  try {
    Require(desktop && SetThreadDesktop(desktop), "private_desktop_failed");
    SetEnvironmentVariableW(L"GRAY_IME_INSTANCE", desktop_name.c_str());
    SetEnvironmentVariableW(L"GRAY_IME_DATA_DIR", data.c_str());
    if (argc == 5 && std::wstring(argv[4]) == L"--settings-only") {
      Launch(package/L"gray-assist.exe", L"--data-dir "+gray::QuoteArgument(data.wstring())+L" --pipe "+gray::QuoteArgument(gray::AssistPipeName()), desktop_name, server);
      auto options = Control({{"kind","config_get"}})["config"]["options"];
      options["ranking_mode"] = "online";
      options["enabled"] = true; options["api_url"] = endpoint; options["model"] = "fixture-fast";
      Control({{"kind","config_save"},{"config_update",{{"options",options},{"key_action","replace"},{"api_key","fixture-only-not-a-real-key"}}}});
      CheckSettings(package,data,desktop_name,report);
      report["status"] = "ok"; report["scope"] = "settings"; code = 0;
    } else {
    Launch(package / L"GrayIMEServer.exe", L"", desktop_name, server);
    std::ofstream(data/L"processes.json") << Json{{"probe_pid",GetCurrentProcessId()},{"server_pid",server.process.dwProcessId},{"desktop",gray::UTF8(desktop_name)}}.dump();
    Input input;
    const auto ready = GetTickCount64()+120000;
    while (!input.client.Connect()) { Require(GetTickCount64() < ready, "frontend_start_timeout"); Require(WaitForSingleObject(server.process.hProcess, 0) == WAIT_TIMEOUT, "frontend_exited"); Sleep(100); }
    for (;;) {
      input.client.StartSession();
      if (input.client.Echo()) break;
      Require(GetTickCount64()<ready,"frontend_session_timeout");
      Require(WaitForSingleObject(server.process.hProcess,0)==WAIT_TIMEOUT,"frontend_exited_before_session");
      Sleep(100);
    }
    input.client.ProcessKeyEvent(weasel::KeyEvent(0,0));
    input.Read();
    input.client.FocusIn();
    const bool tsf_only = argc == 5 && std::wstring(argv[4]) == L"--tsf-only";
    const bool emoji_only = argc == 5 && std::wstring(argv[4]) == L"--emoji-only";
    const bool enhancement_only = argc == 5 && std::wstring(argv[4]) == L"--enhancement-only";
    const bool personal_only = argc == 5 && std::wstring(argv[4]) == L"--personal-only";
    const bool local_rank_only = argc == 5 && std::wstring(argv[4]) == L"--local-rank-only";
    const auto set_mode = [&](const char* mode) {
      auto options = Control({{"kind","config_get"}})["config"]["options"];
      options["ranking_mode"] = mode;
      if (std::string(mode)=="local") options["ranking"]["budget_ms"] = 180;
      Control({{"kind","config_save"},{"config_update",{{"options",options},{"key_action","keep"}}}});
      auto controller = FindWindowExW(HWND_MESSAGE,nullptr,L"GrayIMEPredictionController",nullptr);
      Require(controller!=nullptr,"prediction_controller_missing");
      PostMessageW(controller,WM_APP+4212,0,0);
      Sleep(150);
    };
    if (local_rank_only) {
      set_mode("local");
      auto ranked = [&](const std::string& pinyin, const std::wstring& preceding) {
        input.Clear();
        Sleep(280);
        input.before=preceding;
        input.Type(pinyin);
        const auto deadline=GetTickCount64()+200;
        bool applied=false;
        while (GetTickCount64()<deadline) {
          input.ProvideContext();
          if (input.client.RefreshCandidates()) { input.Read(); applied=true; break; }
          Sleep(3);
        }
        Require(applied && !input.context.cinfo.candies.empty(),"local_rank_candidates_missing");
        std::ifstream file(data/L"prediction-status.json");
        auto status=Json::parse(file,nullptr,false);
        Require(status.is_object() && status.value("status","")=="ok" && status.value("ranking_coverage",0.0)==1.0,"local_rank_diagnostic_not_ready");
        report["checks"].push_back({{"check","full_pool_publish"},{"scored",status.value("candidates_scored",0)},{"publish_ms",status.value("total_latency_ms",0.0)}});
      };
      ranked("liushi",L"听到这段讲话以后");
      Require(input.context.cinfo.candies.size()>1,"not_enough_selectable_candidates");
      auto visible=input.context.cinfo.candies[1].str;
      input.Key('2'); Require(input.commit==visible,"local_rank_numeric_mapping");
      ranked("liushi",L"保护水土");
      visible=input.context.cinfo.candies[0].str;
      input.Key(' '); Require(input.commit==visible,"local_rank_space_mapping");
      ranked("shi",L"今天");
      Require(input.client.ChangePage(false),"local_rank_next_page");
      input.Read();
      Require(input.context.cinfo.candies.size()>1,"local_rank_page_empty");
      visible=input.context.cinfo.candies[1].str;
      input.Key('2'); Require(input.commit==visible,"local_rank_page_numeric_mapping");
      report["checks"].push_back({{"check","space_number_and_paged_submit"}});
      const auto state=Control({{"kind","local_rank_status"}}).value("rank_status",Json::object());
      Require(state.at("learning").value("training_samples",0)>0,"confirmed_rank_learning_missing");
      ranked("liushi",L"请先结束这段");
      visible=input.context.cinfo.candies[1].str;
      input.client.SelectCandidateOnCurrentPage(1);
      input.client.ProcessKeyEvent(weasel::KeyEvent(0xff60,0));
      input.Read();
      Require(input.commit==visible,"local_rank_mouse_mapping");
      if (!input.learning_id.empty()) Require(input.client.UpdateLearning(L"commit\t"+input.learning_id+L"\t"+input.commit),"mouse_rank_learning_confirmation");
      report["checks"].push_back({{"check","mouse_commit_mapping"}});
      input.client.EndSession();
      input.client.ShutdownServer();
      Require(WaitForSingleObject(server.process.hProcess,5000)==WAIT_OBJECT_0,"server_shutdown_timeout");
      report["status"]="ok";report["scope"]="local_rank";code=0;
    } else {
    set_mode("rime");
    if (personal_only) {
      CheckPersonal(input,package,data,desktop_name,report);code=0;
    } else if (enhancement_only) {
      CheckEnhancement(input,package,data,desktop_name,endpoint,report);
      code=0;
    } else {
    if (!tsf_only) {
    input.Type("nihao");
    Require(!input.context.cinfo.candies.empty() && input.context.cinfo.candies[0].str == L"你好", "offline_local_candidate_failed");
    input.Key(' '); Require(input.commit == L"你好", "offline_space_commit_failed");
    report["checks"].push_back({{"check","offline_input"},{"commit",gray::UTF8(input.commit)},{"schema",gray::UTF8(input.status.schema_id)}});
    std::cout << "offline_input OK\n" << std::flush;

    auto options = Control({{"kind","config_get"}})["config"]["options"];
    options["ranking_mode"] = "online";
    options["enabled"] = true; options["api_url"] = endpoint; options["model"] = "fixture-fast";
    Control({{"kind","config_save"},{"config_update",{{"options",options},{"key_action","replace"},{"api_key","fixture-only-not-a-real-key"}}}});
    auto controller = FindWindowExW(HWND_MESSAGE, nullptr, L"GrayIMEPredictionController", nullptr);
    Require(controller != nullptr, "prediction_controller_missing");
    PostMessageW(controller, WM_APP+4212, 0, 0); Sleep(200);
    CheckEmojiSelection(input,report);
    if (!emoji_only) {
    input.Clear(); input.client.FocusOut(); input.Type("liushi");
    const auto local = input.Candidates();
    Require(input.Wait(L"流式"), "context_prediction_timeout");
    const auto predicted = input.Candidates();
    Require(predicted[0]["text"] == local[0]["text"], "local_first_changed");
    Require(predicted.size() > 1 && predicted[1]["text"] == "流式", "preferred_candidate_not_second");
    input.Key('2'); Require(input.commit == L"流式", "reordered_commit_failed");
    report["checks"].push_back({{"check","streamed_existing_candidate"},{"local",local},{"predicted",predicted},{"commit",gray::UTF8(input.commit)}});
    std::cout << "streamed_existing_candidate OK\n" << std::flush;

    input.Clear(); input.Type("lishi"); input.Key(' '); Require(input.commit == L"历史", "context_fixture_commit_failed");
    input.Type("liushi");
    Require(input.Wait(L"刘氏"), "changed_context_prediction_timeout");
    Require(input.context.cinfo.candies.size() > 1 && input.context.cinfo.candies[1].str == L"刘氏", "context_not_used");
    report["checks"].push_back({{"check","different_text_context"},{"predicted",input.Candidates()}});

    input.Clear(); input.before=std::wstring(1500,L'前'); input.after=L"历史"+std::wstring(1500,L'后');
    for (const auto letter : std::string("liushi")) {
      input.Key(letter);Sleep(200);Require(!input.client.ContextRequest(),"requested_during_continuous_typing");
    }
    Require(input.Wait(L"刘氏"),"following_text_not_used");
    Json diagnostics;
    const auto diagnostics_deadline=GetTickCount64()+2000;
    while (GetTickCount64()<diagnostics_deadline) {
      // 首个完整候选可以早于流式终态，继续接收后再检查最终诊断。
      if (input.client.RefreshCandidates()) input.Read();
      std::ifstream file(data/L"prediction-status.json");
      if (file) {auto value=Json::parse(file,nullptr,false);if (value.is_object()) diagnostics=std::move(value);}
      if (diagnostics.is_object() && diagnostics.value("context_before_chars",0)==750 && diagnostics.value("context_after_chars",0)==250) break;
      Sleep(20);
    }
    Require(diagnostics["context_before_chars"]==750 && diagnostics["context_after_chars"]==250 && diagnostics["context_truncated"]==true,"caret_context_budget_wrong");
    const auto short_context=gray::LimitTextContext(L"短前文",L"短后文",1000);
    Require(short_context.before==L"短前文" && short_context.after==L"短后文" && !short_context.truncated,"short_field_not_complete");
    const auto at_end=gray::LimitTextContext(std::wstring(1500,L'前'),L"",1000);
    Require(at_end.before.size()==1000 && at_end.after.empty(),"unused_context_budget_not_reassigned");
    const auto unicode=gray::LimitTextContext(L"甲\U0001F431乙",L"\U0001F63A丙",4);
    Require(gray::CharacterOffsets(unicode.before).size()+gray::CharacterOffsets(unicode.after).size()-2==4,"surrogate_pair_cut");
    report["checks"].push_back({{"check","pause_and_field_context"},{"before_chars",750},{"after_chars",250},{"truncated",true}});

    input.Clear(); input.Type("liushim");
    const auto prefix_local = input.Candidates();
    Require(input.Wait(L"流式喵"), "new_word_prediction_timeout");
    auto completed = input.Candidates();
    Require(completed[0]["text"] == prefix_local[0]["text"], "new_word_changed_local_first");
    Require(completed.size() > 1 && completed[1]["text"] == "流式喵", "new_word_not_inserted");
    input.Key('2'); Require(input.commit == L"流式喵", "new_word_commit_failed");
    report["checks"].push_back({{"check","new_word_prefix_completion"},{"local",prefix_local},{"predicted",completed},{"commit",gray::UTF8(input.commit)}});
    std::cout << "new_word_prefix_completion OK\n" << std::flush;

    input.Clear(); input.Type("liushi"); input.Key(ibus::Down);
    const auto frozen = input.Candidates(); Sleep(500);
    Require(!input.client.RefreshCandidates(), "navigation_did_not_freeze");
    report["checks"].push_back({{"check","navigation_freezes_candidates"},{"candidates",frozen}});

    const auto save_prediction_options = [&] {
      input.Clear();
      Control({{"kind","config_save"},{"config_update",{{"options",options},{"key_action","keep"}}}});
      PostMessageW(controller,WM_APP+4212,0,0); Sleep(250);
    };
    options["cloud_first"] = true;
    save_prediction_options();
    input.Type("rengong");
    Require(input.context.cinfo.candies[0].str==L"人工","cloud_first_frontend_local_missing");
    Require(input.Wait(L"人工智能") && input.context.cinfo.candies[0].str==L"人工智能","cloud_first_frontend_rank");
    input.Key(' '); Require(input.commit==L"人工智能","cloud_first_frontend_space");

    input.Clear(); input.Type("liushi");
    Require(input.Wait(L"流式") && input.context.cinfo.candies[0].str==L"流式","cloud_first_frontend_native");
    const auto second=input.context.cinfo.candies[1].str;
    input.Key('2'); Require(input.commit==second && !input.learning_id.empty(),"cloud_first_frontend_second_and_learning");
    Require(input.client.UpdateLearning(L"undo\t"+input.learning_id+L"\t"),"cloud_first_frontend_undo");

    options["model"]="fixture-abort";
    save_prediction_options();
    input.Type("rengong");
    Require(input.Wait(L"人工智能") && input.context.cinfo.candies[0].str==L"人工智能","cloud_first_error_fixture_missing");
    const auto fallback_deadline=GetTickCount64()+3500;
    while (GetTickCount64()<fallback_deadline && input.context.cinfo.candies[0].str!=L"人工") {
      Sleep(20); if (input.client.RefreshCandidates()) input.Read();
    }
    Require(input.context.cinfo.candies[0].str==L"人工","cloud_first_http_failure_no_fallback");

    options["model"]="fixture-fast"; options["cloud_first"]=false;
    save_prediction_options();
    input.Type("rengong"); const auto disabled_first=input.context.cinfo.candies[0].str;
    Require(input.Wait(L"人工智能") && input.context.cinfo.candies[0].str==disabled_first &&
        input.context.cinfo.candies[1].str==L"人工智能","cloud_first_disabled_order");
    input.Clear();
    report["checks"].push_back({{"check","cloud_first_http_space_number_learning_and_fallback"}});

    CheckSettings(package, data, desktop_name, report);
    input.client.StartSession();input.Read();input.client.FocusIn();
    }
    } else {
      auto options = Control({{"kind","config_get"}})["config"]["options"];
      options["ranking_mode"] = "online";
      options["enabled"] = true; options["api_url"] = endpoint; options["model"] = "fixture-fast";
      Control({{"kind","config_save"},{"config_update",{{"options",options},{"key_action","replace"},{"api_key","fixture-only-not-a-real-key"}}}});
      auto controller = FindWindowExW(HWND_MESSAGE,nullptr,L"GrayIMEPredictionController",nullptr);
      Require(controller != nullptr,"prediction_controller_missing");
      PostMessageW(controller,WM_APP+4212,0,0); Sleep(200);
    }
    if (tsf_only || (argc == 5 && std::wstring(argv[4]) == L"--tsf")) {
      report["checks"].push_back(gray::CheckInstalledTSF(package, data, CaptureWindow));
      std::cout << "registered_TSF_RichEdit OK\n" << std::flush;
    }
    }

    const auto pipe_path = L"\\\\.\\pipe\\" + gray::AssistPipeName();
    HANDLE pipe = CreateFileW(pipe_path.c_str(), GENERIC_READ|GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    ULONG helper_id = 0;
    Require(pipe != INVALID_HANDLE_VALUE && GetNamedPipeServerProcessId(pipe, &helper_id), "test_helper_identity_missing");
    CloseHandle(pipe);
    HANDLE helper = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION|PROCESS_TERMINATE|SYNCHRONIZE, FALSE, helper_id);
    wchar_t helper_path[32768]{}; DWORD length = 32768;
    Require(helper && QueryFullProcessImageNameW(helper, 0, helper_path, &length) && std::filesystem::equivalent(helper_path, package/L"gray-assist.exe"), "unexpected_helper_process");
    Require(!!TerminateProcess(helper, 0), "test_helper_stop_failed"); WaitForSingleObject(helper, 2000); CloseHandle(helper);
    input.Clear(); const auto begin = GetTickCount64(); input.Type("nihao"); input.Key(' ');
    Require(input.commit == L"你好", "helper_failure_broke_offline_input");
    report["checks"].push_back({{"check","offline_after_helper_exit"},{"commit",gray::UTF8(input.commit)},{"elapsed_ms",GetTickCount64()-begin}});
    input.client.EndSession(); input.client.ShutdownServer();
    Require(WaitForSingleObject(server.process.hProcess, 5000) == WAIT_OBJECT_0, "server_shutdown_timeout");
    report["status"] = "ok"; code = 0;
    }
    }
  } catch (const std::exception& error) {
    report["status"] = "failed"; report["error"] = error.what();
    std::cerr << error.what() << '\n';
    if (server.process.hProcess && WaitForSingleObject(server.process.hProcess, 0) == WAIT_TIMEOUT) TerminateProcess(server.process.hProcess, 1);
  }
  std::ofstream(data / "frontend-report.json") << report.dump(2) << '\n';
  SetThreadDesktop(previous_desktop);
  if (desktop) CloseDesktop(desktop);
  std::cout << report.dump() << '\n';
  return code;
}
