#include "nitro_hud.hpp"
#include "cruise_hud_layout.hpp"
#ifndef FH2_NITRO_HUD_TEST
#include "fh2mod.h"

#include <filesystem>
#include <fstream>
#include <iterator>
#endif
#include <string>
#include <string_view>

namespace engine_control::cruise_hud {
namespace {

void replace_all(std::string& text, const char* from, const char* to) {
    const std::string_view old_value(from);
    const std::string_view new_value(to);
    for (std::size_t at = 0; (at = text.find(old_value, at)) != std::string::npos; at += new_value.size())
        text.replace(at, old_value.size(), new_value);
}

bool load_nitro_layout(HMODULE module, std::string& xaml) {
    const auto resource = FindResourceW(module, L"HUDSPEEDOMETERCONTROL", MAKEINTRESOURCEW(10));
    const auto size = resource ? SizeofResource(module, resource) : 0;
    const auto loaded = resource ? LoadResource(module, resource) : nullptr;
    const auto data = loaded ? LockResource(loaded) : nullptr;
    if (!data || !size) return false;
    xaml.assign(static_cast<const char*>(data), size);
    return true;
}

} // namespace

bool prepare_nitro_layout(HMODULE module, bool original_theme, std::string& xaml) {
    if (!load_nitro_layout(module, xaml)) return false;
    if (original_theme) {
        replace_all(xaml, "#FF2DB2FF", "#FFF4F444");
        replace_all(xaml, "#2AEAFAFF", "#2AFFFFB0");
        replace_all(xaml, "#22EAF8FF", "#22FFFFB0");
    }
    return patch_layout(xaml);
}

#ifndef FH2_NITRO_HUD_TEST
bool write_nitro_mediaoverride_layout(const FH2ModApi* api, FH2Mod* mod, HMODULE module,
                                      const std::string& xaml) {
    if (!api->game_dir || !*api->game_dir) {
        api->log(mod, "Cruise HUD could not find the game Mount folder for NitroSystem's mediaoverride.");
        return false;
    }

    std::string original;
    if (!load_nitro_layout(module, original)) {
        api->log(mod, "Cruise HUD could not verify NitroSystem's embedded speedometer layout.");
        return false;
    }

    const auto path = std::filesystem::path(api->game_dir) / L"mediaoverride" / L"UI" / L"Controls" /
                      L"HUDSpeedometerControl.xaml";
    std::ifstream existing_file(path, std::ios::binary);
    if (!existing_file) {
        api->log(mod, "Cruise HUD could not read NitroSystem's speedometer from Mount\\mediaoverride.");
        return false;
    }
    const std::string existing{std::istreambuf_iterator<char>(existing_file), {}};
    existing_file.close();
    if (existing_file.bad()) {
        api->log(mod, "Cruise HUD could not read NitroSystem's complete speedometer from Mount\\mediaoverride.");
        return false;
    }
    if (existing != original) {
        api->log(mod, "Cruise HUD left Mount\\mediaoverride unchanged because its speedometer is not NitroSystem's original layout.");
        return false;
    }

    if (xaml.size() > MAXDWORD) {
        api->log(mod, "Cruise HUD combined speedometer is too large to write to Mount\\mediaoverride.");
        return false;
    }
    const auto temporary = path.wstring() + L".fh2anna." + std::to_wstring(GetCurrentProcessId()) + L"." +
                           std::to_wstring(GetTickCount64()) + L".tmp";
    const auto file = CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                                  FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        api->log(mod, ("Cruise HUD could not create its temporary speedometer override (Win32 error " +
                       std::to_string(GetLastError()) + ").").c_str());
        return false;
    }

    DWORD bytes_written{};
    bool written = WriteFile(file, xaml.data(), static_cast<DWORD>(xaml.size()), &bytes_written, nullptr) != 0;
    auto write_error = written ? ERROR_SUCCESS : GetLastError();
    if (written && bytes_written != xaml.size()) {
        written = false;
        write_error = ERROR_WRITE_FAULT;
    }
    if (written && !FlushFileBuffers(file)) {
        written = false;
        write_error = GetLastError();
    }
    CloseHandle(file);
    if (!written) {
        DeleteFileW(temporary.c_str());
        api->log(mod, ("Cruise HUD could not write its temporary speedometer override (Win32 error " +
                       std::to_string(write_error) + ").").c_str());
        return false;
    }
    if (!MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        const auto error = GetLastError();
        DeleteFileW(temporary.c_str());
        api->log(mod, ("Cruise HUD could not install its speedometer override in Mount\\mediaoverride (Win32 error " +
                       std::to_string(error) + ").").c_str());
        return false;
    }
    return true;
}
#endif

} // namespace engine_control::cruise_hud
