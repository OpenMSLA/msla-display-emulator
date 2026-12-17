#include "serial_preference.h"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <windows.h>

namespace emulator {
namespace {

std::filesystem::path preferencePath() {
    const auto* localAppData = _wgetenv(L"LOCALAPPDATA");
    if (!localAppData || !*localAppData) {
        return {};
    }
    const std::filesystem::path root(localAppData);
    if (!root.is_absolute()) {
        return {};
    }
    return root / L"OpenMSLA Display Emulator" / L"serial-port.txt";
}

} // namespace

std::wstring loadSerialPort() {
    const auto path = preferencePath();
    if (path.empty()) {
        return {};
    }
    std::ifstream file(path, std::ios::binary);
    std::array<char, 32> bytes{};
    file.read(bytes.data(), bytes.size());
    if (!file.eof() || file.bad()) {
        return {};
    }
    std::string_view name(bytes.data(), static_cast<size_t>(file.gcount()));
    if (!name.empty() && name.back() == '\n') {
        name.remove_suffix(1);
        if (!name.empty() && name.back() == '\r') {
            name.remove_suffix(1);
        }
    }
    if (name.size() < 4 || name.substr(0, 3) != "COM" || name[3] < '1' || name[3] > '9' ||
        !std::all_of(name.begin() + 4, name.end(), [](char c) { return c >= '0' && c <= '9'; })) {
        return {};
    }
    return std::wstring(name.begin(), name.end());
}

bool saveSerialPort(std::wstring_view port) {
    const auto path = preferencePath();
    if (path.empty()) {
        return false;
    }
    std::error_code error;
    std::filesystem::create_directories(path.parent_path(), error);
    if (error) {
        return false;
    }
    auto temporary = path;
    temporary += L"." + std::to_wstring(GetCurrentProcessId()) + L".tmp";
    std::ofstream file(temporary, std::ios::binary);
    const std::string name(port.begin(), port.end());
    file << name << '\n';
    file.close();
    if (file && MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        return true;
    }
    std::filesystem::remove(temporary, error);
    return false;
}

} // namespace emulator
