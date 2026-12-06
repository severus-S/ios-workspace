#include "stdafx.h"
#include "WeaselTSF.h"
#include "CandidateList.h"
#include "ResponseParser.h"

void WeaselTSF::_InitGrayUpdates() {
  WNDCLASSW cls{};
  cls.hInstance = g_hInst; cls.lpfnWndProc = _GrayWindowProc; cls.lpszClassName = L"GrayIMETSFUpdates";
  RegisterClassW(&cls);
  _gray_window = CreateWindowExW(0, cls.lpszClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, g_hInst, this);
  if (_gray_window) SetTimer(_gray_window, 1, 10, nullptr);
}
void WeaselTSF::_UninitGrayUpdates() {
  if (_gray_window) { KillTimer(_gray_window, 1); DestroyWindow(_gray_window); _gray_window = nullptr; }
}
void WeaselTSF::_PollGrayUpdates() {
  if (!_gray_active || _gray_polling || !_IsComposing() || !_status.composing || _fTestKeyDownPending || _fTestKeyUpPending || _async_edit || _IsKeyboardDisabled()) return;
  _gray_polling = true;
  if (const auto request = m_client.ContextRequest()) _RequestGrayTextContext(request);
  if (m_client.RefreshCandidates()) {
    weasel::Context context;
    weasel::Status status = _status;
    weasel::ResponseParser parser(nullptr, &context, &status, nullptr, &_cand->style());
    if (m_client.GetResponseData(std::ref(parser)) && status.composing) _UpdateUI(context, status);
  }
  _gray_polling = false;
}
LRESULT CALLBACK WeaselTSF::_GrayWindowProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
  auto self = reinterpret_cast<WeaselTSF*>(GetWindowLongPtrW(window, GWLP_USERDATA));
  if (message == WM_NCCREATE) {
    self = static_cast<WeaselTSF*>(reinterpret_cast<CREATESTRUCTW*>(lparam)->lpCreateParams);
    SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
  }
  if (self && (message == WM_TIMER || message == WM_APP+46)) { self->_PollGrayUpdates(); return 0; }
  return DefWindowProcW(window, message, wparam, lparam);
}
