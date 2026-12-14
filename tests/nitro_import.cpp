#include "nitro_compat.hpp"
#include "fh2mod.h"

#include <cstring>
#include <cwchar>
#include <windows.h>
#include <xinput.h>

namespace {
unsigned binding = 3;
bool logged_failure = false;
bool pressed = false;

char nitro_version[16] = "2.0.2";
const char* mod_version(const char*) { return nitro_version; }
void log(FH2Mod*, const char* message) {
    if (std::strstr(message, "unavailable") || std::strstr(message, "could not")) logged_failure = true;
}
DWORD WINAPI fake_state(DWORD index, XINPUT_STATE* state) {
    if (index != 0) return ERROR_DEVICE_NOT_CONNECTED;
    *state = {};
    if (pressed) state->Gamepad.wButtons = XINPUT_GAMEPAD_LEFT_SHOULDER;
    return ERROR_SUCCESS;
}

void* nitro_get_state(HMODULE module) {
    auto* base = reinterpret_cast<unsigned char*>(module);
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    const auto offset = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
    const auto* entry = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(base + offset);
    for (; entry->Name; ++entry) {
        const char* name = reinterpret_cast<const char*>(base + entry->Name);
        if (_strnicmp(name, "xinput", 6) != 0) continue;
        const auto xinput = GetModuleHandleA(name);
        const auto expected = GetProcAddress(xinput, "XInputGetState");
        const auto* names = reinterpret_cast<const IMAGE_THUNK_DATA*>(base + entry->OriginalFirstThunk);
        const auto* slots = reinterpret_cast<const IMAGE_THUNK_DATA*>(base + entry->FirstThunk);
        for (std::size_t n = 0; names[n].u1.AddressOfData; ++n) {
            if (IMAGE_SNAP_BY_ORDINAL(names[n].u1.Ordinal) &&
                GetProcAddress(xinput, MAKEINTRESOURCEA(IMAGE_ORDINAL(names[n].u1.Ordinal))) == expected)
                return reinterpret_cast<void*>(slots[n].u1.Function);
            if (!IMAGE_SNAP_BY_ORDINAL(names[n].u1.Ordinal)) {
                const auto* symbol = reinterpret_cast<const IMAGE_IMPORT_BY_NAME*>(base + names[n].u1.AddressOfData);
                if (std::strcmp(reinterpret_cast<const char*>(symbol->Name), "XInputGetState") == 0)
                    return reinterpret_cast<void*>(slots[n].u1.Function);
            }
        }
    }
    return nullptr;
}
} // namespace

namespace engine_control::settings {
unsigned cruise_shortcut() { return binding; }
}

int main() {
    wchar_t path[32768]{};
    if (!GetEnvironmentVariableW(L"FH2_NITRO_DLL", path, ARRAYSIZE(path))) return 0;
    GetEnvironmentVariableA("FH2_NITRO_VERSION", nitro_version, sizeof nitro_version);
    if (!nitro_version[0]) strcpy_s(nitro_version, "2.0.2");
    const auto module = LoadLibraryW(path);
    if (!module) return 1;
    const auto before = nitro_get_state(module);
    if (!before) return 2;
    FH2ModApi api{};
    api.azimuth_dir = L"Z:\\engine-control-test-no-such-directory";
    api.mod_version = mod_version;
    api.log = log;
    engine_control::nitro_compat::install(&api, nullptr);
    const auto after = nitro_get_state(module);
    if (logged_failure || !after || after == before ||
        !engine_control::nitro_compat::shared_binding(GetTickCount64())) return 3;
    using GetState = DWORD (WINAPI*)(DWORD, XINPUT_STATE*);
    XINPUT_STATE state{};
    if (reinterpret_cast<GetState>(before)(XUSER_MAX_COUNT, &state) !=
        reinterpret_cast<GetState>(after)(XUSER_MAX_COUNT, &state)) return 4;
    engine_control::nitro_compat::set_test_original(fake_state);
    auto poll = reinterpret_cast<GetState>(after);
    engine_control::nitro_compat::consume(false);
    pressed = true;
    if (poll(0, &state) != ERROR_SUCCESS || (state.Gamepad.wButtons & XINPUT_GAMEPAD_LEFT_SHOULDER)) return 5;
    Sleep(50);
    pressed = false;
    poll(0, &state);
    int singles = 0;
    for (int i = 0; i < 7; ++i) {
        Sleep(50);
        poll(0, &state);
        const auto action = engine_control::nitro_compat::consume(false);
        if (action == engine_control::CruisePress::single) ++singles;
        else if (action != engine_control::CruisePress::none) return 6;
    }
    if (singles != 1) return 7;
    pressed = true;
    poll(0, &state);
    Sleep(30);
    pressed = false;
    poll(0, &state);
    Sleep(30);
    pressed = true;
    poll(0, &state);
    Sleep(30);
    pressed = false;
    poll(0, &state);
    if (engine_control::nitro_compat::consume(false) != engine_control::CruisePress::double_press) return 8;
    pressed = true;
    poll(0, &state);
    Sleep(510);
    poll(0, &state);
    if (!(state.Gamepad.wButtons & XINPUT_GAMEPAD_LEFT_SHOULDER)) return 9;
    pressed = false;
    poll(0, &state);
    if (engine_control::nitro_compat::consume(false) != engine_control::CruisePress::none) return 10;
    binding = 0;
    if (engine_control::nitro_compat::shared_binding(GetTickCount64())) return 11;
    pressed = true;
    if (poll(0, &state) != ERROR_SUCCESS || !(state.Gamepad.wButtons & XINPUT_GAMEPAD_LEFT_SHOULDER)) return 12;
    return 0;
}
