#include <windows.h>
#include <commctrl.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <objbase.h>
#include <algorithm>
#include <map>
#include <memory>
#include <vector>
#include "../windows/assist_task.h"
#include "../windows/dispatch.h"
#include "../windows/platform.h"

namespace {
constexpr UINT kDispatch = WM_APP + 91;
constexpr UINT kSettingsChanged = WM_APP + 4212;
enum ControlID { Enable = 101, URL, Key, ClearKey, Model, Models, ModelsURL, Timeout, Tokens, Debounce, Context,
                 Effort, DisableThinking, Extra, Save, Close, Status };

class SettingsWindow {
 public:
  SettingsWindow(std::filesystem::path directory, std::wstring pipe) : directory_(std::move(directory)), pipe_(std::move(pipe)), dispatch_(std::make_shared<gray::DispatchQueue>()) {}
  ~SettingsWindow() {
    dispatch_->Close();
    for (auto& task : tasks_) task->Cancel();
    tasks_.clear();
    DeleteObject(font_); DeleteObject(heading_); DeleteObject(background_); DeleteObject(field_);
  }
  int Run(HINSTANCE instance) {
    WNDCLASSW cls{};
    cls.hInstance = instance; cls.lpfnWndProc = WindowProc; cls.lpszClassName = L"GrayIMESettingsWindow";
    cls.hCursor = LoadCursorW(nullptr, IDC_ARROW); cls.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    RegisterClassW(&cls);
    dpi_ = GetDpiForSystem();
    font_ = CreateFontW(-S(15), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Microsoft YaHei UI");
    heading_ = CreateFontW(-S(24), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    background_ = CreateSolidBrush(RGB(20, 23, 28)); field_ = CreateSolidBrush(RGB(31, 36, 43));
    RECT area{}; SystemParametersInfoW(SPI_GETWORKAREA, 0, &area, 0);
    hwnd_ = CreateWindowExW(0, cls.lpszClassName, L"Gray-IME 设置", WS_OVERLAPPEDWINDOW | WS_VSCROLL | WS_CLIPCHILDREN,
                            CW_USEDEFAULT, CW_USEDEFAULT, std::min<int>(S(820), area.right-area.left-40), std::min<int>(S(820), area.bottom-area.top-40), nullptr, nullptr, instance, this);
    if (!hwnd_) return 1;
    BOOL dark = TRUE; DwmSetWindowAttribute(hwnd_, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
    DWM_WINDOW_CORNER_PREFERENCE corners = DWMWCP_DONOTROUND;
    DwmSetWindowAttribute(hwnd_, DWMWA_WINDOW_CORNER_PREFERENCE, &corners, sizeof(corners));
    ShowWindow(hwnd_, SW_SHOW); UpdateWindow(hwnd_);
    gray::EnsureHelper(directory_, pipe_);
    Submit({{"kind", "config_get"}}, [this](gray::Json response) { if (Good(response)) ApplyView(response.at("config")); });
    MSG message{};
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
      if (!IsDialogMessageW(hwnd_, &message)) { TranslateMessage(&message); DispatchMessageW(&message); }
    }
    return static_cast<int>(message.wParam);
  }
 private:
  int S(int value) const { return MulDiv(value, static_cast<int>(dpi_), 96); }
  HWND Add(int id, const wchar_t* type, const wchar_t* text, DWORD style = 0) {
    auto control = CreateWindowExW(0, type, text, WS_CHILD | WS_VISIBLE | style, 0, 0, 1, 1, hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), GetModuleHandleW(nullptr), nullptr);
    SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);
    controls_[id] = control;
    return control;
  }
  void Label(int id, const wchar_t* text) { Add(id, L"STATIC", text, SS_LEFT); }
  void CreateControls() {
    Add(1, L"STATIC", L"GRAY IME", SS_LEFT); SendMessageW(controls_[1], WM_SETFONT, reinterpret_cast<WPARAM>(heading_), TRUE);
    Label(2, L"保留本地首选，从第二位开始流式更新模型建议。未启用时正常离线输入。");
    Add(Enable, L"BUTTON", L"启用在线模型辅助", BS_AUTOCHECKBOX | WS_TABSTOP);
    Label(3, L"服务地址（基础地址或 chat/completions 完整地址）");
    Add(URL, L"EDIT", L"", WS_BORDER | ES_AUTOHSCROLL | WS_TABSTOP);
    Label(4, L"API 密钥");
    Add(Key, L"EDIT", L"", WS_BORDER | ES_AUTOHSCROLL | ES_PASSWORD | WS_TABSTOP);
    Add(ClearKey, L"BUTTON", L"清除密钥", BS_OWNERDRAW | WS_TABSTOP);
    Label(5, L"模型（可以从服务器读取，也可以自行输入）");
    Add(Model, L"COMBOBOX", L"", CBS_DROPDOWN | CBS_AUTOHSCROLL | WS_VSCROLL | WS_TABSTOP);
    Add(Models, L"BUTTON", L"读取模型", BS_OWNERDRAW | WS_TABSTOP);
    Label(6, L"模型列表地址（可选，留空使用服务地址下的 models）");
    Add(ModelsURL, L"EDIT", L"", WS_BORDER | ES_AUTOHSCROLL | WS_TABSTOP);
    Label(7, L"请求超时 / ms"); Label(8, L"最大输出 tokens"); Label(9, L"停顿触发 / ms"); Label(10, L"文字语境 / 字");
    for (int id : {Timeout, Tokens, Debounce, Context}) Add(id, L"EDIT", L"", WS_BORDER | ES_NUMBER | ES_AUTOHSCROLL | WS_TABSTOP);
    Label(11, L"思考强度（reasoning_effort，服务支持时生效）");
    Add(Effort, L"COMBOBOX", L"", CBS_DROPDOWN | CBS_AUTOHSCROLL | WS_VSCROLL | WS_TABSTOP);
    for (const wchar_t* value : {L"（不指定）", L"none", L"minimal", L"low", L"medium", L"high", L"xhigh", L"max"}) SendMessageW(controls_[Effort], CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(value));
    Add(DisableThinking, L"BUTTON", L"关闭思考（thinking.type = disabled）", BS_AUTOCHECKBOX | WS_TABSTOP);
    Label(12, L"高级请求参数 / JSON");
    Add(Extra, L"EDIT", L"{}", WS_BORDER | ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN | WS_VSCROLL | WS_TABSTOP);
    Label(13, L"可编辑 temperature、top_p、思考参数等。模型、messages 和流式开关由输入法管理。");
    Add(Save, L"BUTTON", L"保存设置", BS_OWNERDRAW | WS_TABSTOP);
    Add(Close, L"BUTTON", L"关闭", BS_OWNERDRAW | WS_TABSTOP);
    Label(Status, L"正在读取设置…");
    SendMessageW(controls_[Key], EM_SETPASSWORDCHAR, 0x25cf, 0);
    dispatch_->Bind(hwnd_, kDispatch);
    SetTimer(hwnd_, 1, 250, nullptr);
    Layout();
  }
  void Place(int id, int x, int y, int w, int h) { MoveWindow(controls_[id], S(x), S(y)-scroll_, S(w), S(h), TRUE); }
  void Layout() {
    if (!controls_.count(Status)) return;
    RECT client{}; GetClientRect(hwnd_, &client);
    int width = MulDiv(client.right, 96, static_cast<int>(dpi_)) - 44;
    width = std::max(width, 550);
    Place(1, 22, 18, width, 34); Place(2, 22, 57, width, 36); Place(Enable, 22, 95, width, 25);
    Place(3, 22, 132, width, 22); Place(URL, 22, 157, width, 29);
    Place(4, 22, 197, width, 22); Place(Key, 22, 222, width-118, 29); Place(ClearKey, width-84, 222, 106, 29);
    Place(5, 22, 262, width, 22); Place(Model, 22, 287, width-118, 210); Place(Models, width-84, 287, 106, 29);
    Place(6, 22, 329, width, 22); Place(ModelsURL, 22, 354, width, 29);
    int quarter = width/4;
    for (int i = 0; i < 4; ++i) { Place(7+i, 22+i*quarter, 395, quarter-12, 22); Place(Timeout+i, 22+i*quarter, 420, quarter-12, 29); }
    Place(11, 22, 461, width, 22); Place(Effort, 22, 486, 205, 210); Place(DisableThinking, 243, 486, width-221, 29);
    Place(12, 22, 526, width, 22); Place(Extra, 22, 551, width, 135); Place(13, 22, 693, width, 36);
    Place(Save, 22, 737, 140, 34); Place(Close, 174, 737, 100, 34); Place(Status, 292, 735, width-270, 45);
    SCROLLINFO info{sizeof(info), SIF_RANGE | SIF_PAGE | SIF_POS}; info.nMax = S(800); info.nPage = client.bottom; info.nPos = scroll_;
    SetScrollInfo(hwnd_, SB_VERT, &info, TRUE);
    InvalidateRect(hwnd_, nullptr, TRUE);
  }
  std::string Text(int id) const {
    int size = GetWindowTextLengthW(controls_.at(id));
    std::wstring value(size+1, L'\0'); GetWindowTextW(controls_.at(id), value.data(), size+1); value.resize(size);
    return gray::UTF8(value);
  }
  void Text(int id, const std::string& value) { SetWindowTextW(controls_[id], gray::Wide(value).c_str()); }
  void StatusText(const std::wstring& value) { SetWindowTextW(controls_[Status], value.c_str()); }
  int Number(int id) {
    auto text = Text(id); size_t used = 0; int value = std::stoi(text, &used);
    if (used != text.size()) throw std::runtime_error("数字字段格式有误");
    return value;
  }
  bool Good(const gray::Json& response) {
    if (response.value("status", "") == "ok") return true;
    auto error = response.value("error", "unknown_error");
    const std::map<std::string, std::wstring> messages{
      {"url_and_model_required", L"请填写服务地址，并选择或输入模型。"}, {"invalid_url", L"请检查服务地址，需以 http:// 或 https:// 开头。"},
      {"invalid_limits", L"数值参数超出支持范围，请检查超时、tokens 和语境长度。"},
      {"new_url_requires_key_choice", L"接口地址已改变，请填写新密钥或明确清除原密钥后保存。"},
      {"helper_unavailable", L"辅助进程暂时不可用，离线输入仍然可用。"},
      {"windows_credential_protection_failed", L"Windows 无法保护此密钥，请在正常用户登录环境中重试。"}
    };
    auto found = messages.find(error);
    StatusText(found == messages.end() ? L"操作失败：" + gray::Wide(error) : found->second);
    return false;
  }
  void Submit(gray::Json request, std::function<void(gray::Json)> handler) {
    request["version"] = 1; request["id"] = "settings-"+std::to_string(++request_);
    auto dispatch = dispatch_;
    tasks_.push_back(std::make_unique<gray::AssistTask>(pipe_, std::move(request), [dispatch, handler = std::move(handler)](gray::Json response) {
      dispatch->Post([handler, response = std::move(response)] { handler(response); });
    }));
  }
  void ApplyView(const gray::Json& view) {
    loading_ = true;
    view_ = view; const auto& options = view.at("options");
    SendMessageW(controls_[Enable], BM_SETCHECK, options.value("enabled", false) ? BST_CHECKED : BST_UNCHECKED, 0);
    for (auto [id, field] : std::vector<std::pair<int, const char*>>{{URL,"api_url"},{ModelsURL,"models_url"},{Model,"model"}}) Text(id, options.value(field, ""));
    for (auto [id, field] : std::vector<std::pair<int, const char*>>{{Timeout,"timeout_ms"},{Tokens,"max_output_tokens"},{Debounce,"debounce_ms"},{Context,"context_chars"}}) Text(id, std::to_string(options.at(field).get<int>()));
    Text(Extra, options.value("extra_body", gray::Json::object()).dump(2));
    Text(Key, ""); clear_key_ = false;
    SendMessageW(controls_[Key], EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(view.value("has_key", false) ? L"已保存密钥，留空保持不变" : L"填写密钥，无鉴权服务可留空"));
    loading_ = false; SyncThinkingFromJSON();
    StatusText(L"设置已读取。密钥由 Windows 当前用户保护。");
  }
  void SyncThinkingFromJSON() {
    try {
      const auto extra = gray::Json::parse(Text(Extra)); if (!extra.is_object()) return;
      loading_ = true;
      Text(Effort, extra.contains("reasoning_effort") && extra["reasoning_effort"].is_string() ? extra["reasoning_effort"].get<std::string>() : "（不指定）");
      bool disabled = extra.contains("thinking") && extra["thinking"].is_object() && extra["thinking"].value("type", "") == "disabled";
      SendMessageW(controls_[DisableThinking], BM_SETCHECK, disabled ? BST_CHECKED : BST_UNCHECKED, 0);
      loading_ = false;
    } catch (...) { loading_ = false; }
  }
  void ThinkingChanged() {
    auto extra = gray::Json::parse(Text(Extra));
    if (!extra.is_object()) throw std::runtime_error("高级参数应为 JSON 对象");
    auto effort = Text(Effort);
    if (effort.empty() || effort == "（不指定）") extra.erase("reasoning_effort"); else extra["reasoning_effort"] = effort;
    if (SendMessageW(controls_[DisableThinking], BM_GETCHECK, 0, 0) == BST_CHECKED) extra["thinking"] = {{"type", "disabled"}};
    else if (extra.contains("thinking") && extra["thinking"].is_object() && extra["thinking"].value("type", "") == "disabled") extra.erase("thinking");
    loading_ = true; Text(Extra, extra.dump(2)); loading_ = false;
  }
  void FetchModels() {
    auto address = Text(URL); if (address.empty()) { StatusText(L"请先填写服务地址。"); return; }
    auto key = Text(Key); const auto version = form_version_;
    bool saved = key.empty() && !clear_key_ && view_.value("has_key", false) && address == view_["options"].value("api_url", "");
    EnableWindow(controls_[Models], FALSE); StatusText(L"正在读取服务器模型列表…");
    Submit({{"kind", "models"}, {"models_query", {{"api_url", address}, {"models_url", Text(ModelsURL)}, {"api_key", key}, {"use_saved_key", saved}}}}, [this, version](gray::Json response) {
      EnableWindow(controls_[Models], TRUE);
      if (version != form_version_) { StatusText(L"地址或密钥已变化，已忽略旧的模型列表。"); return; }
      if (!Good(response)) return;
      auto current = Text(Model);
      SendMessageW(controls_[Model], CB_RESETCONTENT, 0, 0);
      auto models = response.value("models", gray::Json::array());
      for (const auto& model : models) { auto value = gray::Wide(model.get<std::string>()); SendMessageW(controls_[Model], CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(value.c_str())); }
      Text(Model, current);
      StatusText(L"已读取 " + std::to_wstring(models.size()) + L" 个模型，也可以手动输入。");
    });
  }
  void SaveSettings() {
    if (!view_.contains("options")) { StatusText(L"尚未读取设置，请稍后重试。"); return; }
    auto options = view_["options"];
    options["enabled"] = SendMessageW(controls_[Enable], BM_GETCHECK, 0, 0) == BST_CHECKED;
    options["api_url"] = Text(URL); options["models_url"] = Text(ModelsURL); options["model"] = Text(Model);
    options["timeout_ms"] = Number(Timeout); options["max_output_tokens"] = Number(Tokens);
    options["debounce_ms"] = Number(Debounce); options["context_chars"] = Number(Context);
    options["extra_body"] = gray::Json::parse(Text(Extra));
    if (!options["extra_body"].is_object()) throw std::runtime_error("高级参数应为 JSON 对象");
    auto key = Text(Key); std::string action = !key.empty() ? "replace" : clear_key_ ? "clear" : "keep";
    EnableWindow(controls_[Save], FALSE); StatusText(L"正在保存设置…");
    Submit({{"kind", "config_save"}, {"config_update", {{"options", options}, {"key_action", action}, {"api_key", key}}}}, [this](gray::Json response) {
      EnableWindow(controls_[Save], TRUE);
      if (!Good(response)) return;
      ApplyView(response.at("config")); StatusText(L"已保存，新请求将使用当前配置。");
      if (auto server = FindWindowExW(HWND_MESSAGE, nullptr, L"GrayIMEPredictionController", nullptr)) PostMessageW(server, kSettingsChanged, 0, 0);
    });
  }
  void Command(int id, int notification) {
    if (loading_) return;
    try {
      if ((id == URL || id == Key || id == ModelsURL) && notification == EN_CHANGE) ++form_version_;
      if (id == Extra && notification == EN_CHANGE) SyncThinkingFromJSON();
      if (id == Effort && (notification == CBN_EDITCHANGE || notification == CBN_SELCHANGE)) ThinkingChanged();
      if (notification != BN_CLICKED) return;
      if (id == DisableThinking) ThinkingChanged();
      if (id == ClearKey) { clear_key_ = true; Text(Key, ""); StatusText(L"保存后将清除密钥。"); }
      if (id == Models) FetchModels();
      if (id == Save || id == IDOK) SaveSettings();
      if (id == Close || id == IDCANCEL) DestroyWindow(hwnd_);
    } catch (const std::exception&) { StatusText(L"字段格式有误，请检查数字和高级参数 JSON。"); }
  }
  void DrawButton(DRAWITEMSTRUCT* item) {
    const bool accent = item->CtlID == Save;
    HBRUSH brush = CreateSolidBrush(accent ? RGB(107, 206, 157) : RGB(49, 57, 68)); FillRect(item->hDC, &item->rcItem, brush); DeleteObject(brush);
    SetBkMode(item->hDC, TRANSPARENT); SetTextColor(item->hDC, accent ? RGB(15, 24, 21) : RGB(233, 237, 241));
    SelectObject(item->hDC, font_); auto label = gray::Wide(Text(item->CtlID)); DrawTextW(item->hDC, label.c_str(), -1, &item->rcItem, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    if (item->itemState & ODS_FOCUS) { RECT rect = item->rcItem; InflateRect(&rect, -3, -3); DrawFocusRect(item->hDC, &rect); }
  }
  static LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    auto self = reinterpret_cast<SettingsWindow*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) { self = static_cast<SettingsWindow*>(reinterpret_cast<CREATESTRUCTW*>(lparam)->lpCreateParams); self->hwnd_ = window; SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self)); }
    if (!self) return DefWindowProcW(window, message, wparam, lparam);
    switch (message) {
      case WM_CREATE: self->CreateControls(); return 0;
      case WM_COMMAND: self->Command(LOWORD(wparam), HIWORD(wparam)); return 0;
      case kDispatch: self->dispatch_->Drain(); return 0;
      case WM_TIMER: self->tasks_.erase(std::remove_if(self->tasks_.begin(), self->tasks_.end(), [](auto& task) { return task->Done(); }), self->tasks_.end()); return 0;
      case WM_SIZE: self->Layout(); return 0;
      case WM_DRAWITEM: self->DrawButton(reinterpret_cast<DRAWITEMSTRUCT*>(lparam)); return TRUE;
      case WM_ERASEBKGND: { RECT rect{}; GetClientRect(window, &rect); FillRect(reinterpret_cast<HDC>(wparam), &rect, self->background_); return 1; }
      case WM_CTLCOLORSTATIC: case WM_CTLCOLOREDIT: case WM_CTLCOLORLISTBOX: case WM_CTLCOLORBTN: {
        auto dc = reinterpret_cast<HDC>(wparam); SetTextColor(dc, RGB(227, 232, 238));
        bool field = message == WM_CTLCOLOREDIT || message == WM_CTLCOLORLISTBOX; SetBkColor(dc, field ? RGB(31,36,43) : RGB(20,23,28));
        return reinterpret_cast<LRESULT>(field ? self->field_ : self->background_);
      }
      case WM_VSCROLL: case WM_MOUSEWHEEL: {
        SCROLLINFO info{sizeof(info), SIF_ALL}; GetScrollInfo(window, SB_VERT, &info);
        int position = info.nPos;
        if (message == WM_MOUSEWHEEL) position -= GET_WHEEL_DELTA_WPARAM(wparam) / WHEEL_DELTA * self->S(48);
        else switch (LOWORD(wparam)) { case SB_LINEUP: position -= self->S(28); break; case SB_LINEDOWN: position += self->S(28); break; case SB_PAGEUP: position -= info.nPage; break; case SB_PAGEDOWN: position += info.nPage; break; case SB_THUMBTRACK: position = info.nTrackPos; break; }
        self->scroll_ = std::max(0, std::min(position, info.nMax-static_cast<int>(info.nPage)+1)); self->Layout(); return 0;
      }
      case WM_DESTROY: self->dispatch_->Close(); KillTimer(window, 1); PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(window, message, wparam, lparam);
  }
  HWND hwnd_ = nullptr;
  UINT dpi_ = 96;
  HFONT font_ = nullptr, heading_ = nullptr;
  HBRUSH background_ = nullptr, field_ = nullptr;
  int scroll_ = 0;
  bool loading_ = false, clear_key_ = false;
  uint64_t request_ = 0, form_version_ = 0;
  std::map<int, HWND> controls_;
  gray::Json view_;
  std::filesystem::path directory_;
  std::wstring pipe_;
  std::shared_ptr<gray::DispatchQueue> dispatch_;
  std::vector<std::unique_ptr<gray::AssistTask>> tasks_;
};
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
  SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
  CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_STANDARD_CLASSES}; InitCommonControlsEx(&controls);
  int result = 1;
  try {
    auto directory = gray::UserDirectory(); auto pipe = gray::AssistPipeName();
    int argc = 0; auto argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    for (int i = 1; i+1 < argc; i+=2) { if (std::wstring(argv[i]) == L"--data-dir") directory = argv[i+1]; else if (std::wstring(argv[i]) == L"--pipe") pipe = argv[i+1]; }
    LocalFree(argv);
    SettingsWindow window(directory, pipe); result = window.Run(instance);
  } catch (const std::exception& error) { MessageBoxW(nullptr, gray::Wide(error.what()).c_str(), L"Gray-IME", MB_OK | MB_ICONERROR); }
  CoUninitialize();
  return result;
}
