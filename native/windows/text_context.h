#pragma once
#include <algorithm>
#include <string>
#include <vector>

namespace gray {
struct TextContext {
  std::wstring before, after;
  bool truncated = false;
};

// Windows 文本使用 UTF-16；按完整 Unicode 字符截取，不截断代理对。
inline std::vector<size_t> CharacterOffsets(const std::wstring& text) {
  std::vector<size_t> offsets{0};
  for (size_t i = 0; i < text.size();) {
    const auto first = text[i++];
    if (first >= 0xd800 && first <= 0xdbff && i < text.size() && text[i] >= 0xdc00 && text[i] <= 0xdfff) ++i;
    offsets.push_back(i);
  }
  return offsets;
}

inline TextContext LimitTextContext(const std::wstring& before, const std::wstring& after, size_t limit) {
  const auto left = CharacterOffsets(before), right = CharacterOffsets(after);
  const auto left_count = left.size()-1, right_count = right.size()-1;
  auto left_keep = (std::min)(left_count, (limit*3+3)/4);
  auto right_keep = (std::min)(right_count, limit-left_keep);
  left_keep = (std::min)(left_count, limit-right_keep);
  return {before.substr(left[left_count-left_keep]), after.substr(0,right[right_keep]), left_keep<left_count || right_keep<right_count};
}
}
