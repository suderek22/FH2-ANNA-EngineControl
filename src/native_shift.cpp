#include "native_shift.hpp"
#include "fh2mod.h"
#include "settings.hpp"
#include "skip_downshift.hpp"

#include <atomic>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <windows.h>

namespace engine_control::native_shift {
namespace {

using Address = std::uintptr_t;
constexpr Address dynamics_to_state = 0x3A0;
constexpr Address transmission_mode = 0xE54;
constexpr Address current_gear = 0xE40;
constexpr Address shaft_speed = 0xE44;
constexpr Address redline = 0x568;
constexpr Address limiter = 0x56C;
constexpr Address gear_count = 0xE5C;
constexpr Address shift_table = 0xE60;
constexpr Address downshift_branch = 0x12ECBED;
constexpr Address upshift_branch = 0x12ECC0E;
constexpr Address downshift_target_sites[]{0x12F0D76, 0x12F1555};
constexpr Address upshift_target_sites[]{0x12F0CE7, 0x12F14BF};
constexpr std::uint64_t carry = 1;
constexpr std::uint64_t hud_timeout_ms = 750;

std::atomic<bool> enabled{};
std::atomic<Address> local_dynamics{};
std::atomic<std::uint64_t> last_hud{};
std::atomic<EngineControlTransmission> local_transmission{transmission_unavailable};
const FH2ModApi* platform;
FH2Mod* owner;
std::atomic<unsigned> last_skip{};
Mode (*mode)();

template<class T>
T read(Address address, Address offset) {
    return *reinterpret_cast<const T*>(address + offset);
}

Address dynamics_for(const CarSample& sample) {
    return reinterpret_cast<Address>(sample.state) - dynamics_to_state;
}

bool read_thresholds(Address dynamics, unsigned gear, ShiftPoints& stock) {
    const auto count = read<unsigned>(dynamics, gear_count);
    if (gear == 0 || gear >= count || gear >= 9) return false;
    const auto entry = shift_table + gear * 12;
    stock = {read<float>(dynamics, entry + 8), read<float>(dynamics, entry + 4)};
    return std::isfinite(stock.upshift) && std::isfinite(stock.downshift) &&
           stock.downshift >= 0 && stock.upshift > stock.downshift;
}

bool local_automatic(Address dynamics) {
    return dynamics && dynamics == local_dynamics.load() &&
           GetTickCount64() - last_hud.load() <= hud_timeout_ms &&
           !platform->playing_online() && read<int>(dynamics, transmission_mode) == 0;
}

void select_shift_target(FH2Context* context, void* user) {
    const bool upshift = user != nullptr;
    const auto dynamics = static_cast<Address>(context->rbx);
    if (upshift ? !settings::allow_skip_upshifts() : !settings::allow_skip_downshifts()) return;
    // The downshift sites have a separate low-speed branch controlled by carry.
    if ((!upshift && (context->rflags & carry)) || !local_automatic(dynamics)) return;

    const auto from = read<std::uint8_t>(dynamics, current_gear);
    const auto requested = static_cast<unsigned>(context->rcx & 0xFF);
    const auto count = read<unsigned>(dynamics, gear_count);
    if (!from || from >= count || from >= 9 ||
        (upshift ? requested != from + 1u : requested + 1u != from)) return;

    const auto read_gear = [dynamics](unsigned gear) {
        ShiftPoints thresholds{};
        if (!read_thresholds(dynamics, gear, thresholds)) return ShiftGear{};
        return ShiftGear{read<float>(dynamics, shift_table + gear * 12), thresholds};
    };
    const auto shaft = read<float>(dynamics, shaft_speed);
    const auto limit = std::min(read<float>(dynamics, redline), read<float>(dynamics, limiter));
    const auto scale = shift_scale(mode());
    const auto target = upshift ? skip_upshift(requested, count, shaft, limit, scale, read_gear) :
                                 skip_downshift(requested, shaft, limit, scale, read_gear);
    if (target == requested) return;
    context->rcx = (context->rcx & ~std::uint64_t{0xFF}) | target;
    last_skip.store(static_cast<unsigned>(from) << 8 | target, std::memory_order_relaxed);
}

void compare_shift_rpm(FH2Context* context, void* user) {
    const auto dynamics = static_cast<Address>(context->rbx);
    if (!local_automatic(dynamics)) return;
    const float scale = shift_scale(mode());
    if (scale == 1.0f) return;

    ShiftPoints stock{};
    if (!read_thresholds(dynamics, static_cast<unsigned>(context->r8), stock)) return;
    float rpm;
    std::memcpy(&rpm, &context->xmm[0].u32[0], sizeof rpm);
    if (!std::isfinite(rpm)) return;
    const float limit = (user ? stock.upshift : stock.downshift) * scale;

    // These callbacks run between VCOMISS and its conditional branch.
    // Replace the ordered compare result while preserving all other flags.
    constexpr std::uint64_t parity = 1 << 2;
    constexpr std::uint64_t zero = 1 << 6;
    context->rflags &= ~(carry | parity | zero);
    if (rpm < limit) context->rflags |= carry;
    if (rpm == limit) context->rflags |= zero;
}

bool signatures_match(const std::uint8_t* base) {
    constexpr std::uint8_t automatic[]{0x83, 0xB9, 0x54, 0x0E, 0, 0, 0};
    constexpr std::uint8_t down[]{0xC5, 0xF8, 0x2F, 0x84, 0x8B, 0x64, 0x0E, 0, 0, 0x73, 0x16};
    constexpr std::uint8_t up[]{0xC5, 0xF8, 0x2F, 0x84, 0x83, 0x68, 0x0E, 0, 0, 0x0F, 0x86};
    __try {
        return std::memcmp(base + 0x12EC9D6, automatic, sizeof automatic) == 0 &&
               std::memcmp(base + downshift_branch - 9, down, sizeof down) == 0 &&
               std::memcmp(base + upshift_branch - 9, up, sizeof up) == 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool install_skip_hooks(const FH2ModApi* api, FH2Mod* mod, std::uint8_t* base, void* upshift) {
    constexpr std::uint8_t store[]{0x88, 0x8B, 0x41, 0x0E, 0, 0, 0x73, 0x0F};
    constexpr std::uint8_t up_store[]{0x88, 0x8B, 0x41, 0x0E, 0, 0, 0x0F, 0xB6, 0xD1};
    const auto& sites = upshift ? upshift_target_sites : downshift_target_sites;
    FH2Hook* hooks[2]{};
    for (unsigned index = 0; index < 2; ++index) {
        auto* site = base + sites[index];
        if (std::memcmp(site, upshift ? up_store : store, upshift ? sizeof up_store : sizeof store) != 0) return false;
        hooks[index] = api->hook_instruction(mod, upshift ? "Engine Control: automatic skip upshift" :
                                                       "Engine Control: automatic skip downshift",
                                             site, select_shift_target, upshift);
        if (!hooks[index]) return false;
    }
    if (!api->enable_hooks(mod, hooks[0])) return false;
    if (api->enable_hooks(mod, hooks[1])) return true;
    api->disable_hooks(mod, hooks[0]);
    return false;
}

} // namespace

bool install(const FH2ModApi* api, FH2Mod* mod, void* game_base, Mode (*active_mode)()) {
    const auto base = static_cast<std::uint8_t*>(game_base);
    if (!base || !signatures_match(base)) return false;
    platform = api;
    owner = mod;
    mode = active_mode;
    static int upshift;
    auto* down = api->hook_instruction(mod, "Engine Control: automatic downshift threshold",
                                       base + downshift_branch, compare_shift_rpm, nullptr);
    auto* up = api->hook_instruction(mod, "Engine Control: automatic upshift threshold",
                                     base + upshift_branch, compare_shift_rpm, &upshift);
    if (!down || !up || !api->enable_hooks(mod, down)) return false;
    if (!api->enable_hooks(mod, up)) {
        api->disable_hooks(mod, down);
        return false;
    }
    platform->log(owner, install_skip_hooks(api, mod, base, nullptr)
        ? "Native automatic skip downshifts available."
        : "Native automatic skip downshifts unavailable on this game build or hook configuration.");
    platform->log(owner, install_skip_hooks(api, mod, base, &upshift)
        ? "Native automatic skip upshifts available."
        : "Native automatic skip upshifts unavailable on this game build or hook configuration.");
    enabled.store(true);
    return true;
}

bool needs_hud_sample() { return enabled.load(); }

void observe_hud(const CarSample* sample) {
    if (!enabled.load()) return;
    if (!sample || platform->playing_online()) {
        last_skip.store(0, std::memory_order_relaxed);
        local_dynamics.store(0);
        local_transmission.store(transmission_unavailable);
        return;
    }
    if (const auto shift = last_skip.exchange(0, std::memory_order_relaxed)) {
        char line[64];
        std::snprintf(line, sizeof line, "Automatic skip %s %u -> %u.",
                      (shift >> 8) < (shift & 0xFF) ? "upshift" : "downshift", shift >> 8, shift & 0xFF);
        platform->log(owner, line);
    }
    const auto dynamics = dynamics_for(*sample);
    __try {
        const auto native_mode = read<int>(dynamics, transmission_mode);
        switch (native_mode) {
        case 0: local_transmission.store(transmission_automatic); break;
        case 1: local_transmission.store(transmission_manual); break;
        case 2: local_transmission.store(transmission_manual_with_clutch); break;
        default: local_transmission.store(transmission_unavailable); break;
        }
        local_dynamics.store(dynamics);
        last_hud.store(GetTickCount64());
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        local_dynamics.store(0);
        local_transmission.store(transmission_unavailable);
    }
}

EngineControlTransmission transmission() {
    return GetTickCount64() - last_hud.load() <= hud_timeout_ms ?
           local_transmission.load() : transmission_unavailable;
}

} // namespace engine_control::native_shift
