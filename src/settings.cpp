#include "settings.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cwchar>
#include <filesystem>
#include <windows.h>

namespace engine_control::settings {
namespace {

std::filesystem::path ini;
std::atomic<float> volume{0.2f};
std::uint64_t drop_delay_ms = 3000;

float read_value(const wchar_t* section, const wchar_t* key, const wchar_t* initial,
                 float fallback, float low, float high) {
    wchar_t value[32];
    const auto length = GetPrivateProfileStringW(section, key, L"", value, ARRAYSIZE(value), ini.c_str());
    if (!length) {
        WritePrivateProfileStringW(section, key, initial, ini.c_str());
        return fallback;
    }
    if (length == ARRAYSIZE(value) - 1) return fallback;
    std::replace(value, value + length, L',', L'.');
    wchar_t* end;
    const auto number = std::wcstof(value, &end);
    if (end == value || *end != L'\0' || !std::isfinite(number)) return fallback;
    return std::clamp(number, low, high);
}

} // namespace

void load() {
    HMODULE module;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCWSTR>(&volume), &module)) return;
    wchar_t path[32768];
    const auto length = GetModuleFileNameW(module, path, ARRAYSIZE(path));
    if (length == 0 || length >= ARRAYSIZE(path)) return;
    ini = std::filesystem::path(path).parent_path() / L"FH2ANNAEngineControl.ini";
    volume.store(read_value(L"Audio", L"StarterVolume", L"0.2", 0.2f, 0.0f, 1.0f));
    const auto delay = read_value(L"DriveMode", L"AutoModeDropDelaySeconds", L"3", 3.0f, 3.0f, 10.0f);
    drop_delay_ms = static_cast<std::uint64_t>(std::lround(delay * 1000.0f));
}

float starter_volume() { return volume.load(); }

bool set_starter_volume(float value) {
    if (!std::isfinite(value)) return false;
    const auto percent = std::lround(std::clamp(value, 0.0f, 1.0f) * 100);
    volume.store(static_cast<float>(percent) / 100.0f);
    wchar_t text[8];
    std::swprintf(text, ARRAYSIZE(text), L"%ld.%02ld", percent / 100, percent % 100);
    return !ini.empty() && WritePrivateProfileStringW(L"Audio", L"StarterVolume", text, ini.c_str());
}

std::uint64_t auto_mode_drop_delay_ms() { return drop_delay_ms; }

} // namespace engine_control::settings
