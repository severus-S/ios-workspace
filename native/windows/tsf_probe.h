#pragma once
#include <windows.h>
#include <filesystem>
#include <functional>
#include <json.hpp>

namespace gray {
nlohmann::json CheckInstalledTSF(const std::filesystem::path& package, const std::filesystem::path& data,
    const std::function<void(HWND, const std::filesystem::path&)>& capture);
}
