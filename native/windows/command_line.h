#pragma once
#include <windows.h>
#include <shellapi.h>
#include <string>
#include <vector>
#pragma comment(lib, "shell32.lib")

namespace gray {
inline std::vector<std::wstring> CommandArguments() {
  int count=0; auto values=CommandLineToArgvW(GetCommandLineW(),&count);
  std::vector<std::wstring> result;
  if (values) { for (int i=1;i<count;++i) result.emplace_back(values[i]); LocalFree(values); }
  return result;
}
inline std::wstring QuoteArgument(const std::wstring& value) {
  std::wstring result=L"\""; size_t slashes=0;
  for (auto character:value) {
    if (character==L'\\') { ++slashes; continue; }
    result.append(slashes*(character==L'"'?2:1),L'\\'); slashes=0;
    if (character==L'"') result+=L'\\';
    result+=character;
  }
  result.append(slashes*2,L'\\'); return result+L'"';
}
inline std::wstring JoinArguments(const std::vector<std::wstring>& values,size_t begin=0) {
  std::wstring result;
  for (size_t i=begin;i<values.size();++i) { if (i>begin) result+=L' '; result+=QuoteArgument(values[i]); }
  return result;
}
}
