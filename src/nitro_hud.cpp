#include "nitro_hud.hpp"
#include "cruise_hud_layout.hpp"

#include <string_view>

namespace engine_control::cruise_hud {
namespace {

void replace_all(std::string& text, const char* from, const char* to) {
    const std::string_view old_value(from);
    const std::string_view new_value(to);
    for (std::size_t at = 0; (at = text.find(old_value, at)) != std::string::npos; at += new_value.size())
        text.replace(at, old_value.size(), new_value);
}

} // namespace

bool prepare_nitro_layout(HMODULE module, bool original_theme, std::string& xaml) {
    const auto resource = FindResourceW(module, L"HUDSPEEDOMETERCONTROL", MAKEINTRESOURCEW(10));
    const auto size = resource ? SizeofResource(module, resource) : 0;
    const auto loaded = resource ? LoadResource(module, resource) : nullptr;
    const auto data = loaded ? LockResource(loaded) : nullptr;
    if (!data || !size) return false;
    xaml.assign(static_cast<const char*>(data), size);
    if (original_theme) {
        replace_all(xaml, "#FF2DB2FF", "#FFF4F444");
        replace_all(xaml, "#2AEAFAFF", "#2AFFFFB0");
        replace_all(xaml, "#22EAF8FF", "#22FFFFB0");
    }
    return patch_layout(xaml);
}

} // namespace engine_control::cruise_hud
