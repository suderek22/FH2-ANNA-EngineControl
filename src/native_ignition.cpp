#include "native_ignition.hpp"
#include "fh2mod.h"

#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <windows.h>

namespace engine_control::native_ignition {
namespace {

using Address = std::uintptr_t;
using Torque = float (*)(void*);
constexpr Address engine_torque = 0x12B4270;
constexpr Address display_rpm = 0x783E77;
constexpr Address presentation_setter = 0xF75540;
constexpr Address physics_vtable = 0x2EB5E18;
constexpr Address dynamics_to_physics = 0x3A0;
constexpr Address game_manager = 0x34ABA60;
constexpr Address context_holder = 0x34C0F40;
constexpr Address get_context = 0x2129A0;
constexpr float stationary_speed = 0.25f;
constexpr std::uint64_t hud_timeout_ms = 750;

const FH2ModApi* platform;
FH2Mod* owner;
Address base;
void* original_torque;
bool available;

// Only the HUD/game thread owns the car identity and presentation. Physics
// workers only compare the subobject address and consult the atomic lease.
const void* switched_off_car;
std::atomic<const void*> switched_off_physics{};
std::atomic<std::uint64_t> last_hud{};
std::atomic<unsigned> suppressed_torque{};
bool throttle_logged;
std::uint64_t last_context_check;

struct ContextRef {
    const void* object{};
    void* counter{};
};

template<class T>
T& field(Address object, Address offset) {
    return *reinterpret_cast<T*>(object + offset);
}

void release_context(ContextRef& context) {
    if (!context.counter) return;
    const auto counter = reinterpret_cast<Address>(context.counter);
    auto** table = field<void**>(counter, 0);
    using Release = void (*)(void*);
    if (InterlockedDecrement(&field<volatile LONG>(counter, 8)) == 0) {
        reinterpret_cast<Release>(table[0])(context.counter);
        if (InterlockedDecrement(&field<volatile LONG>(counter, 12)) == 0) {
            reinterpret_cast<Release>(table[1])(context.counter);
        }
    }
}

bool free_roam(const CarSample& car) {
    __try {
        const auto manager = field<Address>(base, game_manager);
        const auto simulation = manager ? field<Address>(manager, 0x48) : 0;
        const auto holder = field<Address>(base, context_holder);
        const auto car_address = reinterpret_cast<Address>(car.car);
        const auto state_address = reinterpret_cast<Address>(car.state);
        if (!simulation || !holder || field<std::uint8_t>(simulation, 0x28) ||
            field<int>(car_address, 0x4D30) != 1 ||
            field<Address>(state_address, 0) != base + physics_vtable) return false;

        ContextRef context;
        bool active = false;
        __try {
            using GetContext = void* (*)(void*, ContextRef*);
            reinterpret_cast<GetContext>(base + get_context)(reinterpret_cast<void*>(holder), &context);
            if (context.object) {
                active = field<int>(reinterpret_cast<Address>(context.object), 0x60) == 2;
            }
        } __finally {
            release_context(context);
        }
        return active;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool set_presentation(const CarSample& car, bool running) {
    __try {
        using SetPresentation = void (*)(const void*, std::uint8_t);
        reinterpret_cast<SetPresentation>(base + presentation_setter)(car.car, running ? 1 : 0);
        return (field<std::uint8_t>(reinterpret_cast<Address>(car.car), 0x51D6) != 0) == running;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool lease_active(const void* physics) {
    return physics && switched_off_physics.load() == physics &&
           GetTickCount64() - last_hud.load() <= hud_timeout_ms &&
           !platform->playing_online();
}

float filter_torque(void* dynamics) {
    const auto physics = reinterpret_cast<const void*>(reinterpret_cast<Address>(dynamics) +
                                                        dynamics_to_physics);
    if (lease_active(physics)) {
        suppressed_torque.fetch_add(1, std::memory_order_relaxed);
        return 0.0f;
    }
    return reinterpret_cast<Torque>(original_torque)(dynamics);
}

void filter_tachometer(FH2Context* context, void*) {
    if (lease_active(reinterpret_cast<const void*>(context->rsi))) {
        context->xmm[0].u32[0] = 0;
    }
}

void clear_lease(const CarSample* current, const char* message) {
    switched_off_physics.store(nullptr);
    if (current && current->car == switched_off_car && !current->presentation_engine) {
        set_presentation(*current, true);
    }
    switched_off_car = nullptr;
    platform->log(owner, message);
}

bool signatures_match() {
    constexpr std::uint8_t setter[]{0x48, 0x89, 0x5C, 0x24, 8, 0x57, 0x48, 0x83,
                                    0xEC, 0x20, 0x80, 0xB9, 0xD6, 0x51, 0, 0};
    constexpr std::uint8_t context[]{0x40, 0x53, 0x48, 0x83, 0xEC, 0x30, 0x48, 0x8B,
                                     0x49, 8, 0x48, 0x8B, 0xDA};
    __try {
        return std::memcmp(reinterpret_cast<void*>(base + presentation_setter), setter,
                           sizeof setter) == 0 &&
               std::memcmp(reinterpret_cast<void*>(base + get_context), context,
                           sizeof context) == 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

} // namespace

bool install(const FH2ModApi* api, FH2Mod* mod, void* game_base) {
    platform = api;
    owner = mod;
    base = reinterpret_cast<Address>(game_base);
    if (!signatures_match()) return false;
    auto* torque_hook = platform->hook_function(owner, "Engine Control: drivetrain torque",
                                                reinterpret_cast<void*>(base + engine_torque),
                                                reinterpret_cast<void*>(filter_torque), &original_torque);
    auto* tach_hook = platform->hook_instruction(owner, "Engine Control: tachometer RPM",
                                                 reinterpret_cast<void*>(base + display_rpm),
                                                 filter_tachometer, nullptr);
    if (!torque_hook || !tach_hook || !platform->enable_hooks(owner, torque_hook)) return false;
    if (!platform->enable_hooks(owner, tach_hook)) {
        platform->disable_hooks(owner, torque_hook);
        return false;
    }
    available = true;
    return true;
}

EngineControlIgnition state() {
    CarSample car{};
    if (!available || !sample_local_car(reinterpret_cast<const void*>(base), car)) {
        return ignition_unavailable;
    }
    return car.presentation_engine ? ignition_on : ignition_off;
}

bool can_toggle() {
    CarSample car{};
    return available && !platform->playing_online() &&
           sample_local_car(reinterpret_cast<const void*>(base), car) &&
           std::abs(car.speed) <= stationary_speed && free_roam(car);
}

bool set(bool running) {
    CarSample car{};
    if (!available || platform->playing_online() ||
        !sample_local_car(reinterpret_cast<const void*>(base), car) ||
        std::abs(car.speed) > stationary_speed || !free_roam(car)) return false;

    if (!set_presentation(car, running)) return false;
    if (running) {
        switched_off_physics.store(nullptr);
        switched_off_car = nullptr;
        platform->log(owner, "Ignition started; native drivetrain torque restored.");
    } else {
        const auto now = GetTickCount64();
        switched_off_car = car.car;
        last_context_check = now;
        last_hud.store(now);
        suppressed_torque.store(0);
        throttle_logged = false;
        switched_off_physics.store(car.state);
        platform->log(owner, "Ignition stopped; native drivetrain torque suppressed.");
    }
    return true;
}

bool needs_hud_sample() { return switched_off_car != nullptr; }

void observe_hud(const CarSample* sample) {
    if (!switched_off_car || !sample) return;
    if (sample->car != switched_off_car || sample->state != switched_off_physics.load()) {
        clear_lease(sample, "Ignition reset after the HUD car changed.");
        return;
    }
    const auto now = GetTickCount64();
    if (sample->presentation_engine || platform->playing_online() ||
        now - last_hud.load() > hud_timeout_ms) {
        clear_lease(sample, "Ignition reset after the native car or driving context changed.");
        return;
    }
    if (now - last_context_check >= 250) {
        last_context_check = now;
        if (!free_roam(*sample)) {
            clear_lease(sample, "Ignition reset after leaving local free roam.");
            return;
        }
    }
    last_hud.store(now);
    if (!throttle_logged && sample->throttle >= 0.2f) {
        throttle_logged = true;
        char line[160];
        std::snprintf(line, sizeof line, "Ignition off throttle check: speed %.2f m/s; torque suppressions %u.",
                      sample->speed, suppressed_torque.load());
        platform->log(owner, line);
    }
}

} // namespace engine_control::native_ignition
