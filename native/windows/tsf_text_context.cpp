#include "stdafx.h"
#include "WeaselTSF.h"
#include "EditSession.h"
#include "text_context.h"
#include <initguid.h>
#include <inputscope.h>
#include <iterator>
#include "json.hpp"

namespace {
enum class Scope { Unknown, Text, Protected };
Scope InputPrivacy(ITfContext* context, TfEditCookie cookie, ITfRange* anchor) {
  wchar_t desktop[64]{};
  const auto thread_desktop=GetThreadDesktop(GetCurrentThreadId());
  if (thread_desktop && GetUserObjectInformationW(thread_desktop,UOI_NAME,desktop,sizeof(desktop),nullptr)
      && (_wcsicmp(desktop,L"Winlogon")==0 || _wcsicmp(desktop,L"Disconnect")==0 || _wcsicmp(desktop,L"Screen-saver")==0)) return Scope::Protected;
  GUITHREADINFO info{sizeof(info)};
  wchar_t control[64]{};
  bool edit = false;
  if (GetGUIThreadInfo(GetCurrentThreadId(),&info) && info.hwndFocus && GetClassNameW(info.hwndFocus,control,64)) {
    edit = _wcsicmp(control,L"Edit")==0;
    if ((edit || _wcsnicmp(control,L"RichEdit",8)==0) && (GetWindowLongPtrW(info.hwndFocus,GWL_STYLE)&(ES_PASSWORD|ES_NUMBER))) return Scope::Protected;
  }
  com_ptr<ITfReadOnlyProperty> property;
  if (FAILED(context->GetAppProperty(GUID_PROP_INPUTSCOPE,&property)) || !property) return edit ? Scope::Text : Scope::Unknown;
  VARIANT value; VariantInit(&value);
  auto result = edit ? Scope::Text : Scope::Unknown;
  if (SUCCEEDED(property->GetValue(cookie,anchor,&value)) && value.vt == VT_UNKNOWN && value.punkVal) {
    com_ptr<ITfInputScope> scope;
    if (SUCCEEDED(value.punkVal->QueryInterface(&scope))) {
      InputScope* scopes = nullptr; UINT count = 0;
      if (SUCCEEDED(scope->GetInputScopes(&scopes,&count))) {
        for (UINT i=0;i<count;++i) {
          switch (scopes[i]) {
            case IS_DEFAULT: case IS_TEXT: case IS_CHAT: case IS_CHAT_WITHOUT_EMOJI:
            case IS_CHINESE_HALFWIDTH: case IS_CHINESE_FULLWIDTH:
              result = Scope::Text;
              break;
            default:
              // Credential, number, address and specialized fields all use the
              // private path. An ordinary text scope cannot override them.
              result = Scope::Protected;
              break;
          }
          if (result==Scope::Protected) break;
        }
        CoTaskMemFree(scopes);
      }
    }
  }
  VariantClear(&value);
  return result;
}
std::wstring Application() {
  wchar_t path[32768]{};
  const DWORD size=GetModuleFileNameW(nullptr,path,static_cast<DWORD>(std::size(path)));
  if (!size || size>=std::size(path)) return {};
  const auto name=wcsrchr(path,L'\\');
  return name ? name+1 : path;
}
bool ReadSide(ITfRange* anchor,TfEditCookie cookie,bool before,size_t limit,std::wstring& text) {
  com_ptr<ITfRange> range;
  if (FAILED(anchor->Clone(&range)) || FAILED(range->Collapse(cookie,before ? TF_ANCHOR_START : TF_ANCHOR_END))) return false;
  const auto maximum = static_cast<LONG>((limit+1)*2);
  LONG shifted = 0;
  const auto result = before ? range->ShiftStart(cookie,-maximum,&shifted,nullptr) : range->ShiftEnd(cookie,maximum,&shifted,nullptr);
  if (FAILED(result)) return false;
  std::vector<wchar_t> buffer(maximum+1); ULONG count = 0;
  if (FAILED(range->GetText(cookie,0,buffer.data(),maximum,&count))) return false;
  text.assign(buffer.data(),count);
  if (!text.empty() && text.front() >= 0xdc00 && text.front() <= 0xdfff) text.erase(0,1);
  if (!text.empty() && text.back() >= 0xd800 && text.back() <= 0xdbff) text.pop_back();
  return true;
}
}

class GrayTextContextSession : public CEditSession {
 public:
  GrayTextContextSession(com_ptr<WeaselTSF> service,com_ptr<ITfContext> context,DWORD request)
      : CEditSession(service,context),request_(request) {}
  STDMETHODIMP DoEditSession(TfEditCookie cookie) override {
    // 只读取当前焦点的编辑范围；排除当前组合串，待转换拼音由引擎单独提供。
    nlohmann::json output={{"status","unavailable"}};
    com_ptr<ITfDocumentMgr> document; com_ptr<ITfContext> focused;
    if (!_pTextService->_gray_active || FAILED(_pTextService->_pThreadMgr->GetFocus(&document)) || !document || FAILED(document->GetTop(&focused)) || focused != _pContext) return S_OK;
    com_ptr<ITfRange> anchor;
    if (_pTextService->_pComposition) _pTextService->_pComposition->GetRange(&anchor);
    if (!anchor) {
      TF_SELECTION selection{}; ULONG fetched=0;
      if (SUCCEEDED(_pContext->GetSelection(cookie,TF_DEFAULT_SELECTION,1,&selection,&fetched)) && fetched) {
        anchor.Attach(selection.range);
        anchor->Collapse(cookie,selection.style.ase == TF_AE_START ? TF_ANCHOR_START : TF_ANCHOR_END);
      }
    }
    const bool local = (request_&0x8000)!=0;
    const auto scope = anchor ? InputPrivacy(_pContext,cookie,anchor) : Scope::Unknown;
    if (scope==Scope::Protected) output["status"]="protected";
    else if (anchor && (!local || scope==Scope::Text)) {
      const auto limit = static_cast<size_t>((request_&0x7fff)-1);
      std::wstring before,after;
      if (ReadSide(anchor,cookie,true,limit,before) && ReadSide(anchor,cookie,false,limit,after)) {
        const auto text = gray::LimitTextContext(before,after,limit);
        output={{"status","ok"},{"before",wtou8(text.before)},{"after",wtou8(text.after)},{"truncated",text.truncated}};
        if (local) {
          output["learning_safe"] = scope==Scope::Text;
          output["app"] = wtou8(Application());
        }
      }
    }
    _pTextService->m_client.UpdateTextContext(request_>>16,u8tow(output.dump()));
    return S_OK;
  }
 private:
  DWORD request_;
};

void WeaselTSF::_RequestGrayTextContext(DWORD request) {
  com_ptr<ITfDocumentMgr> document; com_ptr<ITfContext> context;
  if (FAILED(_pThreadMgr->GetFocus(&document)) || !document || FAILED(document->GetTop(&context)) || !context) {
    m_client.UpdateTextContext(request>>16,L"{\"status\":\"unavailable\"}"); return;
  }
  com_ptr<GrayTextContextSession> session;
  session.Attach(new GrayTextContextSession(this,context,request));
  HRESULT result = E_FAIL;
  const auto requested = context->RequestEditSession(_tfClientId,session,TF_ES_ASYNCDONTCARE|TF_ES_READ,&result);
  if (FAILED(requested) || FAILED(result)) m_client.UpdateTextContext(request>>16,L"{\"status\":\"read_failed\"}");
}
