#pragma once

#include "cruise_shortcut.hpp"
#include <cstdint>
#ifdef FH2_NITRO_COMPAT_TEST
#include <windows.h>
#include <xinput.h>
#endif

struct FH2Mod;
struct FH2ModApi;

namespace engine_control::nitro_compat {

void install(const FH2ModApi* api, FH2Mod* mod);
bool shared_binding(std::uint64_t now);
CruisePress consume(bool discard);
#ifdef FH2_NITRO_COMPAT_TEST
void set_test_original(DWORD (WINAPI* function)(DWORD, XINPUT_STATE*));
#endif

} // namespace engine_control::nitro_compat
