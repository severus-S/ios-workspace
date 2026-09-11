#pragma once
#include <windows.h>
#include <msctf.h>
#include <wrl/client.h>
#include <algorithm>
#include <functional>
#include <string>
#include <vector>

namespace gray {
class LearningTracker {
 public:
  using Send = std::function<bool(const std::wstring&)>;
  void Key(ITfContext* context, WPARAM key) {
    const bool control=(GetKeyState(VK_CONTROL)&0x8000)!=0;
    const bool alt=(GetKeyState(VK_MENU)&0x8000)!=0;
    const bool modifies=key==VK_BACK || key==VK_DELETE || key==VK_INSERT ||
        (control && (key=='X' || key=='V' || key=='Z' || key=='Y')) ||
        (!control && !alt && ((key>='0' && key<='Z') || key==VK_SPACE || key==VK_PACKET || (key>=VK_OEM_1 && key<=VK_OEM_8)));
    pending_context_=context; pending_edit_=modifies && !alt; key_time_=GetTickCount64();
  }
  bool Track(ITfContext* context, ITfRange* range, TfEditCookie cookie,
             const std::wstring& text, const std::wstring& token, const Send& send) {
    if (!context || !range || token.empty() || text.empty() || text.size()>256 || text.find_first_of(L"\r\n\t")!=std::wstring::npos) return false;
    Record record; record.context=context; record.text=text; record.token=token;
    if (FAILED(range->Clone(&record.range)) ||
        FAILED(record.range->SetGravity(cookie,TF_GRAVITY_FORWARD,TF_GRAVITY_BACKWARD))) return false;
    if (!send(L"commit\t"+token+L"\t"+text)) return false;
    records_.push_back(std::move(record)); return true;
  }
  void Observe(ITfContext* context, TfEditCookie cookie, const Send& send,
               const std::vector<Microsoft::WRL::ComPtr<ITfRange>>& changes = {}) {
    const bool user_edit=pending_context_.Get()==context && pending_edit_ && GetTickCount64()-key_time_<=1000;
    pending_edit_=false;
    std::vector<bool> remove(records_.size(),false);
    for (size_t index=0;index<records_.size();++index) {
      auto& item=records_[index];
      if (item.context.Get()!=context || item.undo_pending) continue;
      // 范围比较由 TSF 本地维护，只读取本次编辑涉及的词，避免长文逐词取正文。
      bool overlaps=changes.empty();
      for (const auto& change:changes) {
        LONG before=0,after=0;
        if (SUCCEEDED(change->CompareEnd(cookie,item.range.Get(),TF_ANCHOR_START,&before)) &&
            SUCCEEDED(change->CompareStart(cookie,item.range.Get(),TF_ANCHOR_END,&after)) && before>=0 && after<=0) { overlaps=true;break; }
      }
      if (!overlaps) continue;
      wchar_t text[258]{}; ULONG length=0;
      if (FAILED(item.range->GetText(cookie,0,text,257,&length))) continue;
      if (std::wstring(text,length)==item.text) continue;
      // 应用提交后自动清空属于非键盘编辑，不撤销已经使用过的词。
      if (user_edit) item.undo_pending=true; else remove[index]=true;
    }
    std::wstring tokens;std::vector<size_t> batch;
    const auto flush=[&] {
      if (batch.empty()) return;
      const auto action=batch.size()==1 ? L"undo\t" : L"undo_many\t";
      if (send(action+tokens+L"\t")) for (auto index:batch) remove[index]=true;
      tokens.clear();batch.clear();
    };
    for (size_t index=0;index<records_.size();++index) if (records_[index].undo_pending) {
      if (tokens.size()+records_[index].token.size()>900) flush();
      if (!tokens.empty()) tokens+=L",";tokens+=records_[index].token;batch.push_back(index);
    }
    flush();size_t index=0;
    records_.erase(std::remove_if(records_.begin(),records_.end(),[&](const Record&) { return remove[index++]; }),records_.end());
  }
  void Clear() { records_.clear(); pending_context_.Reset(); pending_edit_=false; }
  void ForgetDocument(ITfDocumentMgr* document) {
    records_.erase(std::remove_if(records_.begin(),records_.end(),[document](const Record& record) {
      Microsoft::WRL::ComPtr<ITfDocumentMgr> owner;
      return SUCCEEDED(record.context->GetDocumentMgr(&owner)) && owner.Get()==document;
    }),records_.end());
  }
 private:
  struct Record {
    Microsoft::WRL::ComPtr<ITfContext> context;
    Microsoft::WRL::ComPtr<ITfRange> range;
    std::wstring text,token;
    bool undo_pending=false;
  };
  std::vector<Record> records_;
  Microsoft::WRL::ComPtr<ITfContext> pending_context_;
  ULONGLONG key_time_=0;
  bool pending_edit_=false;
};
}
