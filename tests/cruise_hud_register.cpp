#include "cruise_hud.hpp"
#include "fh2mod.h"

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <windows.h>

namespace {
std::string registered;
std::string last_log;
bool failed{};
bool reject_set_file{};

int set_file(FH2Mod*, const char* path, const void* data, std::size_t size) {
    if (std::strcmp(path, "UI/Controls/HUDSpeedometerControl.xaml") != 0) return 0;
    if (reject_set_file) return 0;
    registered.assign(static_cast<const char*>(data), size);
    return 1;
}
void log(FH2Mod*, const char* message) {
    last_log = message;
    if (std::strstr(message, "could not")) failed = true;
}
} // namespace

namespace engine_control::native_cruise {
bool available() { return false; }
int target_speed() { return 0; }
const char* speed_units() { return "km/h"; }
}
namespace engine_control::settings {
bool show_cruise_hud() { return true; }
}

int main() {
    wchar_t nitro_path[32768]{};
    if (!GetEnvironmentVariableW(L"FH2_NITRO_DLL", nitro_path, ARRAYSIZE(nitro_path))) return 0;
    const auto nitro = LoadLibraryW(nitro_path);
    if (!nitro) return 1;

    FH2ModApi api{};
    api.azimuth_dir = L"Z:\\engine-control-test-no-such-directory";
    api.set_file = set_file;
    api.log = log;
    engine_control::cruise_hud::register_layout(&api, nullptr);
    const bool registered_ok = !failed &&
                               registered.find("EngineControlCruiseBadge") != std::string::npos &&
                               registered.find("HUD_Nos_Outline_Digital_Bar") != std::string::npos;
    if (!registered_ok) {
        std::fprintf(stderr, "NitroSystem set_file registration failed: %s\n", last_log.c_str());
        FreeLibrary(nitro);
        return 2;
    }

    const auto root = std::filesystem::temp_directory_path() /
                      ("FH2ANNAEngineControl-HudTest-" + std::to_string(GetCurrentProcessId()) + "-" +
                       std::to_string(GetTickCount64()));
    const auto target = root / L"mediaoverride" / L"UI" / L"Controls" / L"HUDSpeedometerControl.xaml";
    std::filesystem::create_directories(target.parent_path());
    const auto resource = FindResourceW(nitro, L"HUDSPEEDOMETERCONTROL", MAKEINTRESOURCEW(10));
    const auto resource_size = resource ? SizeofResource(nitro, resource) : 0;
    const auto loaded = resource ? LoadResource(nitro, resource) : nullptr;
    const auto data = loaded ? LockResource(loaded) : nullptr;
    bool fallback_ok = data && resource_size;
    if (fallback_ok) {
        std::ofstream original(target, std::ios::binary);
        original.write(static_cast<const char*>(data), resource_size);
        fallback_ok = static_cast<bool>(original);
    }

    api.game_dir = root.c_str();
    reject_set_file = true;
    registered.clear();
    engine_control::cruise_hud::register_layout(&api, nullptr);
    std::ifstream merged_file(target, std::ios::binary);
    const std::string merged{std::istreambuf_iterator<char>(merged_file), {}};
    fallback_ok = registered_ok && fallback_ok && !failed && registered.empty() && !merged_file.bad() &&
                  merged.find("EngineControlCruiseBadge") != std::string::npos &&
                  merged.find("HUD_Nos_Outline_Digital_Bar") != std::string::npos;
    merged_file.close();
    std::filesystem::remove(target);
    std::filesystem::remove(target.parent_path());
    std::filesystem::remove(target.parent_path().parent_path());
    std::filesystem::remove(target.parent_path().parent_path().parent_path());
    std::filesystem::remove(root);
    FreeLibrary(nitro);
    if (!fallback_ok) std::fprintf(stderr, "NitroSystem mediaoverride fallback failed: %s\n", last_log.c_str());
    return fallback_ok ? 0 : 2;
}
