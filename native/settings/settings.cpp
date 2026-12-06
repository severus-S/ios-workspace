#include <windows.h>
#include <commctrl.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <objbase.h>
#include <uxtheme.h>
#include <algorithm>
#include <map>
#include <memory>
#include <set>
#include <vector>
#include <fstream>
#include <sstream>
#include <iomanip>
#include "../windows/assist_task.h"
#include "../windows/dispatch.h"
#include "../windows/platform.h"
#include "../windows/desktop_context.h"
#include "transfer.h"
#include "word_task.h"

namespace {
constexpr UINT kDispatch = WM_APP + 91;
constexpr UINT kSettingsChanged = WM_APP + 4212;
enum ControlID { Enable = 101, URL, Key, ClearKey, Model, Models, ModelsURL, Timeout, Tokens, Debounce, Context,
                 Effort, DisableThinking, Extra, Save, Close, Status,
                 NavConnection = 201, NavGeneration, NavAdvanced, NavLocal, NavAppearance, NavTransfer, NavPersonal, NavLocalAI, NavLearning,
                 LocalEnable = 301, LocalDownload, LocalCancel, Interval, Corrections, Diagnostics, Associations, CloudFirst,
                 PageSize = 401, FontPoint, LabelFontPoint, CommentFontPoint, Horizontal, Theme, DarkTheme, FontFace,
                 ExportSettings = 501, ImportSettings, IncludeKey,
                 WordSearch = 601, WordList, WordFrequency, WordSave, WordReset, WordClear, WordPrev, WordNext, WordRefresh, WordHeader,
                 RankMode = 701, RankModel, RankDevice, RankPool, RankThreads, RankBudget, RankContext, RankDynamic, RankRefresh, RankCalibrate, RankReport,
                 LearnEnable = 801, LearnScene, LearnStrength, LearnDays, LearnFeatures, LearnExcluded, LearnReport, LearnImport, LearnExport, LearnReset };

constexpr COLORREF Canvas = RGB(16,21,27), Sidebar = RGB(11,15,20), Field = RGB(23,31,40);
constexpr COLORREF Border = RGB(42,54,66), Ink = RGB(229,235,242), Muted = RGB(134,151,168), Accent = RGB(116,210,164);

class SettingsWindow {
 public:
  SettingsWindow(std::filesystem::path directory, std::wstring pipe) : directory_(std::move(directory)), pipe_(std::move(pipe)), dispatch_(std::make_shared<gray::DispatchQueue>()) {}
  ~SettingsWindow() {
    dispatch_->Close();
    for (auto& task : tasks_) task->Cancel();
    tasks_.clear();
    word_tasks_.clear();
    if (appearance_deploy_) CloseHandle(appearance_deploy_);
    DeleteObject(font_); DeleteObject(heading_); DeleteObject(hint_); DeleteObject(mono_);
    DeleteObject(background_); DeleteObject(field_); DeleteObject(sidebar_);
  }
  int Run(HINSTANCE instance) {
    WNDCLASSW cls{};
    cls.hInstance = instance; cls.lpfnWndProc = WindowProc; cls.lpszClassName = L"GrayIMESettingsWindow";
    cls.hCursor = LoadCursorW(nullptr, IDC_ARROW); cls.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    RegisterClassW(&cls);
    dpi_ = GetDpiForSystem();
    font_ = CreateFontW(-S(13), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Microsoft YaHei UI");
    heading_ = CreateFontW(-S(26), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Microsoft YaHei UI");
    hint_ = CreateFontW(-S(11), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Microsoft YaHei UI");
    mono_ = CreateFontW(-S(13), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Consolas");
    background_ = CreateSolidBrush(Canvas); field_ = CreateSolidBrush(Field); sidebar_ = CreateSolidBrush(Sidebar);
    RECT area{}; SystemParametersInfoW(SPI_GETWORKAREA, 0, &area, 0);
    hwnd_ = CreateWindowExW(0, cls.lpszClassName, L"Gray-IME 设置", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                            CW_USEDEFAULT, CW_USEDEFAULT, std::min<int>(S(980), area.right-area.left-40), std::min<int>(S(730), area.bottom-area.top-40), nullptr, nullptr, instance, this);
    if (!hwnd_) return 1;
    BOOL dark = TRUE; DwmSetWindowAttribute(hwnd_, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
    DWM_WINDOW_CORNER_PREFERENCE corners = DWMWCP_DONOTROUND;
    DwmSetWindowAttribute(hwnd_, DWMWA_WINDOW_CORNER_PREFERENCE, &corners, sizeof(corners));
    ShowWindow(hwnd_, SW_SHOW); UpdateWindow(hwnd_);
    gray::EnsureHelper(directory_, pipe_);
    Submit({{"kind", "config_get"}}, [this](gray::Json response) { if (Good(response)) { ApplyView(response.at("config")); ApplyLocalModel(response.value("local_model",gray::Json::object())); } });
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
    if (wcscmp(type, L"STATIC") != 0) SetWindowSubclass(control, ControlProc, id, reinterpret_cast<DWORD_PTR>(this));
    controls_[id] = control;
    return control;
  }
  void Label(int id, const wchar_t* text, bool subtle = false) {
    Add(id, L"STATIC", text, SS_LEFT);
    if (subtle) { subtle_.insert(id); SendMessageW(controls_[id], WM_SETFONT, reinterpret_cast<WPARAM>(hint_), TRUE); }
  }
  void CreateControls() {
    Add(1, L"STATIC", L"GRAY", SS_LEFT); SendMessageW(controls_[1], WM_SETFONT, reinterpret_cast<WPARAM>(heading_), TRUE);
    std::wstring version=L"DEVELOPMENT";
    std::ifstream manifest(gray::ProgramDirectory()/L"manifest.json");
    if (manifest) {
      const auto package=gray::Json::parse(manifest,nullptr,false);
      if (package.is_object() && package.contains("version") && package["version"].is_string()) version=L"PREVIEW "+gray::Wide(package["version"].get<std::string>());
    }
    Label(21, L"IME / SETTINGS", true); Label(22, version.c_str(), true);
    Label(20, L"连接与模型"); SendMessageW(controls_[20], WM_SETFONT, reinterpret_cast<WPARAM>(heading_), TRUE);
    Label(2, L"配置服务与模型，让输入更贴近当前语境。", true);
    Add(NavConnection, L"BUTTON", L"连接与模型", BS_OWNERDRAW | WS_TABSTOP);
    Add(NavGeneration, L"BUTTON", L"生成设置", BS_OWNERDRAW | WS_TABSTOP);
    Add(NavAdvanced, L"BUTTON", L"高级参数", BS_OWNERDRAW | WS_TABSTOP);
    Add(NavLocal, L"BUTTON", L"本地增强", BS_OWNERDRAW | WS_TABSTOP);
    Add(NavAppearance,L"BUTTON",L"候选与外观",BS_OWNERDRAW | WS_TABSTOP);
    Add(NavTransfer,L"BUTTON",L"导入与导出",BS_OWNERDRAW | WS_TABSTOP);
    Add(NavPersonal,L"BUTTON",L"个人词",BS_OWNERDRAW | WS_TABSTOP);
    Add(NavLocalAI,L"BUTTON",L"本地 AI",BS_OWNERDRAW | WS_TABSTOP);
    Add(NavLearning,L"BUTTON",L"个性化学习",BS_OWNERDRAW | WS_TABSTOP);
    Add(Enable, L"BUTTON", L"启用在线模型辅助", BS_AUTOCHECKBOX | WS_TABSTOP);
    Label(25, L"本地输入持续可用", true);
    Label(3, L"服务地址"); Label(31, L"基础地址，或完整的 /chat/completions、/responses", true);
    Add(URL, L"EDIT", L"", ES_AUTOHSCROLL | WS_TABSTOP);
    Label(4, L"API 密钥");
    Label(32, L"由 Windows 加密保存在本机", true);
    Add(Key, L"EDIT", L"", ES_AUTOHSCROLL | ES_PASSWORD | WS_TABSTOP);
    Add(ClearKey, L"BUTTON", L"清除密钥", BS_OWNERDRAW | WS_TABSTOP);
    Label(5, L"模型");
    Add(Model, L"COMBOBOX", L"", CBS_DROPDOWN | CBS_OWNERDRAWFIXED | CBS_HASSTRINGS | CBS_AUTOHSCROLL | WS_VSCROLL | WS_TABSTOP);
    Add(Models, L"BUTTON", L"读取模型列表", BS_OWNERDRAW | WS_TABSTOP);
    Label(33, L"从服务读取可用模型，也可以直接填写模型名称。", true);
    Label(6, L"模型列表地址（可选）"); Label(34, L"留空时使用服务地址下的 /models。", true);
    Add(ModelsURL, L"EDIT", L"", ES_AUTOHSCROLL | WS_TABSTOP);
    const wchar_t* limits[] = {L"请求超时 / ms", L"最大输出 / tokens", L"触发停顿 / ms", L"文字语境 / 字"};
    for (int i = 0; i < 4; ++i) { Label(7+i, limits[i]); Add(Timeout+i, L"EDIT", L"", ES_NUMBER | ES_AUTOHSCROLL | WS_TABSTOP); }
    Label(11, L"思考强度");
    Add(Effort, L"COMBOBOX", L"", CBS_DROPDOWN | CBS_OWNERDRAWFIXED | CBS_HASSTRINGS | CBS_AUTOHSCROLL | WS_VSCROLL | WS_TABSTOP);
    for (const wchar_t* value : {L"（不指定）", L"none", L"minimal", L"low", L"medium", L"high", L"xhigh", L"max"}) SendMessageW(controls_[Effort], CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(value));
    Add(DisableThinking, L"BUTTON", L"关闭思考", BS_AUTOCHECKBOX | WS_TABSTOP);
    Label(50,L"最小发送间隔 / ms"); Add(Interval,L"EDIT",L"",ES_NUMBER | ES_AUTOHSCROLL | WS_TABSTOP);
    Add(Corrections,L"BUTTON",L"允许相邻字母纠错",BS_AUTOCHECKBOX | WS_TABSTOP);
    Add(Associations,L"BUTTON",L"允许语义联想",BS_AUTOCHECKBOX | WS_TABSTOP);
    Label(52,L"允许缩写展开、中英互译和上下文联想，例如 llm → 大语言模型。",true);
    Add(CloudFirst,L"BUTTON",L"云端优先第一候选",BS_AUTOCHECKBOX | WS_TABSTOP);
    Label(53,L"开启后，云端模型的第一条有效推荐将优先显示为第一候选；模型不可用时自动回退到本地排序。",true);
    Add(Diagnostics,L"BUTTON",L"查看预测诊断",BS_OWNERDRAW | WS_TABSTOP);
    Label(51,L"最多一个预测请求在途；后续输入合并为最新状态。",true);
    Label(35, L"仅在所选服务支持时生效，也可在高级参数中自行调整。", true);
    Label(36, L"读取当前输入框；长文本按光标前 75%、后 25% 截取。", true);
    Label(12, L"高级请求参数"); Label(37, L"JSON", true);
    Add(Extra, L"EDIT", L"{}", ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN | WS_TABSTOP);
    SendMessageW(controls_[Extra], WM_SETFONT, reinterpret_cast<WPARAM>(mono_), TRUE);
    Label(13, L"支持 temperature、top_p 等服务参数。模型、消息和流式开关由输入法管理。", true);
    Label(23, L"本地候选随时可用"); Label(24, L"可在生成设置中选择云端优先，开始选词后停止刷新。", true);
    Add(LocalEnable,L"BUTTON",L"使用万象语法模型",BS_AUTOCHECKBOX | WS_TABSTOP);
    Add(LocalDownload,L"BUTTON",L"下载模型",BS_OWNERDRAW | WS_TABSTOP);
    Add(LocalCancel,L"BUTTON",L"取消下载",BS_OWNERDRAW | WS_TABSTOP);
    Label(40,L"万象 LTS"); SendMessageW(controls_[40],WM_SETFONT,reinterpret_cast<WPARAM>(heading_),TRUE);
    Label(41,L"简体中文 / 本地语法模型",true);
    Label(42,L"未安装 · 约 420 MB",true);
    Label(43,L"按需下载，默认不占用模型存储空间。",true);
    Label(44,L"它根据词组搭配和句子上下文改善本地候选。",true);
    Label(45,L"基础雾凇拼音可独立使用，在线 LLM 也可以单独开启。",true);
    Label(46,L"模型来自 RIME-LMDG，采用 CC BY 4.0 许可。",true);
    const wchar_t* appearance_labels[]={L"每页候选数量 / 1–10",L"候选字号 / pt",L"编号字号 / pt",L"注释字号 / pt",L"常规配色",L"深色模式配色"};
    for (int i=0;i<6;++i) Label(60+i,appearance_labels[i]);
    for (int id : {PageSize,FontPoint,LabelFontPoint,CommentFontPoint}) Add(id,L"EDIT",L"",ES_NUMBER | ES_AUTOHSCROLL | WS_TABSTOP);
    for (int id : {Theme,DarkTheme}) Add(id,L"COMBOBOX",L"",CBS_DROPDOWNLIST | CBS_OWNERDRAWFIXED | CBS_HASSTRINGS | WS_VSCROLL | WS_TABSTOP);
    Label(66,L"候选字体"); Add(FontFace,L"EDIT",L"",ES_AUTOHSCROLL | WS_TABSTOP);
    Add(Horizontal,L"BUTTON",L"横向排列候选",BS_AUTOCHECKBOX | WS_TABSTOP);
    Label(67,L"保存后自动重新部署，候选窗会短暂刷新。保留其他自定义选项。",true);
    Label(70,L"导出已保存的设置");
    Label(71,L"包含服务地址、模型、生成参数和候选外观，可用于备份或迁移。",true);
    Add(IncludeKey,L"BUTTON",L"本次导出包含 API 密钥",BS_AUTOCHECKBOX | WS_TABSTOP);
    Label(72,L"默认不包含密钥。勾选后，密钥会以明文保存在导出文件中。",true);
    Add(ExportSettings,L"BUTTON",L"导出配置…",BS_OWNERDRAW | WS_TABSTOP);
    Label(73,L"导入配置文件");
    Label(74,L"确认内容后替换设置并重新部署。词库和个人词频不受影响。",true);
    Add(ImportSettings,L"BUTTON",L"导入配置…",BS_OWNERDRAW | WS_TABSTOP);
    Label(80,L"搜索词语或拼音",true);
    Add(WordSearch,L"EDIT",L"",ES_AUTOHSCROLL | WS_TABSTOP); SendMessageW(controls_[WordSearch],EM_SETLIMITTEXT,128,0);
    Add(WordRefresh,L"BUTTON",L"刷新",BS_OWNERDRAW | WS_TABSTOP);
    Add(WordList,WC_LISTVIEWW,L"",LVS_REPORT | LVS_OWNERDRAWFIXED | LVS_SINGLESEL | LVS_SHOWSELALWAYS | LVS_NOSORTHEADER | WS_TABSTOP);
    ListView_SetExtendedListViewStyle(controls_[WordList],LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
    ListView_SetBkColor(controls_[WordList],Field); ListView_SetTextBkColor(controls_[WordList],Field); ListView_SetTextColor(controls_[WordList],Ink);
    SetWindowSubclass(ListView_GetHeader(controls_[WordList]),ControlProc,WordHeader,reinterpret_cast<DWORD_PTR>(this));
    const wchar_t* columns[]={L"词语",L"来源",L"排序词频",L"本机次数"};
    for (int i=0;i<4;++i) { LVCOLUMNW column{};column.mask=LVCF_TEXT | LVCF_WIDTH;column.pszText=const_cast<wchar_t*>(columns[i]);column.cx=S(130);ListView_InsertColumn(controls_[WordList],i,&column); }
    Label(81,L"尚未读取个人词",true); Label(82,L"选择一个词，查看或修改词频。"); Label(83,L"",true);
    Label(84,L"排序词频",true); Label(85,L"手动词频会随后续使用增减；真实使用次数单独保留。",true);
    Add(WordFrequency,L"EDIT",L"",ES_NUMBER | ES_AUTOHSCROLL | WS_TABSTOP); SendMessageW(controls_[WordFrequency],EM_SETLIMITTEXT,10,0);
    Add(WordSave,L"BUTTON",L"应用词频",BS_OWNERDRAW | WS_TABSTOP);
    Add(WordReset,L"BUTTON",L"恢复自动",BS_OWNERDRAW | WS_TABSTOP);
    Add(WordClear,L"BUTTON",L"清除学习…",BS_OWNERDRAW | WS_TABSTOP);
    Add(WordPrev,L"BUTTON",L"上一页",BS_OWNERDRAW | WS_TABSTOP); Add(WordNext,L"BUTTON",L"下一页",BS_OWNERDRAW | WS_TABSTOP);
    const DWORD combo_style=CBS_DROPDOWNLIST|CBS_OWNERDRAWFIXED|CBS_HASSTRINGS|WS_TABSTOP|WS_VSCROLL;
    const auto combo=[this,combo_style](int id,std::initializer_list<const wchar_t*> choices) {
      Add(id,L"COMBOBOX",L"",combo_style);
      for (auto choice : choices) SendMessageW(controls_[id],CB_ADDSTRING,0,reinterpret_cast<LPARAM>(choice));
    };
    combo(RankMode,{L"本地 AI 全量排序",L"传统 Rime 排序",L"在线 AI 辅助"});
    combo(RankModel,{L"自动选择",L"8M",L"25M"});
    combo(RankDevice,{L"自动（最快）",L"CPU",L"NVIDIA GPU（需要兼容运行库）"});
    combo(RankPool,{L"32",L"64",L"128"});
    const wchar_t* rank_labels[]={L"排序模式",L"模型",L"推理设备",L"候选池大小",L"CPU 线程（0 为自动）",L"延迟预算 / ms",L"上下文 / 字"};
    for (int i=0;i<7;++i) Label(1000+i,rank_labels[i],true);
    for (int id : {RankThreads,RankBudget,RankContext,LearnStrength,LearnDays,LearnFeatures}) Add(id,L"EDIT",L"",ES_NUMBER|ES_AUTOHSCROLL|WS_TABSTOP);
    Add(RankDynamic,L"BUTTON",L"允许根据延迟切换后端",BS_AUTOCHECKBOX|WS_TABSTOP);
    Add(RankRefresh,L"BUTTON",L"刷新状态",BS_OWNERDRAW|WS_TABSTOP);
    Add(RankCalibrate,L"BUTTON",L"重新校准",BS_OWNERDRAW|WS_TABSTOP);
    Add(RankReport,L"EDIT",L"",ES_MULTILINE|ES_READONLY|ES_AUTOVSCROLL|WS_VSCROLL|WS_TABSTOP);
    Add(LearnEnable,L"BUTTON",L"自动学习已确认的选词",BS_AUTOCHECKBOX|WS_TABSTOP);
    Add(LearnScene,L"BUTTON",L"按应用场景学习",BS_AUTOCHECKBOX|WS_TABSTOP);
    Label(1010,L"学习强度 / 1–100",true); Label(1011,L"保留天数 / 1–365",true); Label(1012,L"参数数量上限 / 1024–65536",true);
    Label(1013,L"排除应用（用逗号分隔，例如 notepad.exe）",true);
    Add(LearnExcluded,L"EDIT",L"",ES_AUTOHSCROLL|WS_TABSTOP);
    Label(1014,L"参数在本机加密保存。受保护或无法确认的输入框跳过学习。",true);
    Add(LearnReport,L"EDIT",L"",ES_MULTILINE|ES_READONLY|ES_AUTOVSCROLL|WS_VSCROLL|WS_TABSTOP);
    Add(LearnImport,L"BUTTON",L"导入…",BS_OWNERDRAW|WS_TABSTOP);
    Add(LearnExport,L"BUTTON",L"导出…",BS_OWNERDRAW|WS_TABSTOP);
    Add(LearnReset,L"BUTTON",L"重置…",BS_OWNERDRAW|WS_TABSTOP);
    Add(Save, L"BUTTON", L"保存设置", BS_OWNERDRAW | WS_TABSTOP);
    Add(Close, L"BUTTON", L"关闭", BS_OWNERDRAW | WS_TABSTOP);
    Label(Status, L"正在读取设置…", true);
    for (int id : {Model, Effort, Theme, DarkTheme,RankMode,RankModel,RankDevice,RankPool}) {
      SetWindowTheme(controls_[id], L"", L"");
      SendMessageW(controls_[id], CB_SETITEMHEIGHT, -1, S(24)); SendMessageW(controls_[id], CB_SETITEMHEIGHT, 0, S(30));
      COMBOBOXINFO info{sizeof(info)};
      if (GetComboBoxInfo(controls_[id], &info) && info.hwndItem) SetWindowSubclass(info.hwndItem, ControlProc, id, reinterpret_cast<DWORD_PTR>(this));
    }
    SendMessageW(controls_[Key], EM_SETPASSWORDCHAR, 0x25cf, 0);
    dispatch_->Bind(hwnd_, kDispatch);
    SetTimer(hwnd_, 1, 250, nullptr);
    Layout();
  }
  void Place(int id, int x, int y, int w, int h) { MoveWindow(controls_[id], S(x), S(y), S(w), S(h), TRUE); }
  void Box(int id, int x, int y, int w, int h = 40) {
    frames_[id] = {S(x), S(y), S(x+w), S(y+h)};
    if (id == Model || id == Effort || id == Theme || id == DarkTheme || (id>=RankMode && id<=RankPool)) Place(id, x+2, y+5, w-4, 220);
    else if (id == Extra || id == RankReport || id == LearnReport) Place(id, x+12, y+10, w-24, h-20);
    else Place(id, x+12, y+10, w-24, 21);
  }
  void Layout() {
    if (!controls_.count(Status)) return;
    RECT client{}; GetClientRect(hwnd_, &client);
    int width = MulDiv(client.right, 96, static_cast<int>(dpi_)) - 250;
    int height = MulDiv(client.bottom, 96, static_cast<int>(dpi_));
    const int x = 214;
    std::set<int> visible{1,2,20,21,22,Save,Close,Status,NavConnection,NavGeneration,NavAdvanced,NavLocal,NavAppearance,NavTransfer,NavPersonal,NavLocalAI,NavLearning};
    if (page_ < 4) { visible.insert(page_ == 3 ? LocalEnable : Enable); visible.insert(25); }
    if (page_ == 5 || page_ == 6) visible.erase(Save);
    frames_.clear();
    if (page_ == 0) visible.insert({3,4,5,23,24,31,32,33,URL,Key,ClearKey,Model,Models});
    else if (page_ == 1) visible.insert({7,8,9,10,11,36,50,52,53,Timeout,Tokens,Debounce,Context,Effort,DisableThinking,Interval,Corrections,Diagnostics,Associations,CloudFirst});
    else if (page_ == 2) visible.insert({6,12,13,34,37,ModelsURL,Extra});
    else if (page_ == 3) { visible.insert({40,41,42,43,44,45,46,LocalDownload}); if (download_active_) visible.insert(LocalCancel); }
    else if (page_ == 4) visible.insert({60,61,62,63,64,65,66,67,PageSize,FontPoint,LabelFontPoint,CommentFontPoint,Theme,DarkTheme,FontFace,Horizontal});
    else if (page_ == 5) visible.insert({70,71,72,73,74,IncludeKey,ExportSettings,ImportSettings});
    else if (page_ == 6) visible.insert({80,81,82,83,84,85,WordSearch,WordList,WordFrequency,WordSave,WordReset,WordClear,WordPrev,WordNext,WordRefresh});
    else if (page_ == 7) visible.insert({1000,1001,1002,1003,1004,1005,1006,RankMode,RankModel,RankDevice,RankPool,RankThreads,RankBudget,RankContext,RankDynamic,RankRefresh,RankCalibrate,RankReport});
    else visible.insert({1010,1011,1012,1013,1014,LearnEnable,LearnScene,LearnStrength,LearnDays,LearnFeatures,LearnExcluded,LearnReport,LearnImport,LearnExport,LearnReset});
    for (auto [id, control] : controls_) ShowWindow(control, visible.count(id) ? SW_SHOWNA : SW_HIDE);
    const wchar_t* titles[] = {L"连接与模型", L"生成设置", L"高级参数", L"本地增强",L"候选与外观",L"导入与导出",L"个人词",L"本地 AI",L"个性化学习"};
    const wchar_t* descriptions[] = {L"配置在线辅助模式使用的服务与模型。", L"调整响应节奏、文字语境与模型的思考方式。", L"为不同的服务配置独立地址和自定义请求参数。", L"为日常中文输入选择可选的离线语法模型。",L"调整候选数量、字号、排列方式和配色。",L"将当前配置保存为文件，或从文件恢复。",L"管理个人导入词、自定义短语和本机学习记录。",L"选择候选排序模式，查看设备与校准结果。",L"管理本地排序模型的学习和存储。"};
    SetWindowTextW(controls_[20], titles[page_]); SetWindowTextW(controls_[2], descriptions[page_]);
    Place(1, 25, 28, 140, 40); Place(21, 26, 73, 140, 18); Place(22, 26, height-42, 140, 20);
    for (int i = 0; i < 9; ++i) Place(NavConnection+i, 12, 132+i*45, 156, 38);
    SetWindowTextW(controls_[Save],page_==4 ? L"保存并应用" : L"保存设置");
    EnableWindow(controls_[Save],!transfer_busy_ && !appearance_deploy_ && (page_!=4 || appearance_loaded_));
    for (int id : {ExportSettings,ImportSettings,IncludeKey}) EnableWindow(controls_[id],!transfer_busy_ && !appearance_deploy_ && view_.contains("options"));
    Place(20, x, 28, width, 40); Place(2, x, 77, width, 22);
    Place(Enable, x, 115, 230, 26); Place(25, x+width-200, 120, 200, 18);
    Place(LocalEnable,x,115,230,26);
    if (page_ == 0) {
      Place(3, x, 177, 150, 22); Place(31, x+160, 181, width-160, 18); Box(URL, x, 207, width);
      Place(4, x, 270, 130, 22); Place(32, x+150, 274, width-150, 18); Box(Key, x, 300, width-116); Place(ClearKey, x+width-104, 300, 104, 40);
      Place(5, x, 364, width, 22); Box(Model, x, 394, width-144); Place(Models, x+width-130, 394, 130, 40);
      Place(33, x, 450, width, 20); Place(23, x+20, 500, width-40, 24); Place(24, x+20, 532, width-40, 20);
    } else if (page_ == 1) {
      int column = (width-24)/2;
      const int labels[] = {7,8,9,50,10,11}, fields[] = {Timeout,Tokens,Debounce,Interval,Context,Effort};
      for (int i = 0; i < 6; ++i) { int left = x+(i%2)*(column+24), top = 165+(i/2)*78; Place(labels[i], left, top, column, 22); Box(fields[i], left, top+27, column); }
      Place(Corrections,x,400,column,26); Place(DisableThinking,x+column+24,400,column,26);
      Place(Associations,x,432,width,26); Place(52,x,458,width,22);
      Place(CloudFirst,x,482,width,26); Place(53,x,509,width,38);
      Place(36,x,554,width-155,38); Place(Diagnostics,x+width-140,552,140,38);
    } else if (page_ == 2) {
      Place(6, x, 180, width, 22); Box(ModelsURL, x, 210, width); Place(34, x, 263, width, 20);
      Place(12, x, 312, width-80, 24); Place(37, x+width-42, 318, 42, 18); Box(Extra, x, 345, width, 208); Place(13, x, 568, width, 38);
    } else if (page_ == 3) {
      Place(40,x,190,width,40); Place(41,x,240,width,22); Place(42,x,292,width-210,22);
      Place(LocalDownload,x+width-130,279,130,40); Place(LocalCancel,x+width-230,279,88,40);
      Place(43,x,360,width,30); Place(44,x,432,width,25); Place(45,x,468,width,35); Place(46,x,545,width,22);
    } else if (page_ == 4) {
      int column=(width-24)/2;
      const int fields[]={PageSize,FontPoint,LabelFontPoint,CommentFontPoint,Theme,DarkTheme};
      for (int i=0;i<6;++i) {const int left=x+(i%2)*(column+24),top=173+(i/2)*83;Place(60+i,left,top,column,22);Box(fields[i],left,top+27,column);}
      Place(66,x,428,width,22);Box(FontFace,x,455,width);Place(Horizontal,x,519,width,26);Place(67,x,566,width,38);
    } else if (page_ == 5) {
      Place(70,x,167,width,26); Place(71,x,207,width,42);
      Place(IncludeKey,x,267,width,26); Place(72,x,305,width,42); Place(ExportSettings,x,361,150,40);
      Place(73,x,443,width,26); Place(74,x,483,width,42); Place(ImportSettings,x,541,150,40);
    } else if (page_ == 6) {
      Place(80,x,130,width,20); Box(WordSearch,x,160,width-100);Place(WordRefresh,x+width-88,160,88,40);
      Place(WordList,x,210,width,176);
      const int proportions[]={35,33,16,16}; for (int i=0;i<4;++i) ListView_SetColumnWidth(controls_[WordList],i,S((width-20)*proportions[i]/100));
      Place(81,x,407,width-185,24); Place(WordPrev,x+width-172,398,80,34);Place(WordNext,x+width-80,398,80,34);
      Place(82,x,442,width,24); Place(83,x,470,width,22); Place(84,x,496,118,18);
      Box(WordFrequency,x,522,136);Place(WordSave,x+148,522,105,40);Place(WordReset,x+265,522,110,40);Place(WordClear,x+387,522,width-387,40);
      Place(85,x,574,width,28); UpdateWordControls();
    } else if (page_ == 7) {
      const int column=(width-24)/2;
      for (int i=0;i<7;++i) {
        const int left=x+(i%2)*(column+24),top=115+(i/2)*65;
        Place(1000+i,left,top,column,20); Box(RankMode+i,left,top+21,column,36);
      }
      Place(RankDynamic,x+column+24,327,column,32);
      Place(RankRefresh,x,379,106,34); Place(RankCalibrate,x+118,379,108,34);
      Box(RankReport,x,426,width,std::max(82,height-493));
    } else {
      const int column=(width-24)/2;
      Place(LearnEnable,x,115,column,25); Place(LearnScene,x+column+24,115,column,25);
      for (int i=0;i<3;++i) {
        const int left=x+(i%2)*(column+24),top=153+(i/2)*60;
        Place(1010+i,left,top,column,18); Box(LearnStrength+i,left,top+19,column,36);
      }
      Place(1013,x,275,width,20); Box(LearnExcluded,x,297,width,36);
      Place(1014,x,346,width,25);
      Place(LearnExport,x,380,100,34); Place(LearnImport,x+110,380,100,34); Place(LearnReset,x+220,380,100,34);
      Box(LearnReport,x,426,width,std::max(82,height-493));
    }
    Place(Status, x, height-56, width-246, 38); Place(Close, x+width-222, height-58, 80, 38); Place(Save, x+width-130, height-58, 130, 38);
    InvalidateRect(hwnd_, nullptr, TRUE);
  }
  std::string Text(int id) const {
    int size = GetWindowTextLengthW(controls_.at(id));
    std::wstring value(size+1, L'\0'); GetWindowTextW(controls_.at(id), value.data(), size+1); value.resize(size);
    return gray::UTF8(value);
  }
  void Text(int id, const std::string& value) {
    std::string rendered;
    if (id == Extra) { for (size_t i=0;i<value.size();++i) { if (value[i]=='\n' && (i==0 || value[i-1]!='\r')) rendered+='\r'; rendered+=value[i]; } }
    SetWindowTextW(controls_[id], gray::Wide(id==Extra ? rendered : value).c_str());
  }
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
      ,{"local_model_not_installed",L"请先下载万象模型，再勾选启用并保存。"}
      ,{"local_model_release_changed",L"上游模型版本已变化，当前下载未通过版本检查。"}
      ,{"local_model_checksum_failed",L"模型文件校验失败，请重新下载。"}
      ,{"word_engine_unavailable",L"输入引擎暂不可用，请稍后刷新个人词页。"}
      ,{"word_directory_mismatch",L"设置窗口与输入引擎使用不同的个人目录，未执行修改。"}
      ,{"word_not_found",L"该词的记录已变化，请刷新后重试。"}
      ,{"invalid_word_frequency",L"排序词频需填写 0 到 1000000000 之间的整数。"}
      ,{"word_save_failed",L"个人词记录保存失败，请重试。"}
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
    const auto rank=options.value("ranking",gray::Json::object());
    const auto mode=options.value("ranking_mode",std::string("local"));
    SendMessageW(controls_[RankMode],CB_SETCURSEL,mode=="rime" ? 1 : mode=="online" ? 2 : 0,0);
    const auto model=rank.value("model",std::string());
    SendMessageW(controls_[RankModel],CB_SETCURSEL,model=="8M" ? 1 : model=="25M" ? 2 : 0,0);
    const auto device=rank.value("device",std::string());
    SendMessageW(controls_[RankDevice],CB_SETCURSEL,device=="cpu" ? 1 : device=="cuda" ? 2 : 0,0);
    const auto pool=rank.value("pool",64);
    SendMessageW(controls_[RankPool],CB_SETCURSEL,pool==32 ? 0 : pool==128 ? 2 : 1,0);
    const auto rank_number=[&](int id,const char* key,int default_value) {
      int value=rank.value(key,default_value);
      Text(id,std::to_string(value>0 ? value : default_value));
    };
    rank_number(RankThreads,"threads",0); rank_number(RankBudget,"budget_ms",30); rank_number(RankContext,"context_chars",48);
    rank_number(LearnStrength,"strength",50); rank_number(LearnDays,"retention_days",90); rank_number(LearnFeatures,"max_features",32768);
    SendMessageW(controls_[RankDynamic],BM_SETCHECK,rank.value("disable_dynamic",false) ? BST_UNCHECKED : BST_CHECKED,0);
    SendMessageW(controls_[LearnEnable],BM_SETCHECK,rank.value("pause_learning",false) ? BST_UNCHECKED : BST_CHECKED,0);
    SendMessageW(controls_[LearnScene],BM_SETCHECK,rank.value("scene_learning",false) ? BST_CHECKED : BST_UNCHECKED,0);
    std::string exclusions;
    const auto excluded=rank.value("excluded_apps",gray::Json::array());
    if (excluded.is_array()) for (const auto& app : excluded) {
      if (!exclusions.empty()) exclusions += ", ";
      exclusions += app.get<std::string>();
    }
    Text(LearnExcluded,exclusions);
    SendMessageW(controls_[Enable], BM_SETCHECK, options.value("enabled", false) ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(controls_[LocalEnable], BM_SETCHECK, options.value("local_model_enabled", false) ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(controls_[Corrections], BM_SETCHECK, options.value("allow_corrections", true) ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(controls_[Associations], BM_SETCHECK, options.value("allow_associations", true) ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(controls_[CloudFirst], BM_SETCHECK, options.value("cloud_first", false) ? BST_CHECKED : BST_UNCHECKED, 0);
    Text(Interval,std::to_string(options.value("request_interval_ms",1000)));
    for (auto [id, field] : std::vector<std::pair<int, const char*>>{{URL,"api_url"},{ModelsURL,"models_url"},{Model,"model"}}) Text(id, options.value(field, ""));
    for (auto [id, field] : std::vector<std::pair<int, const char*>>{{Timeout,"timeout_ms"},{Tokens,"max_output_tokens"},{Debounce,"debounce_ms"},{Context,"context_chars"}}) Text(id, std::to_string(options.at(field).get<int>()));
    Text(Extra, options.value("extra_body", gray::Json::object()).dump(2));
    Text(Key, ""); clear_key_ = false;
    SetWindowTextW(controls_[32],view.value("has_key",false) ? L"密钥已保存，输入框留空不会清除" : L"由 Windows 加密保存在本机");
    SendMessageW(controls_[Key], EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(view.value("has_key", false) ? L"已保存密钥，留空保持不变" : L"填写密钥，无鉴权服务可留空"));
    loading_ = false; SyncThinkingFromJSON(); Layout();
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
    if (transfer_busy_ || appearance_deploy_) return;
    if (!view_.contains("options")) { StatusText(L"尚未读取设置，请稍后重试。"); return; }
    auto options = view_["options"];
    const auto selected=[this](int id) { return std::max<LRESULT>(0,SendMessageW(controls_[id],CB_GETCURSEL,0,0)); };
    const auto checked=[this](int id) { return SendMessageW(controls_[id],BM_GETCHECK,0,0)==BST_CHECKED; };
    const char* modes[]={"local","rime","online"},*models[]={"auto","8M","25M"},*devices[]={"auto","cpu","cuda"};
    const int sizes[]={32,64,128};
    options["ranking_mode"] = modes[selected(RankMode)];
    gray::Json excluded=gray::Json::array();
    std::istringstream names(Text(LearnExcluded));
    std::string item;
    while (std::getline(names,item,',')) {
      const auto first=item.find_first_not_of(" \t"),last=item.find_last_not_of(" \t");
      if (first!=std::string::npos) excluded.push_back(item.substr(first,last-first+1));
    }
    options["ranking"]={{"model",models[selected(RankModel)]},{"device",devices[selected(RankDevice)]},{"pool",sizes[selected(RankPool)]},
       {"threads",Number(RankThreads)},{"budget_ms",Number(RankBudget)},{"context_chars",Number(RankContext)},
       {"disable_dynamic",!checked(RankDynamic)},{"pause_learning",!checked(LearnEnable)},{"scene_learning",checked(LearnScene)},
       {"strength",Number(LearnStrength)},{"retention_days",Number(LearnDays)},{"max_features",Number(LearnFeatures)},{"excluded_apps",excluded}};
    options["enabled"] = SendMessageW(controls_[Enable], BM_GETCHECK, 0, 0) == BST_CHECKED;
    options["local_model_enabled"] = SendMessageW(controls_[LocalEnable], BM_GETCHECK, 0, 0) == BST_CHECKED;
    options["api_url"] = Text(URL); options["models_url"] = Text(ModelsURL); options["model"] = Text(Model);
    options["timeout_ms"] = Number(Timeout); options["max_output_tokens"] = Number(Tokens);
    options["debounce_ms"] = Number(Debounce); options["context_chars"] = Number(Context);
    options["request_interval_ms"] = Number(Interval);
    options["allow_corrections"] = SendMessageW(controls_[Corrections],BM_GETCHECK,0,0) == BST_CHECKED;
    options["allow_associations"] = SendMessageW(controls_[Associations],BM_GETCHECK,0,0) == BST_CHECKED;
    options["cloud_first"] = SendMessageW(controls_[CloudFirst],BM_GETCHECK,0,0) == BST_CHECKED;
    options["extra_body"] = gray::Json::parse(Text(Extra));
    if (!options["extra_body"].is_object()) throw std::runtime_error("高级参数应为 JSON 对象");
    auto key = Text(Key); std::string action = !key.empty() ? "replace" : clear_key_ ? "clear" : "keep";
    EnableWindow(controls_[Save], FALSE); StatusText(L"正在保存设置…");
    Submit({{"kind", "config_save"}, {"config_update", {{"options", options}, {"key_action", action}, {"api_key", key}}}}, [this](gray::Json response) {
      EnableWindow(controls_[Save], TRUE);
      if (!Good(response)) return;
      ApplyView(response.at("config")); StatusText(response.at("config").value("has_key",false) ? L"已保存，密钥已加密保留。" : L"已保存，新请求将使用当前配置。");
      if (auto server = FindWindowExW(HWND_MESSAGE, nullptr, L"GrayIMEPredictionController", nullptr)) PostMessageW(server, kSettingsChanged, 0, 0);
    });
  }
  void RefreshRanking(bool recalibrate=false) {
    Submit({{"kind",recalibrate ? "local_rank_calibrate" : "local_rank_status"}},[this,recalibrate](gray::Json response) {
      if (!Good(response)) return;
      const auto status=response.value("rank_status",gray::Json::object());
      const auto learn=status.value("learning",gray::Json::object());
      const auto quality=status.value("helper_latency",gray::Json::object());
      std::wostringstream report,learning;
      report << std::fixed << std::setprecision(2);
      if (status.value("model_loaded",false)) {
        report << L"模型 " << gray::Wide(status.value("model_name","")) << L" / " << gray::Wide(status.value("model_version","").substr(0,12))
          << L" · " << status.value("model_size",0)/1048576.0 << L" MiB\r\n"
          << gray::Wide(status.value("execution_provider","")) << L" · CPU 线程 " << status.value("cpu_threads",0) << L"\r\n"
          << L"已评分 " << status.value("candidates_scored",0) << L" / " << status.value("candidates_generated",0)
          << L" · 最近推理 " << status.value("inference_ms",0.0) << L" ms · 缓存命中 " << 100*status.value("cache_hit_rate",0.0) << L"%\r\n";
        if (quality.value("p95_ms",0.0)>0) report << L"协助进程 P50 / P95 / P99  " << quality.value("p50_ms",0.0)
            << L" / " << quality.value("p95_ms",0.0) << L" / " << quality.value("p99_ms",0.0) << L" ms\r\n";
      } else report << L"本地模型尚未就绪。\r\n";
      const auto unavailable=status.value("requested_backend_unavailable",std::string());
      if (!unavailable.empty()) report << L"后端状态  " << gray::Wide(unavailable) << L"\r\n";
      std::ifstream diagnostics(directory_/L"prediction-status.json");
      const auto published=gray::Json::parse(diagnostics,nullptr,false);
      if (published.is_object() && published.value("ranking_mode","")=="local") {
        report << L"按键至候选发布 P95 " << published.value("latency_p95_ms",0.0) << L" ms · 回退 "
          << published.value("fallback_count",0) << L" · 后端切换 " << status.value("backend_switch_count",0) << L"\r\n";
      }
      const auto benchmark=response.value("calibration",gray::Json::object());
      if (benchmark.is_object() && benchmark.contains("trials")) {
        report << L"最近校准 " << gray::Wide(benchmark.value("time","").substr(0,19)) << L"\r\n";
        const auto best=benchmark.value("best",gray::Json::object());
        report << L"自动配置（64 条） " << gray::Wide(best.value("model","")) << L" / " << gray::Wide(best.value("provider",""))
          << L" / " << best.value("threads",0) << L" 线程\r\n";
        for (const auto& trial : benchmark.at("trials")) {
          report << gray::Wide(trial.value("model","")) << L"  " << gray::Wide(trial.value("provider",""))
            << L"  " << trial.value("threads",0) << L" 线程  " << trial.value("pool",0) << L" 条  ";
          const auto reason=trial.value("unavailable",std::string());
          if (reason.empty()) report << L"P95 " << trial.value("p95_ms",0.0) << L" ms";
          else report << gray::Wide(reason);
          report << L"\r\n";
        }
      } else report << L"校准结果暂无。\r\n";
      Text(RankReport,gray::UTF8(report.str()));
      learning << (learn.value("learning_enabled",false) ? L"学习已开启" : L"学习已暂停")
        << L" · 样本 " << learn.value("training_samples",0) << L" · 更新 " << learn.value("model_updates",0)
        << L" · 待处理 " << learn.value("pending_training_samples",0) << L"\r\n"
        << L"模型版本 " << learn.value("personalization_version",0) << L" · 文件 " << learn.value("personal_model_size",0) << L" 字节\r\n";
      if (learn.value("training_samples",0)>0) {
        learning << L"最近训练 " << gray::Wide(learn.value("last_training_time","").substr(0,19)) << L"\r\n";
        if (learn.contains("first_candidate_selection_rate") && learn["first_candidate_selection_rate"].is_number())
          learning << L"空格首选反馈 " << std::fixed << std::setprecision(1) << 100*learn["first_candidate_selection_rate"].get<double>() << L"%\r\n";
        if (learn.contains("correction_rate") && learn["correction_rate"].is_number())
          learning << L"显式跳过反馈 " << 100*learn["correction_rate"].get<double>() << L"%\r\n";
      } else learning << L"样本不足\r\n";
      if (learn.value("storage_error",false)) learning << L"个人模型保存失败。\r\n";
      Text(LearnReport,gray::UTF8(learning.str()));
      if (recalibrate) StatusText(L"校准已排队。完成后可刷新查看结果。");
    });
  }
  void PersonalFile(int id) {
    const bool reset=id==LearnReset,exporting=id==LearnExport;
    const auto path=reset ? std::filesystem::path{} : gray::SettingsFileDialog(hwnd_,exporting,true);
    if (!reset && path.empty()) return;
    if (!exporting && MessageBoxW(hwnd_,reset ? L"清除已学习的本地排序参数？" : L"用此文件覆盖本地排序参数？",
      L"确认个人模型变更",MB_ICONWARNING|MB_YESNO|MB_DEFBUTTON2)!=IDYES) return;
    Submit({{"kind",reset ? "personal_reset" : exporting ? "personal_export" : "personal_import"},
       {"profile_path",gray::UTF8(path.wstring())},{"confirm",!exporting}},[this](gray::Json response) {
      if (Good(response)) { StatusText(L"个人模型操作完成。"); RefreshRanking(); }
    });
  }
  void Command(int id, int notification) {
    if (loading_) return;
    try {
      if (id >= NavConnection && id <= NavLearning && notification == BN_CLICKED) {
        page_ = id-NavConnection; Layout();
        if (page_==3) Submit({{"kind","local_model_status"}},[this](gray::Json response) { if (Good(response)) ApplyLocalModel(response.value("local_model",gray::Json::object())); });
        if (page_==4 && !appearance_loaded_) Submit({{"kind","appearance_get"}},[this](gray::Json response) { if (Good(response)) ApplyAppearance(response.at("appearance")); });
        if (page_==6) ScheduleWordSearch(false);
        if (page_>=7) RefreshRanking();
        return;
      }
      if ((id == URL || id == Key || id == ModelsURL) && notification == EN_CHANGE) ++form_version_;
      if (id == WordSearch && notification == EN_CHANGE) ScheduleWordSearch(true);
      if (id == Extra && notification == EN_CHANGE) SyncThinkingFromJSON();
      if (id == Effort && notification == CBN_SELCHANGE) {
        auto index = SendMessageW(controls_[Effort], CB_GETCURSEL, 0, 0);
        if (index != CB_ERR) { wchar_t value[128]{}; SendMessageW(controls_[Effort], CB_GETLBTEXT, index, reinterpret_cast<LPARAM>(value)); Text(Effort,gray::UTF8(value)); }
      }
      if (id == Effort && (notification == CBN_EDITCHANGE || notification == CBN_SELCHANGE)) ThinkingChanged();
      if (notification != BN_CLICKED) return;
      if (id == DisableThinking) ThinkingChanged();
      if (id == ClearKey) { clear_key_ = true; Text(Key, ""); StatusText(L"保存后将清除密钥。"); }
      if (id == Models) FetchModels();
      if (id == Diagnostics) {
        const auto path = directory_/L"prediction-status.json";
        if (!std::filesystem::exists(path)) StatusText(L"还没有预测诊断记录，在线输入后会显示结果和拒绝原因。");
        else ShellExecuteW(hwnd_,L"open",path.c_str(),nullptr,nullptr,SW_SHOWNORMAL);
      }
      if (id == LocalDownload) DownloadLocalModel();
      if (id == LocalCancel && download_task_) { download_task_->Cancel(); download_task_ = nullptr; download_active_ = false; StatusText(L"已取消下载。"); ApplyLocalModel(gray::Json::object()); Layout(); }
      if (id == ExportSettings) ExportConfiguration();
      if (id == ImportSettings) ImportConfiguration();
      if (id == WordRefresh) ScheduleWordSearch(false);
      if (id == WordPrev && !words_busy_) { words_offset_=std::max(0,words_offset_-50); QueryWords(); }
      if (id == WordNext && !words_busy_) { words_offset_+=static_cast<int>(word_rows_.size()); QueryWords(); }
      if (id == WordSave) ChangeWord(L"weight");
      if (id == WordReset) ChangeWord(L"reset");
      if (id == WordClear) ChangeWord(L"clear");
      if (id==RankRefresh || id==RankCalibrate) RefreshRanking(id==RankCalibrate);
      if (id==LearnImport || id==LearnExport || id==LearnReset) PersonalFile(id);
      if (id == Save || id == IDOK) { if (page_==4) SaveAppearance(); else if (page_<5 || page_>=7) SaveSettings(); else if (page_==6 && GetFocus()==controls_[WordFrequency]) ChangeWord(L"weight"); }
      if (id == Close || id == IDCANCEL) DestroyWindow(hwnd_);
    } catch (const std::exception&) { StatusText(L"字段格式有误，请检查数字和高级参数 JSON。"); }
  }
  void ApplyAppearance(const gray::Json& view) {
    loading_=true; appearance_view_=view;
    const auto& options=view.at("options");
    for (auto [id,key] : std::vector<std::pair<int,const char*>>{{PageSize,"page_size"},{FontPoint,"font_point"},{LabelFontPoint,"label_font_point"},{CommentFontPoint,"comment_font_point"}}) Text(id,std::to_string(options.at(key).get<int>()));
    Text(FontFace,options.at("font_face"));
    SendMessageW(controls_[Horizontal],BM_SETCHECK,options.value("horizontal",false) ? BST_CHECKED : BST_UNCHECKED,0);
    for (auto [id,key] : std::vector<std::pair<int,const char*>>{{Theme,"color_scheme"},{DarkTheme,"color_scheme_dark"}}) {
      SendMessageW(controls_[id],CB_RESETCONTENT,0,0);
      int selected=0,index=0;
      for (const auto& theme : view.at("themes")) {
        const auto label=gray::Wide(theme.value("name","")+" / "+theme.value("id",""));
        SendMessageW(controls_[id],CB_ADDSTRING,0,reinterpret_cast<LPARAM>(label.c_str()));
        if (theme["id"]==options[key]) selected=index;
        ++index;
      }
      SendMessageW(controls_[id],CB_SETCURSEL,selected,0);
    }
    appearance_loaded_=true;loading_=false;Layout();
  }
  void SaveAppearance() {
    if (!appearance_loaded_ || appearance_deploy_ || transfer_busy_) return;
    gray::Json options=appearance_view_.at("options");
    for (auto [id,key] : std::vector<std::pair<int,const char*>>{{PageSize,"page_size"},{FontPoint,"font_point"},{LabelFontPoint,"label_font_point"},{CommentFontPoint,"comment_font_point"}}) options[key]=Number(id);
    options["font_face"]=Text(FontFace);
    options["horizontal"]=SendMessageW(controls_[Horizontal],BM_GETCHECK,0,0)==BST_CHECKED;
    for (auto [id,key] : std::vector<std::pair<int,const char*>>{{Theme,"color_scheme"},{DarkTheme,"color_scheme_dark"}}) {
      const auto index=SendMessageW(controls_[id],CB_GETCURSEL,0,0);
      if (index<0 || index>=static_cast<LRESULT>(appearance_view_.at("themes").size())) throw std::runtime_error("invalid_theme");
      options[key]=appearance_view_["themes"][index]["id"];
    }
    EnableWindow(controls_[Save],FALSE);StatusText(L"正在保存候选与外观…");
    Submit({{"kind","appearance_save"},{"appearance_update",options}},[this](gray::Json response) {
      EnableWindow(controls_[Save],TRUE);if (!Good(response)) return;
      ApplyAppearance(response.at("appearance"));
      StartDeployment();
    });
  }
  void StartDeployment() {
      const auto program=gray::ProgramDirectory()/L"GrayIMEDeployer.exe";
      auto command=gray::QuoteArgument(program.wstring())+L" /deploy";
      STARTUPINFOW startup{sizeof(startup)};startup.dwFlags=STARTF_USESHOWWINDOW;startup.wShowWindow=SW_HIDE;
      PROCESS_INFORMATION process{};
      if (!CreateProcessW(program.c_str(),command.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,program.parent_path().c_str(),&startup,&process)) {StatusText(L"配置已保存，启动重新部署失败。请使用托盘菜单重新部署。");return;}
      CloseHandle(process.hThread);appearance_deploy_=process.hProcess;Layout();StatusText(L"配置已保存，正在重新部署…");
  }
  void PollAppearanceDeployment() {
    if (!appearance_deploy_ || WaitForSingleObject(appearance_deploy_,0)!=WAIT_OBJECT_0) return;
    DWORD code=1;GetExitCodeProcess(appearance_deploy_,&code);CloseHandle(appearance_deploy_);appearance_deploy_=nullptr;
    Layout();StatusText(code==0 ? L"配置已保存并应用。" : L"配置已保存，重新部署失败，请检查 Rime 部署日志。");
  }
  void ExportConfiguration() {
    if (transfer_busy_ || appearance_deploy_) return;
    try {
      const auto path=gray::SettingsFileDialog(hwnd_,true); if (path.empty()) return;
      const bool key=SendMessageW(controls_[IncludeKey],BM_GETCHECK,0,0)==BST_CHECKED;
      transfer_busy_=true; Layout(); StatusText(L"正在导出已保存的配置…");
      Submit({{"kind","settings_export"},{"include_key",key}},[this,path](gray::Json response) {
        transfer_busy_=false; Layout(); if (!Good(response)) return;
        try { gray::WriteSettingsFile(path,response.at("settings_archive")); StatusText(L"配置已导出。"); }
        catch (const std::exception& error) { StatusText(gray::Wide(error.what())); }
        SendMessageW(controls_[IncludeKey],BM_SETCHECK,BST_UNCHECKED,0);
      });
    } catch (const std::exception& error) { StatusText(gray::Wide(error.what())); }
  }
  void ImportConfiguration() {
    if (transfer_busy_ || appearance_deploy_) return;
    try {
      const auto path=gray::SettingsFileDialog(hwnd_,false); if (path.empty()) return;
      const auto document=gray::ReadSettingsFile(path);
      const auto& options=document.at("options"); const auto url=options.value("api_url","");
      std::wstring message=L"服务地址："+gray::Wide(url)+L"\n模型："+gray::Wide(options.value("model",""))+L"\n\n";
      if (document.contains("api_key") && !document["api_key"].is_null()) message+=L"文件包含密钥，将替换当前密钥。";
      else if (url==view_.at("options").value("api_url","")) message+=L"文件未包含密钥，将保留当前服务的密钥。";
      else message+=L"服务地址已改变，文件未包含密钥。将清除原密钥，请在导入后填写新服务的密钥。";
      message+=L"\n\n导入会替换当前设置和候选外观，包括尚未保存的表单内容。是否继续？";
      if (MessageBoxW(hwnd_,message.c_str(),L"导入配置",MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2)!=IDYES) return;
      transfer_busy_=true; Layout(); StatusText(L"正在导入配置…");
      Submit({{"kind","settings_import"},{"settings_archive",document}},[this](gray::Json response) {
        transfer_busy_=false; Layout(); if (!Good(response)) return;
        ApplyView(response.at("config")); ApplyAppearance(response.at("appearance")); ApplyLocalModel(response.value("local_model",gray::Json::object()));
        ++form_version_;
        if (auto server=FindWindowExW(HWND_MESSAGE,nullptr,L"GrayIMEPredictionController",nullptr)) PostMessageW(server,kSettingsChanged,0,0);
        StartDeployment();
      });
    } catch (const std::exception& error) { StatusText(L"无法导入："+gray::Wide(error.what())); }
  }
  void ScheduleWordSearch(bool changed) {
    if (changed) words_offset_=0;
    ++words_version_; words_due_=GetTickCount64()+250;
    UpdateWordControls();
  }
  void UpdateWordControls() {
    const bool selected=word_selection_>=0 && word_selection_<static_cast<int>(word_rows_.size());
    const bool ready=selected && !words_busy_ && !words_due_;
    for (int id : {WordFrequency,WordSave}) EnableWindow(controls_[id],ready);
    EnableWindow(controls_[WordReset],ready && word_rows_[word_selection_].value("adjustment",0)!=0);
    EnableWindow(controls_[WordClear],ready && (word_rows_[word_selection_].value("uses",0)>0 || word_rows_[word_selection_].value("adjustment",0)!=0));
    EnableWindow(controls_[WordRefresh],!words_busy_);
    EnableWindow(controls_[WordPrev],!words_busy_ && !words_due_ && words_offset_>0);
    EnableWindow(controls_[WordNext],!words_busy_ && !words_due_ && words_offset_+static_cast<int>(word_rows_.size())<words_total_);
    EnableWindow(controls_[WordSearch],!words_mutating_); EnableWindow(controls_[WordList],!words_mutating_);
  }
  void SelectWord() {
    if (words_loading_) return;
    word_selection_=ListView_GetNextItem(controls_[WordList],-1,LVNI_SELECTED);
    if (word_selection_>=0 && word_selection_<static_cast<int>(word_rows_.size())) {
      const auto& word=word_rows_[word_selection_];
      selected_word_=word.at("text").get<std::string>();
      Text(82,selected_word_); Text(83,"本机使用 "+std::to_string(word.at("uses").get<int>())+" 次 · "+word.at("source").get<std::string>()+(word.value("code","").empty() ? "" : " · "+word.at("code").get<std::string>()));
      Text(WordFrequency,std::to_string(word.at("frequency").get<int>()));
    } else { selected_word_.clear(); Text(82,"选择一个词，查看或修改词频。");Text(83,"");Text(WordFrequency,""); }
    UpdateWordControls();
  }
  void ApplyWords(const gray::Json& response) {
    words_loading_=true; word_rows_=response.at("rows"); words_total_=response.at("total");words_offset_=response.at("offset");
    ListView_DeleteAllItems(controls_[WordList]); int selected=-1,index=0;
    for (const auto& row : word_rows_) {
      auto value=gray::Wide(row.at("text").get<std::string>());
      LVITEMW item{}; item.mask=LVIF_TEXT;item.iItem=index;item.pszText=value.data();ListView_InsertItem(controls_[WordList],&item);
      const std::string columns[]={row.at("source").get<std::string>(),std::to_string(row.at("frequency").get<int>()),std::to_string(row.at("uses").get<int>())};
      for (int i=0;i<3;++i) { value=gray::Wide(columns[i]); ListView_SetItemText(controls_[WordList],index,i+1,value.data()); }
      if (row.at("text")==selected_word_) selected=index;
      ++index;
    }
    if (selected<0 && !word_rows_.empty()) selected=0;
    if (selected>=0) ListView_SetItemState(controls_[WordList],selected,LVIS_SELECTED,LVIS_SELECTED);
    words_loading_=false;SelectWord();
    Text(81,words_total_ ? "第 "+std::to_string(words_offset_+1)+"–"+std::to_string(words_offset_+word_rows_.size())+" 项，共 "+std::to_string(words_total_)+" 项" : "没有匹配的个人词");
    StatusText(words_notice_.empty() ? L"已读取当前输入引擎的个人词记录。" : words_notice_); words_notice_.clear();
  }
  void SubmitWords(std::wstring command,bool mutation) {
    if (words_busy_) return;
    words_busy_=true;words_mutating_=mutation;words_due_=0; const auto version=words_version_; auto dispatch=dispatch_;
    UpdateWordControls(); StatusText(mutation ? L"正在更新个人词记录…" : L"正在搜索个人词…");
    word_tasks_.push_back(std::make_unique<gray::WordTask>(directory_,std::move(command),[this,dispatch,version,mutation](gray::Json response) {
      dispatch->Post([this,response=std::move(response),version,mutation] {
        words_busy_=false;words_mutating_=false;
        if (!mutation && version!=words_version_) { UpdateWordControls(); return; }
        if (!Good(response)) { words_notice_.clear();UpdateWordControls(); return; }
        if (mutation) { QueryWords(); return; }
        ApplyWords(response);
      });
    }));
  }
  void QueryWords() {
    SubmitWords(L"query\t"+std::to_wstring(words_offset_)+L"\t"+gray::Wide(Text(WordSearch)),false);
  }
  void ChangeWord(const std::wstring& action) {
    if (words_busy_ || words_due_ || word_selection_<0 || selected_word_.empty()) return;
    int frequency=0;
    if (action==L"weight") { frequency=Number(WordFrequency); if (frequency<0 || frequency>1000000000) { Good({{"error","invalid_word_frequency"}}); return; } }
    if (action==L"clear") {
      const auto question=L"清除“"+gray::Wide(selected_word_)+L"”的本机学习记录和手动词频？\n\n导入词表中的词会保留。以后再次使用时，会重新累计。";
      if (MessageBoxW(hwnd_,question.c_str(),L"清除学习记录",MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2)!=IDYES) return;
    }
    words_notice_=action==L"clear" ? L"本机学习已清除，导入词表保留。" : action==L"reset" ? L"已恢复按本机使用次数排序。" : L"排序词频已更新，下次输入时生效。";
    SubmitWords(action+L"\t"+std::to_wstring(frequency)+L"\t"+gray::Wide(selected_word_),true);
  }
  void PollWords() {
    word_tasks_.erase(std::remove_if(word_tasks_.begin(),word_tasks_.end(),[](auto& task) { return task->Done(); }),word_tasks_.end());
    if (page_==6 && words_due_ && GetTickCount64()>=words_due_ && !words_busy_) QueryWords();
  }
  void ApplyLocalModel(const gray::Json& value) {
    local_info_ = value;
    const bool ready = value.value("installed",false);
    EnableWindow(controls_[LocalEnable],(ready || SendMessageW(controls_[LocalEnable],BM_GETCHECK,0,0)==BST_CHECKED) && !download_active_);
    EnableWindow(controls_[LocalDownload],!ready && !download_active_);
    std::wstring status = ready ? L"已下载 · 校验通过" : L"未安装 · 约 420 MB";
    if (value.value("stage","") == "downloading") {
      status = L"正在下载 "+std::to_wstring(value.value("downloaded",int64_t{0})/(1024*1024))+L" / "+std::to_wstring(value.value("size",int64_t{1})/(1024*1024))+L" MiB";
    }
    SetWindowTextW(controls_[42],status.c_str());
    SetWindowTextW(controls_[43],download_active_ ? L"关闭设置或取消下载会停止获取模型。下载完成后可勾选启用。" : ready ? L"按需勾选上方开关并保存，下次开始输入时生效。" : L"按需下载，默认不占用模型存储空间。");
    InvalidateRect(hwnd_,nullptr,FALSE);
  }
  void DownloadLocalModel() {
    if (download_active_ || local_info_.value("installed",false)) return;
    download_active_ = true; Layout(); EnableWindow(controls_[LocalDownload],FALSE);
    StatusText(L"正在获取万象语法模型…");
    Submit({{"kind","local_model_download"}},[this](gray::Json response) {
      if (response.value("status","") == "partial") { ApplyLocalModel(response.value("local_model",gray::Json::object())); return; }
      download_active_ = false; download_task_ = nullptr;
      if (Good(response)) StatusText(L"模型已下载，勾选启用并保存即可使用。");
      ApplyLocalModel(response.value("local_model",gray::Json::object())); Layout();
    });
    download_task_ = tasks_.back().get();
  }
  void DrawButton(DRAWITEMSTRUCT* item) {
    if (item->CtlType==ODT_LISTVIEW && item->CtlID==WordList) {
      if (item->itemID>=word_rows_.size()) return;
      const bool selected=!!(item->itemState & ODS_SELECTED);
      Fill(item->hDC,item->rcItem,selected ? RGB(30,49,55) : Field);
      const auto& row=word_rows_[item->itemID];
      const std::string values[]={row.at("text").get<std::string>(),row.at("source").get<std::string>(),std::to_string(row.at("frequency").get<int>()),std::to_string(row.at("uses").get<int>())};
      int left=item->rcItem.left;
      for (int i=0;i<4;++i) {
        RECT area=item->rcItem;area.left=left+S(8);left+=ListView_GetColumnWidth(controls_[WordList],i);area.right=left-S(6);
        PaintText(item->hDC,area,gray::Wide(values[i]).c_str(),selected ? Accent : Ink,font_);
      }
      return;
    }
    if (item->CtlType == ODT_COMBOBOX) {
      const bool selected = !!(item->itemState & ODS_SELECTED);
      Fill(item->hDC, item->rcItem, selected ? RGB(35,59,54) : Field);
      if (item->itemID != static_cast<UINT>(-1)) {
        auto length = SendMessageW(item->hwndItem, CB_GETLBTEXTLEN, item->itemID, 0);
        if (length >= 0 && length < 4096) {
          std::wstring label(length+1, L'\0'); SendMessageW(item->hwndItem, CB_GETLBTEXT, item->itemID, reinterpret_cast<LPARAM>(label.data()));
          RECT text = item->rcItem; text.left += S(10);
          PaintText(item->hDC, text, label.c_str(), selected ? Accent : Ink, font_);
        }
      }
      return;
    }
    const bool tab = item->CtlID >= NavConnection && item->CtlID <= NavLearning;
    const bool selected = tab && static_cast<int>(item->CtlID)-NavConnection == page_;
    const bool primary = item->CtlID == Save;
    const bool disabled = !!(item->itemState & ODS_DISABLED);
    const bool hovered = hovered_ == static_cast<int>(item->CtlID);
    auto color = primary ? (hovered ? RGB(143,225,185) : Accent) : selected ? RGB(24,38,43) : hovered ? RGB(30,42,53) : tab ? Sidebar : Canvas;
    Fill(item->hDC, item->rcItem, color);
    if (!tab && !primary) Stroke(item->hDC, item->rcItem, hovered ? Muted : Border);
    if (selected) { RECT edge = item->rcItem; edge.right = S(3); Fill(item->hDC, edge, Accent); }
    RECT text = item->rcItem;
    auto label = gray::Wide(Text(item->CtlID));
    if (tab) {
      RECT index = text; index.left += S(16); index.right = S(40);
      auto number = L"0"+std::to_wstring(item->CtlID-NavConnection+1);
      PaintText(item->hDC, index, number.c_str(), selected ? Accent : Muted, hint_);
      text.left += S(49); PaintText(item->hDC, text, label.c_str(), selected ? Ink : Muted, font_);
    } else PaintText(item->hDC, text, label.c_str(), disabled ? Muted : primary ? Sidebar : Ink, font_, DT_CENTER);
    if (item->itemState & ODS_FOCUS) { RECT focus = item->rcItem; InflateRect(&focus, -S(3), -S(3)); Stroke(item->hDC, focus, primary ? Sidebar : Accent); }
  }
  static void Fill(HDC dc, RECT rect, COLORREF color) { HBRUSH brush = CreateSolidBrush(color); FillRect(dc, &rect, brush); DeleteObject(brush); }
  static void Stroke(HDC dc, RECT rect, COLORREF color) { HBRUSH brush = CreateSolidBrush(color); FrameRect(dc, &rect, brush); DeleteObject(brush); }
  static void PaintText(HDC dc, RECT rect, const wchar_t* text, COLORREF color, HFONT font, UINT align = DT_LEFT) {
    SetBkMode(dc, TRANSPARENT); SetTextColor(dc, color); SelectObject(dc, font); DrawTextW(dc, text, -1, &rect, align | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
  }
  void PaintSurface(HDC dc) {
    RECT client{}; GetClientRect(hwnd_, &client);
    FillRect(dc, &client, background_);
    RECT rail{0,0,S(180),client.bottom}; FillRect(dc, &rail, sidebar_);
    RECT separator{S(179),0,S(180),client.bottom}; Fill(dc, separator, Border);
    RECT header{S(214),S(158),client.right-S(36),S(159)}; Fill(dc, header, Border);
    RECT footer{S(180),client.bottom-S(78),client.right,client.bottom}; Fill(dc, footer, Sidebar);
    RECT line{S(180),footer.top,client.right,footer.top+1}; Fill(dc, line, Border);
    if (page_ == 0) { RECT note{S(214),S(484),client.right-S(36),S(567)}; Fill(dc,note,Field); RECT edge{note.left,note.top,note.left+S(2),note.bottom}; Fill(dc,edge,Accent); }
    if (page_ == 3 && download_active_) {
      RECT track{S(214),S(334),client.right-S(36),S(338)}; Fill(dc,track,Border);
      auto total = local_info_.value("size",int64_t{1}), done = local_info_.value("downloaded",int64_t{0});
      track.right = track.left + static_cast<LONG>((track.right-track.left)*std::min(1.0,static_cast<double>(done)/std::max<int64_t>(total,1)));
      Fill(dc,track,Accent);
    }
    for (auto [id, rectangle] : frames_) {
      FillRect(dc, &rectangle, field_);
      auto focus = GetFocus(); bool active = focus == controls_[id] || IsChild(controls_[id], focus);
      Stroke(dc, rectangle, active ? Accent : Border);
    }
    RECT mark{S(25),S(113),S(49),S(116)}; Fill(dc,mark,Accent);
  }
  void PaintCheck(HWND control, HDC dc, int id) {
    RECT rect{}; GetClientRect(control, &rect); Fill(dc, rect, Canvas);
    bool checked = SendMessageW(control, BM_GETCHECK, 0, 0) == BST_CHECKED;
    RECT box{0,(rect.bottom-S(18))/2,S(18),(rect.bottom+S(18))/2};
    Fill(dc, box, checked ? Accent : Field); Stroke(dc,box, checked ? Accent : hovered_ == id ? Muted : Border);
    if (checked) {
      auto pen = CreatePen(PS_SOLID,S(2),Sidebar); auto previous = SelectObject(dc,pen);
      MoveToEx(dc,S(4),box.top+S(9),nullptr); LineTo(dc,S(8),box.top+S(13)); LineTo(dc,S(14),box.top+S(5));
      SelectObject(dc,previous); DeleteObject(pen);
    }
    RECT label=rect; label.left = S(30); PaintText(dc,label,gray::Wide(Text(id)).c_str(),IsWindowEnabled(control) ? Ink : Muted,font_);
    if (GetFocus() == control) { InflateRect(&rect,-1,-1); Stroke(dc,rect,Border); }
  }
  static LRESULT CALLBACK ControlProc(HWND control, UINT message, WPARAM wparam, LPARAM lparam, UINT_PTR id, DWORD_PTR reference) {
    auto self = reinterpret_cast<SettingsWindow*>(reference);
    if (message==WM_PAINT && id==WordHeader) {
      PAINTSTRUCT paint{};auto dc=BeginPaint(control,&paint);RECT area{};GetClientRect(control,&area);self->Fill(dc,area,Sidebar);
      for (int index=0;index<Header_GetItemCount(control);++index) {
        wchar_t label[64]{};HDITEMW item{};item.mask=HDI_TEXT;item.pszText=label;item.cchTextMax=64;Header_GetItem(control,index,&item);
        RECT cell{};Header_GetItemRect(control,index,&cell);cell.left+=self->S(8);cell.right-=self->S(6);self->PaintText(dc,cell,label,Muted,self->hint_);
      }
      EndPaint(control,&paint);return 0;
    }
    if (message == WM_NCDESTROY) { RemoveWindowSubclass(control, ControlProc, id); return DefSubclassProc(control,message,wparam,lparam); }
    if (message == WM_MOUSEMOVE) {
      if (self->hovered_ != static_cast<int>(id)) { self->hovered_ = static_cast<int>(id); InvalidateRect(control,nullptr,FALSE); }
      TRACKMOUSEEVENT track{sizeof(track),TME_LEAVE,control,0}; TrackMouseEvent(&track);
    }
    if (message == WM_MOUSELEAVE) { self->hovered_ = 0; InvalidateRect(control,nullptr,FALSE); }
    if (message == WM_SETFOCUS || message == WM_KILLFOCUS) {
      auto found = self->frames_.find(static_cast<int>(id));
      if (found != self->frames_.end()) InvalidateRect(self->hwnd_,&found->second,FALSE);
    }
    if (message == WM_PAINT && (id == Enable || id == DisableThinking || id == LocalEnable || id == Corrections || id == Associations || id == CloudFirst || id == IncludeKey || id == Horizontal)) {
      PAINTSTRUCT paint{}; auto dc = BeginPaint(control,&paint); self->PaintCheck(control,dc,static_cast<int>(id)); EndPaint(control,&paint); return 0;
    }
    auto result = DefSubclassProc(control,message,wparam,lparam);
    if (message == WM_PAINT && (id == Model || id == Effort || id == Theme || id == DarkTheme) && control == self->controls_[static_cast<int>(id)]) {
      COMBOBOXINFO info{sizeof(info)};
      if (GetComboBoxInfo(control,&info)) {
        auto dc = GetDC(control); RECT client{}; GetClientRect(control,&client);
        self->Stroke(dc,client,Field); InflateRect(&client,-1,-1); self->Stroke(dc,client,Field);
        self->Fill(dc,info.rcButton,Field);
        int x=(info.rcButton.left+info.rcButton.right)/2, y=(info.rcButton.top+info.rcButton.bottom)/2;
        auto pen=CreatePen(PS_SOLID,self->S(1),Muted); auto previous=SelectObject(dc,pen);
        MoveToEx(dc,x-self->S(4),y-self->S(2),nullptr); LineTo(dc,x,y+self->S(2)); LineTo(dc,x+self->S(4),y-self->S(2));
        SelectObject(dc,previous); DeleteObject(pen); ReleaseDC(control,dc);
      }
    }
    return result;
  }
  static LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    auto self = reinterpret_cast<SettingsWindow*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) { self = static_cast<SettingsWindow*>(reinterpret_cast<CREATESTRUCTW*>(lparam)->lpCreateParams); self->hwnd_ = window; SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self)); }
    if (!self) return DefWindowProcW(window, message, wparam, lparam);
    switch (message) {
      case WM_CREATE: self->CreateControls(); return 0;
      case WM_COMMAND: self->Command(LOWORD(wparam), HIWORD(wparam)); return 0;
      case WM_NOTIFY: {
        auto notification=reinterpret_cast<NMHDR*>(lparam);
        if (notification->idFrom==WordList && notification->code==LVN_ITEMCHANGED) self->SelectWord();
        break;
      }
      case kDispatch: self->dispatch_->Drain(); return 0;
      case WM_TIMER: self->tasks_.erase(std::remove_if(self->tasks_.begin(), self->tasks_.end(), [](auto& task) { return task->Done(); }), self->tasks_.end()); self->PollAppearanceDeployment(); self->PollWords(); return 0;
      case WM_SIZE: self->Layout(); return 0;
      case WM_GETMINMAXINFO: { auto limits = reinterpret_cast<MINMAXINFO*>(lparam); limits->ptMinTrackSize = {self->S(840),self->S(700)}; return 0; }
      case WM_PAINT: { PAINTSTRUCT paint{}; auto dc = BeginPaint(window,&paint); self->PaintSurface(dc); EndPaint(window,&paint); return 0; }
      case WM_MEASUREITEM: { auto item = reinterpret_cast<MEASUREITEMSTRUCT*>(lparam); item->itemHeight = self->S(item->CtlID==WordList ? 26 : 30); return TRUE; }
      case WM_DRAWITEM: self->DrawButton(reinterpret_cast<DRAWITEMSTRUCT*>(lparam)); return TRUE;
      case WM_ERASEBKGND: self->PaintSurface(reinterpret_cast<HDC>(wparam)); return 1;
      case WM_CTLCOLORSTATIC: case WM_CTLCOLOREDIT: case WM_CTLCOLORLISTBOX: case WM_CTLCOLORBTN: {
        auto dc = reinterpret_cast<HDC>(wparam); int id = GetDlgCtrlID(reinterpret_cast<HWND>(lparam));
        bool field = message == WM_CTLCOLOREDIT || message == WM_CTLCOLORLISTBOX || id == 23 || id == 24;
        bool rail = id == 1 || id == 21 || id == 22 || id == Status;
        SetTextColor(dc, self->subtle_.count(id) ? Muted : Ink); SetBkColor(dc,field ? Field : rail ? Sidebar : Canvas);
        return reinterpret_cast<LRESULT>(field ? self->field_ : rail ? self->sidebar_ : self->background_);
      }
      case WM_DESTROY: self->dispatch_->Close(); KillTimer(window, 1); PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(window, message, wparam, lparam);
  }
  HWND hwnd_ = nullptr;
  UINT dpi_ = 96;
  HFONT font_ = nullptr, heading_ = nullptr, hint_ = nullptr, mono_ = nullptr;
  HBRUSH background_ = nullptr, field_ = nullptr, sidebar_ = nullptr;
  int page_ = 0, hovered_ = 0;
  bool loading_ = false, clear_key_ = false;
  uint64_t request_ = 0, form_version_ = 0;
  std::map<int, HWND> controls_;
  std::map<int, RECT> frames_;
  std::set<int> subtle_;
  gray::Json view_;
  gray::Json local_info_ = gray::Json::object();
  gray::Json appearance_view_ = gray::Json::object();
  bool appearance_loaded_ = false;
  bool transfer_busy_ = false;
  HANDLE appearance_deploy_ = nullptr;
  bool download_active_ = false;
  gray::AssistTask* download_task_ = nullptr;
  std::filesystem::path directory_;
  std::wstring pipe_;
  std::shared_ptr<gray::DispatchQueue> dispatch_;
  std::vector<std::unique_ptr<gray::AssistTask>> tasks_;
  std::vector<std::unique_ptr<gray::WordTask>> word_tasks_;
  gray::Json word_rows_=gray::Json::array();
  std::string selected_word_;
  std::wstring words_notice_;
  int word_selection_=-1,words_offset_=0,words_total_=0;
  bool words_loading_=false,words_busy_=false,words_mutating_=false;
  uint64_t words_version_=0,words_due_=0;
};
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
  const auto arguments=gray::CommandArguments();
  DWORD desktopResult=0;
  if (std::find(arguments.begin(),arguments.end(),L"--data-dir")==arguments.end() && gray::RelaunchOnDesktop(false,desktopResult)) return desktopResult;
  SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
  CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_STANDARD_CLASSES | ICC_LISTVIEW_CLASSES}; InitCommonControlsEx(&controls);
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
