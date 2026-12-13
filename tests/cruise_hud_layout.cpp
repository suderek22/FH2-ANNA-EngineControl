#include "cruise_hud_layout.hpp"

#ifdef FH2_HUD_ZIP_TEST
#include "strings.hpp"
#include <cstdlib>
#include <filesystem>
#endif

#ifdef FH2_NITRO_HUD_TEST
#include "nitro_hud.hpp"
#endif

#include <string>

using engine_control::cruise_hud::patch_layout;

int main() {
    const std::string anchor =
        R"(<ContentControl HorizontalAlignment="Center" VerticalAlignment="Center" Style="{StaticResource A_Style_ContentControl_Speedometer}"/>)";
    std::string source = "<Grid>" + anchor + "</Grid>";
    if (!patch_layout(source) || source.find("EngineControlCruiseLit") == std::string::npos ||
        source.find("EngineControlCruiseSpeed") == std::string::npos) return 1;
    const auto patched = source;
    if (patch_layout(source) || source != patched) return 2;
    source = "<Grid/>";
    if (patch_layout(source) || source != "<Grid/>") return 3;
    source = anchor + anchor;
    if (patch_layout(source) || source != anchor + anchor) return 4;

#ifdef FH2_HUD_ZIP_TEST
    if (const char* path = std::getenv("FH2_UI_ZIP"); path && *path) {
        const auto bytes = fh2platform::unzip_file(std::filesystem::path(path), "Controls/HUDSpeedometerControl.xaml");
        source.assign(bytes.begin(), bytes.end());
        if (!patch_layout(source)) return 5;
    }
#endif
#ifdef FH2_NITRO_HUD_TEST
    wchar_t nitro_path[32768]{};
    if (GetEnvironmentVariableW(L"FH2_NITRO_DLL", nitro_path, ARRAYSIZE(nitro_path))) {
        const auto module = LoadLibraryExW(nitro_path, nullptr, LOAD_LIBRARY_AS_DATAFILE);
        if (!module) return 6;
        std::string original, ff;
        const bool ok = engine_control::cruise_hud::prepare_nitro_layout(module, true, original) &&
                        engine_control::cruise_hud::prepare_nitro_layout(module, false, ff);
        FreeLibrary(module);
        if (!ok || original.find("HUD_Nos_Outline_Digital_Bar") == std::string::npos ||
            original.find("EngineControlCruiseBadge") == std::string::npos ||
            original.find("#FFF4F444") == std::string::npos ||
            ff.find("#FF2DB2FF") == std::string::npos) return 7;
    }
#endif
    return 0;
}
