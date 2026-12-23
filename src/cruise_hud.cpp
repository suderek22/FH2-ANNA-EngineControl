#include "cruise_hud.hpp"
#include "cruise_hud_layout.hpp"
#include "fh2mod.h"
#include "native_cruise.hpp"
#include "nitro_hud.hpp"
#include "settings.hpp"
#include "strings.hpp"

#include <cstdint>
#include <cstring>
#include <cwchar>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <string>
#include <windows.h>

namespace engine_control::cruise_hud {
namespace {

using Address = std::uintptr_t;
constexpr Address hud_hidden = 0xD4156B;
constexpr Address hud_destroy = 0xD244E4;
constexpr Address speedometer_update = 0x783E67;
constexpr Address hud_shown_slot = 0x2DEFE50;
constexpr Address speedometer_vtable = 0x2D97E98;
constexpr Address text_block_vtable = 0x2F2A190;
constexpr Address string_type = 0x16A4B30;
constexpr Address ui_alloc = 0x14424E0;
constexpr Address string_constructor = 0x1663340;
constexpr Address release_object = 0x257730;
constexpr Address find_name = 0xC63120;
constexpr Address box_float = 0x3F5990;
constexpr Address opacity_property = 0x36A5A08;
constexpr Address text_property = 0x36D7940;
constexpr Address set_property = 0x15F8A70;

bool layout_registered;
const FH2ModApi* platform;
FH2Mod* owner;
Address base;
using HudShown = std::uint64_t (*)(void*, void*, void*, void*);
HudShown original_shown;
void* page;
void* badge;
void* lit_icon;
void* readout;
std::uint64_t retry_lookup_at;
bool logged_found;
bool logged_missing;
bool logged_page;
bool faulted;
int last_speed = -1;
bool last_imperial{};
bool last_shown{};

void reset_elements() {
    badge = nullptr;
    lit_icon = nullptr;
    readout = nullptr;
    retry_lookup_at = 0;
    last_speed = -1;
    last_shown = false;
}

std::uint64_t on_shown(void* hud, void* b, void* c, void* d) {
    const auto result = original_shown(hud, b, c, d);
    page = hud;
    reset_elements();
    if (!logged_page) platform->log(owner, "Cruise HUD observed the free-roam HUD page.");
    logged_page = true;
    return result;
}

void on_hidden(FH2Context* context, void*) {
    if (page != reinterpret_cast<void*>(context->rdi)) return;
    page = nullptr;
    reset_elements();
}

void on_destroy(FH2Context* context, void*) {
    if (page != reinterpret_cast<void*>(context->rcx)) return;
    page = nullptr;
    reset_elements();
}

void* make_string(const wchar_t* text) {
    auto* type = reinterpret_cast<void* (*)(int)>(base + string_type)(0);
    auto* object = reinterpret_cast<void* (*)(std::size_t, void*)>(base + ui_alloc)(0x40, type);
    if (!object) return nullptr;
    return reinterpret_cast<void* (*)(void*, const wchar_t*, int)>(base + string_constructor)(
        object, text, static_cast<int>(std::wcslen(text)));
}

void release(void* object) {
    if (InterlockedDecrement(reinterpret_cast<volatile LONG*>(static_cast<char*>(object) + 0x10)) == 0) {
        reinterpret_cast<void (*)(void*)>(base + release_object)(object);
    }
}

void* lookup(void* scope, const wchar_t* name) {
    auto* string = make_string(name);
    if (!string) return nullptr;
    // The game's typed FindName consumes the supplied string reference.
    return reinterpret_cast<void* (*)(void**, void*)>(base + find_name)(&string, scope);
}

bool resolve() {
    auto* speedometer = lookup(page, L"HUDStatusSpeedometer");
    if (!speedometer || *static_cast<Address*>(speedometer) != base + speedometer_vtable) {
        if (!logged_missing) platform->log(owner, "Cruise HUD could not resolve the page's speedometer.");
        return false;
    }
    badge = lookup(speedometer, L"EngineControlCruiseBadge");
    lit_icon = lookup(speedometer, L"EngineControlCruiseLit");
    readout = lookup(speedometer, L"EngineControlCruiseSpeed");
    return badge && lit_icon && readout && *static_cast<Address*>(readout) == base + text_block_vtable;
}

bool opacity(void* element, float alpha) {
    void* boxed{};
    reinterpret_cast<void* (*)(void**, const float*)>(base + box_float)(&boxed, &alpha);
    const auto property = *reinterpret_cast<void**>(base + opacity_property);
    if (!boxed || !property) {
        if (boxed) release(boxed);
        return false;
    }
    reinterpret_cast<void (*)(void*, void*, void*)>(base + set_property)(element, property, boxed);
    release(boxed);
    return true;
}

bool update_elements(bool shown, int speed, bool imperial) {
    if (shown != last_shown && !opacity(badge, shown ? 1.0f : 0.0f)) return false;
    if (shown && (speed != last_speed || imperial != last_imperial || !last_shown)) {
        wchar_t text[24]{};
        if (speed > 0) std::swprintf(text, ARRAYSIZE(text), L"%d %ls", speed, imperial ? L"mph" : L"km/h");
        auto* value = make_string(text);
        if (!value) return false;
        const auto property = *reinterpret_cast<void**>(base + text_property);
        reinterpret_cast<void (*)(void*, void*, void*)>(base + set_property)(readout, property, value);
        release(value);
        if (!opacity(lit_icon, speed > 0 ? 1.0f : 0.0f)) return false;
    }
    last_shown = shown;
    last_speed = speed;
    last_imperial = imperial;
    return true;
}

void tick(FH2Context*, void*) {
    if (!page || faulted) return;
    __try {
        if (!badge) {
            const auto now = GetTickCount64();
            if (now < retry_lookup_at) return;
            if (resolve()) {
                if (!logged_found) platform->log(owner, "Cruise HUD attached to the native speedometer.");
                logged_found = true;
            } else {
                reset_elements();
                retry_lookup_at = now + 250;
                if (!logged_missing) platform->log(owner, "Cruise HUD could not find its speedometer controls.");
                logged_missing = true;
                return;
            }
        }
        const bool shown = settings::show_cruise_hud() && native_cruise::available();
        const int speed = shown ? native_cruise::target_speed() : 0;
        const bool imperial = std::strcmp(native_cruise::speed_units(), "mph") == 0;
        update_elements(shown, speed, imperial);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        faulted = true;
        platform->log(owner, "Cruise HUD disabled after a native UI error.");
    }
}

bool matches(Address site, std::initializer_list<std::uint8_t> bytes) {
    return std::memcmp(reinterpret_cast<const void*>(base + site), bytes.begin(), bytes.size()) == 0;
}

} // namespace

void register_layout(const FH2ModApi* api, FH2Mod* mod) {
    if (const auto nitro = GetModuleHandleW(L"FnFNitro.dll")) {
        std::string xaml;
        const auto ini = std::filesystem::path(api->azimuth_dir) / L"fh2-mods" / L"FnFNitro.ini";
        wchar_t theme[32]{};
        GetPrivateProfileStringW(L"Settings", L"HudTheme", L"FF", theme, ARRAYSIZE(theme), ini.c_str());
        if (!prepare_nitro_layout(nitro, _wcsicmp(theme, L"Original") == 0, xaml)) {
            api->log(mod, "Cruise HUD could not combine the installed NitroSystem speedometer; leaving it to NitroSystem.");
            return;
        }
        layout_registered = api->set_file(mod, "UI/Controls/HUDSpeedometerControl.xaml",
                                          xaml.data(), xaml.size()) != 0;
        if (!layout_registered) {
            if (!write_nitro_mediaoverride_layout(api, mod, nitro, xaml)) return;
            layout_registered = true;
            api->log(mod, "Cruise HUD combined with NitroSystem's speedometer in Mount\\mediaoverride.");
            return;
        }
        api->log(mod, "Cruise HUD combined with the NitroSystem speedometer.");
        return;
    }
    const auto legacy = std::filesystem::path(api->azimuth_dir) / L"fh2-mods" / L"FH2ANNAEngineControl" /
                        L"HUDSpeedometerControl.xaml";
    std::ifstream file(legacy, std::ios::binary);
    std::string xaml{std::istreambuf_iterator<char>(file), {}};
    if (xaml.find("EngineControlCruiseBadge") == std::string::npos) {
        if (!api->game_dir || !*api->game_dir) {
            api->log(mod, "Cruise HUD could not find the game Mount folder.");
            return;
        }
        const auto path = std::filesystem::path(api->game_dir) / L"media" / L"UI.zip";
        const auto bytes = fh2platform::unzip_file(path, "Controls/HUDSpeedometerControl.xaml");
        xaml.assign(bytes.begin(), bytes.end());
        if (!patch_layout(xaml)) {
            api->log(mod, "Cruise HUD could not prepare the speedometer control from the game's UI.zip.");
            return;
        }
    }
    layout_registered = api->set_file(mod, "UI/Controls/HUDSpeedometerControl.xaml", xaml.data(), xaml.size()) != 0;
    if (!layout_registered) api->log(mod, "Cruise HUD could not register its speedometer control.");
}

bool install(const FH2ModApi* api, FH2Mod* mod, void* game_base) {
    if (!layout_registered || !game_base) return false;
    base = reinterpret_cast<Address>(game_base);
    // The speedometer instruction is shared with the driving sampler and other mods.
    // The platform validates it when attaching the callback.
    if (!matches(hud_hidden, {0xC6, 0x87, 0x10, 0x04, 0, 0, 0}) ||
        !matches(hud_destroy, {0x48, 0x8B, 0xF9, 0x48, 0x8B, 0x99, 0x20, 0x04, 0, 0}) ||
        !matches(find_name, {0x48, 0x89, 0x4C, 0x24, 8, 0x57}) ||
        !matches(set_property, {0x48, 0x89, 0x5C, 0x24, 8, 0x48, 0x89, 0x74, 0x24, 0x10})) return false;

    platform = api;
    owner = mod;
    struct Site { Address address; const char* name; FH2InstructionFn callback; };
    constexpr Site sites[]{
        {hud_hidden, "Cruise HUD: hidden", on_hidden},
        {hud_destroy, "Cruise HUD: destroyed", on_destroy},
        {speedometer_update, "Cruise HUD: speedometer update", tick},
    };
    FH2Hook* hooks[ARRAYSIZE(sites) + 1]{};
    hooks[ARRAYSIZE(sites)] = api->hook_pointer(mod, "Cruise HUD: shown",
        reinterpret_cast<void**>(base + hud_shown_slot), reinterpret_cast<void*>(&on_shown),
        reinterpret_cast<void**>(&original_shown));
    if (!hooks[ARRAYSIZE(sites)]) return false;
    for (unsigned index = 0; index < ARRAYSIZE(sites); ++index) {
        const auto& site = sites[index];
        hooks[index] = api->hook_instruction(mod, site.name, reinterpret_cast<void*>(base + site.address),
                                             site.callback, nullptr);
        if (!hooks[index]) return false;
    }
    unsigned enabled = 0;
    while (enabled < ARRAYSIZE(hooks) && api->enable_hooks(mod, hooks[enabled])) ++enabled;
    if (enabled == ARRAYSIZE(hooks)) return true;
    while (enabled) api->disable_hooks(mod, hooks[--enabled]);
    return false;
}

} // namespace engine_control::cruise_hud
