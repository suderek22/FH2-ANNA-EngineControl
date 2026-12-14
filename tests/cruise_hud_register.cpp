#include "cruise_hud.hpp"
#include "fh2mod.h"

#include <cstring>
#include <string>
#include <windows.h>

namespace {
std::string registered;
bool failed{};

int set_file(FH2Mod*, const char* path, const void* data, std::size_t size) {
    if (std::strcmp(path, "UI/Controls/HUDSpeedometerControl.xaml") != 0) return 0;
    registered.assign(static_cast<const char*>(data), size);
    return 1;
}
void log(FH2Mod*, const char* message) {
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
    if (failed || registered.find("EngineControlCruiseBadge") == std::string::npos ||
        registered.find("HUD_Nos_Outline_Digital_Bar") == std::string::npos) return 2;
    FreeLibrary(nitro);
    return 0;
}
