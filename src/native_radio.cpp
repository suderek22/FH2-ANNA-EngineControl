#include "native_radio.hpp"
#include "settings.hpp"

#include <array>
#include <cstring>
#include <windows.h>

namespace engine_control::native_radio {
namespace {

using Bytes = const unsigned char*;
constexpr auto owner_offset = 0x34C0F40;
constexpr auto get_radio = 0x766C70;
constexpr auto set_station = 0x65B310;
constexpr auto is_locked = 0x668810;
constexpr char off[] = "StationOff";

struct RadioRef { Bytes radio{}; Bytes control{}; };

struct GameString {
    union { char inline_text[16]; const char* large; } data{};
    std::size_t length{};
    std::size_t capacity{15};

    explicit GameString(const char* name) : length(std::strlen(name)) {
        if (length < sizeof data.inline_text) std::memcpy(data.inline_text, name, length + 1);
        else { data.large = name; capacity = length; }
    }
};

std::array<char, 128> saved{};
const void* saved_car{};
Bytes saved_radio{};

template<typename T>
T read(Bytes at, std::uintptr_t offset) { return *reinterpret_cast<const T*>(at + offset); }

void release(RadioRef ref) {
    if (!ref.control) return;
    auto* counts = reinterpret_cast<volatile LONG*>(const_cast<unsigned char*>(ref.control) + 8);
    if (InterlockedDecrement(counts) != 0) return;
    using Release = void (*)(Bytes);
    auto* methods = read<Release*>(ref.control, 0);
    methods[0](ref.control);
    if (InterlockedDecrement(counts + 1) == 0) methods[1](ref.control);
}

void change(Bytes game, const void* car, bool restoring) {
    RadioRef ref{};
    __try {
        const auto context = read<Bytes>(game, owner_offset);
        if (!context || !read<Bytes>(context, 8)) return;
        reinterpret_cast<void (*)(Bytes, RadioRef*)>(reinterpret_cast<std::uintptr_t>(game) + get_radio)(context, &ref);
        if (!ref.radio || !read<Bytes>(ref.radio, 0x60)) return;
        const auto length = read<std::size_t>(ref.radio, 0x88);
        const auto capacity = read<std::size_t>(ref.radio, 0x90);
        if (!length || length >= saved.size() || length > capacity) return;
        const auto* name = capacity >= 16 ? read<const char*>(ref.radio, 0x78) :
            reinterpret_cast<const char*>(ref.radio + 0x78);
        if (!name || name[length] || std::memchr(name, 0, length)) return;
        const bool station_off = std::strcmp(name, off) == 0;
        using Tune = void (*)(Bytes, const GameString*);
        const auto tune = reinterpret_cast<Tune>(reinterpret_cast<std::uintptr_t>(game) + set_station);
        if (restoring) {
            if (!station_off || saved_car != car || saved_radio != ref.radio) return;
            const GameString station(saved.data());
            if (!reinterpret_cast<bool (*)(Bytes, const GameString*)>(reinterpret_cast<std::uintptr_t>(game) + is_locked)(ref.radio, &station))
                tune(ref.radio, &station);
        } else if (!station_off) {
            std::memcpy(saved.data(), name, length + 1);
            const GameString station(off);
            tune(ref.radio, &station);
            saved_car = car;
            saved_radio = ref.radio;
        }
    } __finally {
        release(ref);
    }
}

void guarded_change(const void* game, const void* car, bool restoring) {
    __try {
        change(static_cast<Bytes>(game), car, restoring);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        reset();
    }
}

} // namespace

void reset() { saved_car = nullptr; saved_radio = nullptr; saved[0] = 0; }

void stop(const void* game, const void* car) {
    reset();
    if (settings::vehicle_option(settings::VehicleOption::radio_ignition)) guarded_change(game, car, false);
}

void restart(const void* game, const void* car) {
    if (saved_car == car && settings::vehicle_option(settings::VehicleOption::radio_ignition))
        guarded_change(game, car, true);
    reset();
}

} // namespace engine_control::native_radio
