#pragma once
#include <windows.h>
#include <filesystem>
#include <string>

namespace gray {
std::wstring Wide(const std::string& value);
std::string UTF8(const std::wstring& value);
std::filesystem::path ProgramDirectory();
std::filesystem::path UserDirectory();
std::wstring AssistPipeName();
std::wstring QuoteArgument(const std::wstring& value);
void EnsureHelper(const std::filesystem::path& directory, const std::wstring& pipe);
}
