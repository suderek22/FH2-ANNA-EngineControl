#include "car_probe.hpp"

#include <cmath>
#include <cstdint>
#include <cstring>
#include <windows.h>

namespace engine_control {
namespace {

using Bytes = const std::uint8_t*;
using LocalPlayer = void* (*)(void*, int);
using GetCar = void* (*)(void*, Bytes*);
using ReleaseCar = void (*)(Bytes);

constexpr auto player_manager = 0x34ABA60;
constexpr auto local_player = 0x21E0C0;
constexpr auto get_car = 0x2DA060;
constexpr auto car_vtable = 0x2C5CB80;
constexpr auto car_state_getter = 0xF605D0;
constexpr auto speedometer_update = 0x783E67;
constexpr auto profile_manager = 0x34B3E18;
constexpr auto current_profile = 0xB2BC80;
constexpr auto profile_lookup = 0x2E11F0;
constexpr auto destroy_variant = 0x107D880;
constexpr auto shifting_key = 0x1DF8CA0;
constexpr auto hud_car = 0xE8;
constexpr auto rad_per_sec_to_rpm = 9.5492966f;

template<typename T>
T read(Bytes address, std::uintptr_t offset) {
    return *reinterpret_cast<const T*>(address + offset);
}

bool read_sample(Bytes car, Bytes expected_state, CarSample& sample) {
    __try {
        const auto state = read<Bytes>(car, 0x4C08);
        if (!state || (expected_state && state != expected_state)) return false;
        sample = {
            car,
            state,
            read<float>(state, 0x148) * rad_per_sec_to_rpm,
            read<float>(state, 0x1C8) * rad_per_sec_to_rpm,
            read<float>(state, 0x1CC) * rad_per_sec_to_rpm,
            read<float>(state, 0xE28),
            read<float>(state, 0xDB4),
            read<int>(state, 0xBA4),
            read<std::uint8_t>(car, 0x51D6),
        };
        return std::isfinite(sample.rpm) && std::isfinite(sample.redline) &&
               std::isfinite(sample.limiter) && std::isfinite(sample.speed) &&
               std::isfinite(sample.throttle);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

} // namespace

bool supports_car_probe(const void* game_base) {
    if (!game_base) return false;
    const auto base = static_cast<Bytes>(game_base);
    constexpr std::uint8_t player_code[]{0x48, 0x8B, 0x49, 0x48, 0x48, 0x85, 0xC9, 0x0F,
                                         0x85, 0x53, 0x34, 0x0C, 0, 0x33, 0xC0, 0xC3};
    constexpr std::uint8_t car_code[]{0x48, 0x89, 0x5C, 0x24, 8, 0x48, 0x89, 0x6C,
                                      0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x57};
    constexpr std::uint8_t state_code[]{0x48, 0x8B, 0x81, 8, 0x4C, 0, 0, 0xC3};
    __try {
        const auto dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
        if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew < sizeof(*dos) ||
            dos->e_lfanew > 0x1000) return false;
        const auto nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
        return nt->Signature == IMAGE_NT_SIGNATURE &&
               nt->FileHeader.Machine == IMAGE_FILE_MACHINE_AMD64 &&
               nt->OptionalHeader.Magic == IMAGE_NT_OPTIONAL_HDR64_MAGIC &&
               nt->FileHeader.TimeDateStamp == 0x565501ED &&
               nt->OptionalHeader.SizeOfImage == 0x3A18000 &&
               std::memcmp(base + local_player, player_code, sizeof player_code) == 0 &&
               std::memcmp(base + get_car, car_code, sizeof car_code) == 0 &&
               std::memcmp(base + car_state_getter, state_code, sizeof state_code) == 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool sample_local_car(const void* game_base, CarSample& sample) {
    const auto base = static_cast<Bytes>(game_base);
    bool sampled = false;
    __try {
        const auto manager = read<void*>(base, player_manager);
        if (!manager) return false;
        const auto player = reinterpret_cast<LocalPlayer>(reinterpret_cast<std::uintptr_t>(base) + local_player)(manager, 0);
        if (!player) return false;

        Bytes car = nullptr;
        reinterpret_cast<GetCar>(reinterpret_cast<std::uintptr_t>(base) + get_car)(player, &car);
        if (!car) return false;

        const auto vtable = read<Bytes>(car, 0);
        const auto release = read<ReleaseCar>(vtable, 0x18);
        sampled = vtable == base + car_vtable && read_sample(car, nullptr, sample);
        release(car);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    return sampled;
}

int read_profile_shifting(const void* game_base) {
    if (!game_base) return -1;
    const auto base = static_cast<Bytes>(game_base);
    constexpr std::uint8_t profile_code[]{0x48, 0x83, 0xEC, 0x28, 0x48, 0x8B, 0x0D, 0xD5,
                                          0xFD, 0x97, 0x02, 0xE8, 0xE0, 0x23, 0x6F, 0xFF};
    constexpr std::uint8_t lookup_code[]{0x48, 0x8B, 0xC4, 0x48, 0x89, 0x50, 0x10,
                                         0x57, 0x48, 0x81, 0xEC, 0xA0};
    constexpr std::uint8_t destroy_code[]{0x48, 0x8D, 0x05, 0x39, 0xD3, 0xDF, 0x01,
                                          0x83, 0xCA, 0xFF, 0x48, 0x89, 0x01};
    constexpr char key[] = "Main/Shifting";
    __try {
        if (!read<void*>(base, player_manager) || !read<void*>(base, profile_manager) ||
            std::memcmp(base + current_profile, profile_code, sizeof profile_code) != 0 ||
            std::memcmp(base + profile_lookup, lookup_code, sizeof lookup_code) != 0 ||
            std::memcmp(base + destroy_variant, destroy_code, sizeof destroy_code) != 0 ||
            std::memcmp(base + shifting_key, key, sizeof key) != 0) return -1;

        const auto address = reinterpret_cast<std::uintptr_t>(base);
        const auto profile = reinterpret_cast<void* (*)()>(address + current_profile)();
        if (!profile) return -1;

        // CVariant: the byte getter used by the game reads +8. Type -1 means missing.
        alignas(16) std::uint8_t variant[0x20]{};
        reinterpret_cast<void* (*)(void*, void*, const char*)>(address + profile_lookup)(
            profile, variant, reinterpret_cast<const char*>(base + shifting_key));
        std::int32_t type;
        std::memcpy(&type, variant + 0x10, sizeof type);
        const int value = variant[8];
        reinterpret_cast<void (*)(void*)>(address + destroy_variant)(variant);
        return type != -1 && value <= 2 ? value : -1;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}

void* shift_probe_site(void* game_base) {
    // The platform validates the instruction and can join an existing hook at this site.
    return game_base ? static_cast<std::uint8_t*>(game_base) + speedometer_update : nullptr;
}

bool sample_speedometer(const void* hud, const void* state, CarSample& sample) {
    if (!hud || !state) return false;
    __try {
        const auto car = read<Bytes>(static_cast<Bytes>(hud), hud_car);
        return car && read_sample(car, static_cast<Bytes>(state), sample);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

} // namespace engine_control
