#include "native_shift.hpp"
#include "fh2mod.h"

#include <cstdint>
#include <cstring>
#include <windows.h>

namespace engine_control::native_shift {
namespace {

using Address = std::uintptr_t;
constexpr Address dynamics_to_state = 0x3A0;
constexpr Address transmission_mode = 0xE54;
constexpr Address gear_count = 0xE5C;
constexpr Address shift_table = 0xE60;
constexpr Address downshift_branch = 0x12ECBED;
constexpr Address upshift_branch = 0x12ECC0E;
constexpr auto radians_to_rpm = 9.5492966f;
constexpr std::uint64_t hud_timeout_ms = 750;

std::atomic<bool> enabled{};
std::atomic<Address> local_dynamics{};
std::atomic<std::uint64_t> last_hud{};
std::atomic<EngineControlTransmission> local_transmission{transmission_unavailable};
const FH2ModApi* platform;
const std::atomic<Mode>* mode;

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

void compare_shift_rpm(FH2Context* context, void* user) {
    const auto dynamics = static_cast<Address>(context->rbx);
    if (dynamics != local_dynamics.load() || read<int>(dynamics, transmission_mode) != 0 ||
        GetTickCount64() - last_hud.load() > hud_timeout_ms || platform->playing_online()) return;
    const float scale = shift_scale(mode->load());
    if (scale == 1.0f) return;

    ShiftPoints stock{};
    if (!read_thresholds(dynamics, static_cast<unsigned>(context->r8), stock)) return;
    float rpm;
    std::memcpy(&rpm, &context->xmm[0].u32[0], sizeof rpm);
    if (!std::isfinite(rpm)) return;
    const float limit = (user ? stock.upshift : stock.downshift) * scale;

    // These callbacks run between VCOMISS and its conditional branch.
    // Replace the ordered compare result while preserving all other flags.
    constexpr std::uint64_t carry = 1;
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

} // namespace

bool install(const FH2ModApi* api, FH2Mod* mod, void* game_base, const std::atomic<Mode>& active_mode) {
    const auto base = static_cast<std::uint8_t*>(game_base);
    if (!base || !signatures_match(base)) return false;
    platform = api;
    mode = &active_mode;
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
    enabled.store(true);
    return true;
}

bool needs_hud_sample() { return enabled.load(); }

void observe_hud(const CarSample* sample) {
    if (!enabled.load()) return;
    if (!sample || platform->playing_online()) {
        local_dynamics.store(0);
        local_transmission.store(transmission_unavailable);
        return;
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

bool trace_thresholds(const CarSample& sample, int gear, ShiftPoints& stock, ShiftPoints& adjusted) {
    if (transmission() != transmission_automatic) return false;
    const auto dynamics = dynamics_for(sample);
    __try {
        if (dynamics != local_dynamics.load() ||
            !read_thresholds(dynamics, static_cast<unsigned>(gear), stock)) return false;
        stock.upshift *= radians_to_rpm;
        stock.downshift *= radians_to_rpm;
        const auto scale = shift_scale(mode->load());
        adjusted = {stock.upshift * scale, stock.downshift * scale};
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

} // namespace engine_control::native_shift
