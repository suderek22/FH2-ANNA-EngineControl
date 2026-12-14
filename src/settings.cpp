#include "settings.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cwchar>
#include <filesystem>
#include <limits>
#include <windows.h>

namespace engine_control::settings {
namespace {

std::filesystem::path ini;
std::atomic<float> volume{0.2f};
std::uint64_t drop_delay_ms = 5000;
std::atomic<unsigned> step{1};
std::atomic<unsigned> shortcut{};
std::atomic<bool> show_hud{true};
std::atomic<bool> skip_downshifts{};
std::atomic<bool> skip_upshifts{};
std::atomic<unsigned> follow_distance{20};
std::atomic<bool> braking_plus{};
std::atomic<bool> headlights{true};
std::uint64_t braking_hold_ms = 2000;
Mode drive_mode = Mode::sport;
constexpr const wchar_t* drive_names[]{L"Eco", L"Normal", L"Sport", L"Auto"};

struct VehicleSetting {
    const wchar_t* section;
    const wchar_t* key;
    int initial;
    int maximum;
};

constexpr VehicleSetting vehicle_settings[]{
    {L"Braking", L"EmergencyStopSignal", 0, 1},
    {L"Braking", L"EmergencyHazards", 0, 1},
    {L"DriveMode", L"NeutralGear", 0, 1},
    {L"DriveMode", L"ManualReverseInAutomatic", 0, 1},
    {L"ParkingSensors", L"Mode", 0, 2},
    {L"Ignition", L"RadioFollowsIgnition", 0, 1},
    {L"LaunchControl", L"Enabled", 0, 1},
    {L"LaunchControl", L"Notification", 1, 1},
    {L"Ignition", L"SteeringMemory", 0, 1},
};
std::array<std::atomic<int>, static_cast<unsigned>(VehicleOption::count)> vehicle_values;
static_assert(ARRAYSIZE(vehicle_settings) == vehicle_values.size());
unsigned cutoff_year = 2005;

bool write_switch(const wchar_t* section, const wchar_t* key, bool value) {
    return !ini.empty() && WritePrivateProfileStringW(section, key, value ? L"1" : L"0", ini.c_str());
}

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
    for (unsigned index = 0; index < vehicle_values.size(); ++index) {
        const auto& row = vehicle_settings[index];
        vehicle_values[index].store(static_cast<int>(read_value(row.section, row.key,
            row.initial ? L"1" : L"0", static_cast<float>(row.initial), 0.0f, static_cast<float>(row.maximum))));
    }
    cutoff_year = static_cast<unsigned>(read_value(L"Braking", L"EmergencyAfterModelYear", L"2005", 2005, 0, 2099));
    volume.store(read_value(L"Audio", L"StarterVolume", L"0.2", 0.2f, 0.0f, 1.0f));
    const auto delay = read_value(L"DriveMode", L"AutoModeDropDelaySeconds", L"5", 5.0f, 3.0f, 10.0f);
    drop_delay_ms = static_cast<std::uint64_t>(std::lround(delay * 1000.0f));
    wchar_t saved[16]{};
    if (!GetPrivateProfileStringW(L"DriveMode", L"LastMode", L"", saved, ARRAYSIZE(saved), ini.c_str())) {
        WritePrivateProfileStringW(L"DriveMode", L"LastMode", L"Sport", ini.c_str());
    }
    for (unsigned index = 0; index < ARRAYSIZE(drive_names); ++index) {
        if (_wcsicmp(saved, drive_names[index]) == 0) drive_mode = static_cast<Mode>(index);
    }
    headlights.store(read_value(L"Ignition", L"SyncHeadlights", L"1", 1, 0, 1) != 0.0f);
    braking_plus.store(read_value(L"DriveMode", L"EngineBrakingPlus", L"0", 0, 0, 1) != 0.0f);
    const auto braking_hold = read_value(L"DriveMode", L"EngineBrakingHoldSeconds", L"2", 2, 0,
                                         static_cast<float>(std::numeric_limits<std::uint32_t>::max() / 1000));
    braking_hold_ms = static_cast<std::uint64_t>(std::llround(braking_hold * 1000.0));
    skip_downshifts.store(read_value(L"DriveMode", L"SkipDownshifts", L"0", 0, 0, 1) != 0.0f);
    skip_upshifts.store(read_value(L"DriveMode", L"SkipUpshifts", L"0", 0, 0, 1) != 0.0f);
    const auto distance = read_value(L"CruiseControl", L"FollowingDistanceMeters", L"20", 20, 0, 1000);
    if (distance == 10 || distance == 20 || distance == 30) {
        follow_distance.store(static_cast<unsigned>(distance));
    } else {
        set_following_distance(20);
    }
    step.store(static_cast<unsigned>(read_value(L"CruiseControl", L"SpeedStep", L"1", 1, 0, 2)));
    shortcut.store(static_cast<unsigned>(read_value(L"CruiseControl", L"Shortcut", L"0", 0, 0, 4)));
    show_hud.store(read_value(L"CruiseControl", L"ShowHud", L"1", 1, 0, 1) != 0.0f);
}

int vehicle_option(VehicleOption id) { return vehicle_values[static_cast<unsigned>(id)].load(); }

bool set_vehicle_option(VehicleOption id, int value) {
    const auto index = static_cast<unsigned>(id);
    const auto& row = vehicle_settings[index];
    if (value < 0 || value > row.maximum) return false;
    vehicle_values[index].store(value);
    return !ini.empty() && WritePrivateProfileStringW(row.section, row.key,
        std::to_wstring(value).c_str(), ini.c_str());
}

unsigned emergency_cutoff_year() { return cutoff_year; }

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

unsigned following_distance() { return follow_distance.load(); }

bool set_following_distance(unsigned meters) {
    if (meters != 10 && meters != 20 && meters != 30) return false;
    follow_distance.store(meters);
    return !ini.empty() && WritePrivateProfileStringW(L"CruiseControl", L"FollowingDistanceMeters",
        std::to_wstring(meters).c_str(), ini.c_str());
}

bool allow_skip_upshifts() { return skip_upshifts.load(); }

bool set_allow_skip_upshifts(bool value) {
    skip_upshifts.store(value);
    return write_switch(L"DriveMode", L"SkipUpshifts", value);
}

unsigned cruise_step() { return step.load(); }
unsigned cruise_shortcut() { return shortcut.load(); }

bool set_cruise_step(unsigned value) {
    if (value > 2) return false;
    step.store(value);
    const wchar_t text[]{static_cast<wchar_t>(L'0' + value), L'\0'};
    return !ini.empty() && WritePrivateProfileStringW(L"CruiseControl", L"SpeedStep", text, ini.c_str());
}

bool set_cruise_shortcut(unsigned value) {
    if (value > 4) return false;
    shortcut.store(value);
    const wchar_t text[]{static_cast<wchar_t>(L'0' + value), L'\0'};
    return !ini.empty() && WritePrivateProfileStringW(L"CruiseControl", L"Shortcut", text, ini.c_str());
}

Mode saved_drive_mode() { return drive_mode; }

bool set_drive_mode(Mode mode) {
    const auto index = static_cast<unsigned>(mode);
    return index < ARRAYSIZE(drive_names) && !ini.empty() &&
           WritePrivateProfileStringW(L"DriveMode", L"LastMode", drive_names[index], ini.c_str());
}

bool engine_braking_plus() { return braking_plus.load(); }
bool set_engine_braking_plus(bool value) {
    braking_plus.store(value);
    return write_switch(L"DriveMode", L"EngineBrakingPlus", value);
}

std::uint64_t engine_braking_hold_ms() { return braking_hold_ms; }
bool sync_headlights() { return headlights.load(); }
bool set_sync_headlights(bool value) {
    headlights.store(value);
    return write_switch(L"Ignition", L"SyncHeadlights", value);
}

bool allow_skip_downshifts() { return skip_downshifts.load(); }

bool set_allow_skip_downshifts(bool value) {
    skip_downshifts.store(value);
    return write_switch(L"DriveMode", L"SkipDownshifts", value);
}

bool show_cruise_hud() { return show_hud.load(); }

bool set_show_cruise_hud(bool value) {
    show_hud.store(value);
    return !ini.empty() && WritePrivateProfileStringW(L"CruiseControl", L"ShowHud", value ? L"1" : L"0", ini.c_str());
}

} // namespace engine_control::settings
