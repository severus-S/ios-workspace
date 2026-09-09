#include "platform.h"
#include "instance.h"
#include <sddl.h>
#include <shlobj.h>
#include <stdexcept>
#include <vector>

namespace gray {
std::wstring Wide(const std::string& value) {
  int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()), nullptr, 0);
  std::wstring result(length, L'\0');
  if (length) MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()), result.data(), length);
  return result;
}
std::string UTF8(const std::wstring& value) {
  int length = WideCharToMultiByte(CP_UTF8, 0, value.data(), static_cast<int>(value.size()), nullptr, 0, nullptr, nullptr);
  std::string result(length, '\0');
  if (length) WideCharToMultiByte(CP_UTF8, 0, value.data(), static_cast<int>(value.size()), result.data(), length, nullptr, nullptr);
  return result;
}
std::filesystem::path ProgramDirectory() {
  std::wstring buffer(32768, L'\0');
  auto length = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
  if (!length || length == buffer.size()) throw std::runtime_error("program_path_unavailable");
  buffer.resize(length);
  return std::filesystem::path(buffer).parent_path();
}
std::filesystem::path UserDirectory() {
  wchar_t override_path[32768]{};
  auto override_length = GetEnvironmentVariableW(L"GRAY_IME_DATA_DIR", override_path, 32768);
  if (override_length && override_length < 32768) return std::filesystem::path(override_path);
  PWSTR value = nullptr;
  if (FAILED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &value))) throw std::runtime_error("user_directory_unavailable");
  auto result = std::filesystem::path(value) / "Gray-IME";
  CoTaskMemFree(value);
  return result;
}
std::wstring AssistPipeName() {
  HANDLE token = nullptr;
  if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) throw std::runtime_error("user_token_unavailable");
  DWORD size = 0;
  GetTokenInformation(token, TokenUser, nullptr, 0, &size);
  std::vector<BYTE> buffer(size);
  if (!GetTokenInformation(token, TokenUser, buffer.data(), size, &size)) { CloseHandle(token); throw std::runtime_error("user_identity_unavailable"); }
  CloseHandle(token);
  LPWSTR sid = nullptr;
  if (!ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER*>(buffer.data())->User.Sid, &sid)) throw std::runtime_error("user_sid_unavailable");
  std::wstring result = L"gray-ime-assist-" + std::wstring(sid);
  LocalFree(sid);
  return result + InstanceSuffix();
}
std::wstring QuoteArgument(const std::wstring& value) {
  std::wstring result = L"\"";
  size_t slashes = 0;
  for (auto character : value) {
    if (character == L'\\') { ++slashes; continue; }
    result.append(slashes * (character == L'"' ? 2 : 1), L'\\');
    slashes = 0;
    if (character == L'"') result += L'\\';
    result += character;
  }
  result.append(slashes * 2, L'\\');
  return result + L'"';
}
void EnsureHelper(const std::filesystem::path& directory, const std::wstring& pipe) {
  const auto name = L"\\\\.\\pipe\\" + pipe;
  if (WaitNamedPipeW(name.c_str(), 1)) return;
  const auto binary = ProgramDirectory() / "gray-assist.exe";
  auto command = QuoteArgument(binary.wstring()) + L" --data-dir " + QuoteArgument(directory.wstring()) + L" --pipe " + QuoteArgument(pipe);
  STARTUPINFOW start{sizeof(start)};
  start.dwFlags = STARTF_USESHOWWINDOW;
  start.wShowWindow = SW_HIDE;
  PROCESS_INFORMATION process{};
  if (CreateProcessW(binary.c_str(), command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, ProgramDirectory().c_str(), &start, &process)) {
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
  }
}
}
