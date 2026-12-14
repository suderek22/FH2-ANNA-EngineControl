#include "nitro_compat.hpp"
#include "fh2mod.h"
#include "settings.hpp"
#include "shared_lb.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <deque>
#include <filesystem>
#include <mutex>
#include <windows.h>
#include <xinput.h>

namespace engine_control::nitro_compat {
namespace {

using GetState = DWORD (WINAPI*)(DWORD, XINPUT_STATE*);
GetState original;
const FH2ModApi* platform;
FH2Mod* owner;
std::wstring ini;
std::mutex mutex;
std::array<SharedLb, XUSER_MAX_COUNT> buttons;
std::array<bool, XUSER_MAX_COUNT> down{};
std::deque<CruisePress> events;
bool installed{};
bool shared{};
bool suppressed{};
bool config_loaded{};
bool nitro_lb_enabled{};
std::uint64_t last_config{};
std::uint64_t last_consume{};

void reset() {
    for (auto& button : buttons) button.reset();
    down.fill(false);
    events.clear();
    suppressed = false;
}

bool valid_nitro_button(const wchar_t* name) {
    constexpr const wchar_t* names[]{L"LB", L"RB", L"A", L"B", L"X", L"Y", L"LS", L"RS",
                                     L"DPadUp", L"DPadDown", L"DPadLeft", L"DPadRight",
                                     L"Back", L"Start", L"LT", L"RT"};
    for (const auto* item : names)
        if (_wcsicmp(name, item) == 0) return true;
    return false;
}

bool refresh(std::uint64_t now) {
    if (!installed) return false;
    if (!config_loaded || now - last_config >= 250) {
        wchar_t value[32]{};
        GetPrivateProfileStringW(L"Settings", L"NitroButton", L"LB", value, ARRAYSIZE(value), ini.c_str());
        const bool lb = _wcsicmp(value, L"LB") == 0 || !valid_nitro_button(value);
        const bool enabled = GetPrivateProfileIntW(L"Settings", L"NitroEnabled", 1, ini.c_str()) != 0;
        nitro_lb_enabled = lb && enabled;
        last_config = now;
        config_loaded = true;
    }
    const bool next = nitro_lb_enabled && settings::cruise_shortcut() == 3;
    if (next != shared) {
        reset();
        shared = next;
    }
    return shared;
}

DWORD WINAPI filtered_state(DWORD index, XINPUT_STATE* state) {
    const DWORD result = original(index, state);
    std::lock_guard lock(mutex);
    if (!refresh(GetTickCount64()) || index >= buttons.size()) return result;
    if (result != ERROR_SUCCESS || !state) {
        buttons[index].reset();
        down[index] = false;
        return result;
    }
    const bool pressed = (state->Gamepad.wButtons & XINPUT_GAMEPAD_LEFT_SHOULDER) != 0;
    down[index] = pressed;
    const auto action = buttons[index].update(pressed, GetTickCount64());
    if (!action.nitro) state->Gamepad.wButtons &= ~XINPUT_GAMEPAD_LEFT_SHOULDER;
    if (!suppressed && action.cruise != CruisePress::none && last_consume &&
        GetTickCount64() - last_consume <= 250) {
        if (events.size() < 16) events.push_back(action.cruise);
        else platform->log(owner, "Nitro shared LB input queue is full; cruise press dropped.");
    }
    if (suppressed) {
        bool any = false;
        for (const bool held : down) any = any || held;
        if (!any) reset();
    }
    return result;
}

bool hook_import(HMODULE module) {
    auto* base = reinterpret_cast<std::uint8_t*>(module);
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew <= 0) return false;
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE || nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC)
        return false;
    const auto size = nt->OptionalHeader.SizeOfImage;
    const auto& directory = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!directory.VirtualAddress || directory.VirtualAddress >= size ||
        directory.Size > size - directory.VirtualAddress) return false;
    auto* imports = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(base + directory.VirtualAddress);
    const auto count = directory.Size / sizeof(*imports);
    for (std::size_t i = 0; i < count && imports[i].Name; ++i) {
        const auto& entry = imports[i];
        if (entry.Name >= size || entry.FirstThunk >= size || !entry.OriginalFirstThunk ||
            entry.OriginalFirstThunk >= size) return false;
        const char* name = reinterpret_cast<const char*>(base + entry.Name);
        if (_strnicmp(name, "xinput", 6) != 0) continue;
        const auto xinput = GetModuleHandleA(name);
        const auto expected = xinput ? GetProcAddress(xinput, "XInputGetState") : nullptr;
        if (!expected) return false;
        auto* slots = reinterpret_cast<IMAGE_THUNK_DATA*>(base + entry.FirstThunk);
        const auto* names = reinterpret_cast<const IMAGE_THUNK_DATA*>(base + entry.OriginalFirstThunk);
        const std::size_t limit = std::min((size - entry.FirstThunk) / sizeof(*slots),
                                           (size - entry.OriginalFirstThunk) / sizeof(*names));
        for (std::size_t n = 0; n < limit && names[n].u1.AddressOfData; ++n) {
            bool match = false;
            if (IMAGE_SNAP_BY_ORDINAL(names[n].u1.Ordinal)) {
                match = GetProcAddress(xinput, MAKEINTRESOURCEA(IMAGE_ORDINAL(names[n].u1.Ordinal))) == expected;
            } else if (names[n].u1.AddressOfData < size) {
                const auto* symbol = reinterpret_cast<const IMAGE_IMPORT_BY_NAME*>(base + names[n].u1.AddressOfData);
                match = std::strcmp(reinterpret_cast<const char*>(symbol->Name), "XInputGetState") == 0;
            }
            if (!match) continue;
            auto* slot = reinterpret_cast<void* volatile*>(&slots[n].u1.Function);
            if (*slot != reinterpret_cast<void*>(expected)) return false;
            DWORD protection{};
            if (!VirtualProtect(const_cast<void**>(slot), sizeof(*slot), PAGE_READWRITE, &protection)) return false;
            original = reinterpret_cast<GetState>(expected);
            const auto prior = InterlockedCompareExchangePointer(slot, reinterpret_cast<void*>(&filtered_state),
                                                                  reinterpret_cast<void*>(expected));
            DWORD ignored{};
            if (!VirtualProtect(const_cast<void**>(slot), sizeof(*slot), protection, &ignored))
                platform->log(owner, "Nitro compatibility could not restore import-table protection.");
            return prior == reinterpret_cast<void*>(expected);
        }
    }
    return false;
}

} // namespace

void install(const FH2ModApi* api, FH2Mod* mod) {
    const auto* version = api->mod_version("NitroSystem");
    if (!version) return;
    if (std::strcmp(version, "2.0.2") != 0 && std::strcmp(version, "2.0.3") != 0) {
        api->log(mod, "NitroSystem shared LB compatibility unavailable: supported versions are 2.0.2 and 2.0.3.");
        return;
    }
    platform = api;
    owner = mod;
    ini = (std::filesystem::path(api->azimuth_dir) / L"fh2-mods" / L"FnFNitro.ini").wstring();
    const auto module = GetModuleHandleW(L"FnFNitro.dll");
    if (!module || !hook_import(module)) {
        api->log(mod, "NitroSystem controller compatibility unavailable: unsupported or already modified XInput import.");
        return;
    }
    std::lock_guard lock(mutex);
    installed = true;
    api->log(mod, "NitroSystem shared LB compatibility enabled (500 ms hold).");
}

bool shared_binding(std::uint64_t now) {
    std::lock_guard lock(mutex);
    return refresh(now);
}

CruisePress consume(bool discard) {
    std::lock_guard lock(mutex);
    last_consume = GetTickCount64();
    if (discard) {
        events.clear();
        suppressed = true;
        return CruisePress::none;
    }
    if (events.empty()) return CruisePress::none;
    const auto action = events.front();
    events.pop_front();
    return action;
}

#ifdef FH2_NITRO_COMPAT_TEST
void set_test_original(GetState function) { original = function; }
#endif

} // namespace engine_control::nitro_compat
