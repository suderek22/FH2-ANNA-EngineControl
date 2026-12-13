#include "cruise_hud_layout.hpp"

#ifdef FH2_HUD_ZIP_TEST
#include "strings.hpp"
#include <cstdlib>
#include <filesystem>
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
    return 0;
}
