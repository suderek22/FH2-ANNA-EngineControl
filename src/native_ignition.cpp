#include "native_ignition.hpp"
#include "native_radio.hpp"
#include "fh2mod.h"
#include "ignition_timing.hpp"
#include "startup_audio.hpp"
#include "settings.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <windows.h>

namespace engine_control::native_ignition {
namespace {

using Address = std::uintptr_t;
using Torque = float (*)(void*);
constexpr Address engine_torque = 0x12B4270;
constexpr Address display_rpm = 0x783E77;
constexpr Address car_audio_parameters = 0xF7D86A;
constexpr Address car_material_engine_input = 0xF7EABC;
constexpr Address render_headlights = 0xF5C947;
constexpr Address cockpit_headlights = 0xF7C3F7;
constexpr Address headlight_override = 0x51A1;
constexpr Address override_headlights_on = 0x51A2;
constexpr Address automatic_headlights_on = 0x51B4;
constexpr Address cockpit_engine_input = 0xF7C3AD;
constexpr Address cockpit_tach_on = 0xF7C46C;
constexpr Address cockpit_tach_off = 0xF7C51E;
constexpr Address cockpit_fuel_on = 0xF7C48C;
constexpr Address cockpit_fuel_off = 0xF7C52E;
constexpr Address fuel_getter = 0x12C25B0;
constexpr float rpm_to_cockpit = 0.001f;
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
std::atomic<std::uint64_t> animation_clock{};
std::atomic<const void*> gauge_car{};
std::atomic<const void*> gauge_physics{};
std::atomic<float> parked_fuel{};
std::atomic<float> shutdown_rpm{};
std::atomic<bool> parked_with_headlights{};
bool headlights_available;
std::atomic<bool> idle_requested{};

bool throttle_logged;
std::uint64_t starter_cue_end_ms;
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

IgnitionTiming timing() { return IgnitionTiming::unpack(animation_clock.load()); }

void enter_phase(IgnitionPhase phase, std::uint64_t now) {
    animation_clock.store(IgnitionTiming{phase, now}.pack());
}

void clear_gauges() {
    idle_requested.store(false);
    parked_with_headlights.store(false);
    gauge_car.store(nullptr);
    gauge_physics.store(nullptr);
    enter_phase(IgnitionPhase::normal, 0);
}

float read_fuel(const CarSample& car) {
    __try {
        const auto vtable = field<Address>(reinterpret_cast<Address>(car.state), 0);
        const auto getter = field<Address>(vtable, 0x368);
        if (vtable != base + physics_vtable || getter != base + fuel_getter) return 0.0f;
        const auto value = reinterpret_cast<float (*)(const void*)>(getter)(car.state);
        return std::isfinite(value) ? std::clamp(value, 0.0f, 1.0f) : 0.0f;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0.0f;
    }
}

void load_audio_paths(void* game_base) {
    HMODULE module;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCWSTR>(&base), &module)) return;
    wchar_t path[32768];
    const auto length = GetModuleFileNameW(module, path, ARRAYSIZE(path));
    if (length == 0 || length >= ARRAYSIZE(path)) return;
    const auto directory = std::filesystem::path(path).parent_path() / L"FH2ANNAEngineControl";
    startup_audio::install(platform, owner, game_base, directory.c_str());
}

void apply_rpm(FH2Context* context, unsigned reg, float units) {
    const auto now = GetTickCount64();
    const auto phase = timing();
    float rpm;
    std::memcpy(&rpm, &context->xmm[reg].u32[0], sizeof rpm);
    switch (phase.phase) {
    case IgnitionPhase::off:
        rpm = shutdown_rpm.load() * units * (1.0f - phase.animation(now, shutdown_gauge_ms));
        break;
    case IgnitionPhase::cranking:
        rpm = crank_rpm * units * phase.animation(now, crank_ms);
        break;
    case IgnitionPhase::catching: {
        const auto blend = phase.animation(now, catch_ms);
        rpm = crank_rpm * units * (1.0f - blend) + rpm * blend;
        break;
    }
    default:
        return;
    }
    std::memcpy(&context->xmm[reg].u32[0], &rpm, sizeof rpm);
}

bool displays_unpowered(Address car) {
    if (reinterpret_cast<const void*>(car) != gauge_car.load() ||
        GetTickCount64() - last_hud.load() > hud_timeout_ms) return false;
    const auto phase = timing().phase;
    return phase == IgnitionPhase::off || phase == IgnitionPhase::cranking;
}

bool headlights_on(const CarSample& car) {
    if (!headlights_available || !settings::sync_headlights()) return false;
    const auto address = reinterpret_cast<Address>(car.car);
    __try {
        const auto input = field<std::uint8_t>(address, headlight_override) ?
                           override_headlights_on : automatic_headlights_on;
        return field<std::uint8_t>(address, input) != 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool suppress_headlights(Address car) {
    return parked_with_headlights.load() && settings::sync_headlights() && displays_unpowered(car);
}

void filter_render_headlights(FH2Context* context, void*) {
    // The light renderer receives the effective headlight state in EBX.
    if (suppress_headlights(context->rdi)) context->rbx = 0;
}

void filter_cockpit_headlights(FH2Context* context, void*) {
    // Preserve the native lighting request and only mask the display input.
    if (suppress_headlights(context->rbx)) context->rax = 0;
}

void cockpit_power(FH2Context* context, void*) {
    // The cockpit animation graph receives GameInputs:EngineStart.
    if (displays_unpowered(context->rbx)) context->rax = 0;
}

void car_material_power(FH2Context* context, void*) {
    // The car material inputs receive their own copy of the engine flag.
    if (displays_unpowered(context->rbx)) context->rax = 0;
}

void cockpit_tach(FH2Context* context, void*) {
    if (reinterpret_cast<const void*>(context->rbx) == gauge_car.load()) {
        apply_rpm(context, 1, rpm_to_cockpit);
    }
}

void cockpit_fuel(FH2Context* context, void*) {
    if (reinterpret_cast<const void*>(context->rbx) != gauge_car.load()) return;
    const auto now = GetTickCount64();
    const auto phase = timing();
    float fuel;
    if (phase.phase == IgnitionPhase::off) {
        fuel = parked_fuel.load() * (1.0f - phase.animation(now, shutdown_gauge_ms));
    } else if (phase.phase == IgnitionPhase::cranking) {
        fuel = parked_fuel.load() * phase.animation(now, crank_ms);
    } else if (phase.phase == IgnitionPhase::catching) {
        fuel = parked_fuel.load();
    } else {
        return;
    }
    std::memcpy(&context->xmm[1].u32[0], &fuel, sizeof fuel);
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
    if (reinterpret_cast<const void*>(context->rsi) == gauge_physics.load()) {
        apply_rpm(context, 0, 1.0f);
    }
}

void filter_audio_parameters(FH2Context* context, void*) {
    if (reinterpret_cast<const void*>(context->rdi) != gauge_car.load()) return;
    const auto now = GetTickCount64();
    const auto phase = timing();
    if (now - last_hud.load() > hud_timeout_ms ||
        (phase.phase != IgnitionPhase::off && phase.phase != IgnitionPhase::cranking)) return;
    if (phase.phase == IgnitionPhase::cranking && idle_requested.load()) return;

    // Change only the engine fields in the completed audio payload. In
    // particular, keep the game's wiper state and windscreen parameters.
    const auto params = context->r15;
    const auto rpm = phase.phase == IgnitionPhase::off
        ? shutdown_rpm.load() * (1.0f - phase.animation(now, shutdown_gauge_ms))
        : 0.0f;
    field<float>(params, 0xA0) = rpm;
    field<std::uint8_t>(params, 0x16C) = rpm > 100.0f;
}

void clear_lease(const char* message) {
    native_radio::reset();
    switched_off_physics.store(nullptr);
    switched_off_car = nullptr;
    starter_cue_end_ms = 0;
    clear_gauges();
    platform->log(owner, message);
}

template<std::size_t N>
bool matches(Address address, const std::uint8_t (&signature)[N]) {
    return std::memcmp(reinterpret_cast<void*>(base + address), signature, N) == 0;
}

bool signatures_match() {
    constexpr std::uint8_t params[]{0x4C, 0x8D, 0x9C, 0x24, 0x28, 1, 0, 0};
    constexpr std::uint8_t cockpit[]{0x0F, 0xB6, 0x83, 0xD6, 0x51, 0, 0,
                                     0xC5, 0x7A, 0x10, 0x0D};
    constexpr std::uint8_t material[]{0x0F, 0xB6, 0x83, 0xD6, 0x51, 0, 0,
                                      0x88, 0x83, 0xBA, 0x51, 0, 0};
    constexpr std::uint8_t context[]{0x40, 0x53, 0x48, 0x83, 0xEC, 0x30, 0x48, 0x8B,
                                     0x49, 8, 0x48, 0x8B, 0xDA};
    __try {
        return matches(car_audio_parameters, params) &&
               matches(cockpit_engine_input - 7, cockpit) &&
               matches(car_material_engine_input - 7, material) && matches(get_context, context);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool install_headlights() {
    constexpr std::uint8_t render[]{0x0F, 0xB6, 0x99, 0xB4, 0x51, 0, 0, 0x33, 0xD2};
    constexpr std::uint8_t cockpit[]{0x0F, 0xB6, 0x83, 0xB4, 0x51, 0, 0, 0x84, 0xC0};
    if (!matches(render_headlights - 7, render) || !matches(cockpit_headlights - 7, cockpit)) return false;
    auto* exterior = platform->hook_instruction(owner, "Engine Control: headlight output",
        reinterpret_cast<void*>(base + render_headlights), filter_render_headlights, nullptr);
    auto* interior = platform->hook_instruction(owner, "Engine Control: cockpit headlight input",
        reinterpret_cast<void*>(base + cockpit_headlights), filter_cockpit_headlights, nullptr);
    if (!exterior || !interior || !platform->enable_hooks(owner, exterior)) return false;
    if (platform->enable_hooks(owner, interior)) return true;
    platform->disable_hooks(owner, exterior);
    return false;
}

} // namespace

bool install(const FH2ModApi* api, FH2Mod* mod, void* game_base) {
    platform = api;
    owner = mod;
    base = reinterpret_cast<Address>(game_base);
    if (!signatures_match()) return false;

    struct InstructionHook {
        Address address;
        const char* name;
        FH2InstructionFn callback;
    };
    constexpr InstructionHook instructions[]{
        {car_audio_parameters, "Engine Control: engine audio parameters", filter_audio_parameters},
        {car_material_engine_input, "Engine Control: dashboard material power", car_material_power},
        {cockpit_engine_input, "Engine Control: cockpit display power", cockpit_power},
        {display_rpm, "Engine Control: HUD tachometer", filter_tachometer},
        {cockpit_tach_on, "Engine Control: cockpit tachometer running", cockpit_tach},
        {cockpit_tach_off, "Engine Control: cockpit tachometer parked", cockpit_tach},
        {cockpit_fuel_on, "Engine Control: cockpit fuel running", cockpit_fuel},
        {cockpit_fuel_off, "Engine Control: cockpit fuel parked", cockpit_fuel},
    };
    FH2Hook* hooks[1 + sizeof instructions / sizeof *instructions]{};
    hooks[0] = platform->hook_function(owner, "Engine Control: drivetrain torque",
                                       reinterpret_cast<void*>(base + engine_torque),
                                       reinterpret_cast<void*>(filter_torque), &original_torque);
    unsigned count = 1;
    for (const auto& instruction : instructions) {
        hooks[count++] = platform->hook_instruction(owner, instruction.name,
            reinterpret_cast<void*>(base + instruction.address), instruction.callback, nullptr);
    }
    for (const auto* hook : hooks) {
        if (!hook) return false;
    }
    unsigned enabled = 0;
    while (enabled < count && platform->enable_hooks(owner, hooks[enabled])) {
        ++enabled;
    }
    if (enabled < count) {
        while (enabled > 0) platform->disable_hooks(owner, hooks[--enabled]);
        return false;
    }
    headlights_available = install_headlights();
    platform->log(owner, headlights_available ? "Ignition-linked headlights available." :
                                                "Ignition-linked headlights unavailable.");
    load_audio_paths(game_base);
    available = true;
    return true;
}

EngineControlIgnition state() {
    CarSample car{};
    if (!available || !sample_local_car(reinterpret_cast<const void*>(base), car)) {
        return ignition_unavailable;
    }
    if (car.car == switched_off_car) return ignition_off;
    return car.presentation_engine ? ignition_on : ignition_off;
}

int telemetry_phase(const CarSample& car) {
    if (!available) return -1;
    if (car.car == switched_off_car) {
        return timing().phase == IgnitionPhase::cranking ? 2 : 0;
    }
    return car.presentation_engine ? 1 : 0;
}

bool in_local_free_roam(const CarSample& car) {
    return available && !platform->playing_online() && free_roam(car);
}

bool steering_unassisted(const void* car) {
    if (!car || car != gauge_car.load()) return false;
    const auto phase = timing().phase;
    return phase == IgnitionPhase::off || phase == IgnitionPhase::cranking;
}

bool engine_running(const CarSample& car) {
    return car.presentation_engine && car.car != switched_off_car;
}

bool driving_with_engine(const CarSample& car) {
    return engine_running(car) && free_roam(car);
}

bool can_toggle() {
    if (!available || platform->playing_online()) return false;
    const auto phase = timing();
    const auto now = GetTickCount64();
    if (phase.phase == IgnitionPhase::cranking ||
        (phase.phase == IgnitionPhase::catching && phase.elapsed(now) < catch_ms)) return false;
    CarSample car{};
    if (!sample_local_car(reinterpret_cast<const void*>(base), car) ||
        !car.presentation_engine || !free_roam(car)) return false;
    if (switched_off_car) {
        return car.car == switched_off_car && car.state == switched_off_physics.load() &&
               phase.can_start(now);
    }
    return std::abs(car.speed) <= stationary_speed;
}

bool set(bool running) {
    CarSample car{};
    if (!available || platform->playing_online() ||
        !sample_local_car(reinterpret_cast<const void*>(base), car) ||
        !free_roam(car)) return false;

    const auto now = GetTickCount64();
    const auto phase = timing();
    if (running) {
        if (!phase.can_start(now) || car.car != switched_off_car ||
            car.state != switched_off_physics.load() || !car.presentation_engine) return false;
        enter_phase(IgnitionPhase::cranking, now);
        starter_cue_end_ms = startup_audio::play(car);
        platform->log(owner, "Ignition cranking; drivetrain torque remains suppressed.");
        return true;
    }

    if (!car.presentation_engine || switched_off_car || std::abs(car.speed) > stationary_speed ||
        (phase.phase == IgnitionPhase::catching && phase.elapsed(now) < catch_ms)) return false;
    switched_off_car = car.car;
    last_context_check = now;
    last_hud.store(now);
    suppressed_torque.store(0);
    idle_requested.store(false);
    throttle_logged = false;
    starter_cue_end_ms = 0;
    parked_fuel.store(read_fuel(car));
    shutdown_rpm.store(car.rpm);
    parked_with_headlights.store(headlights_on(car));
    native_radio::stop(reinterpret_cast<const void*>(base), car.car);
    enter_phase(IgnitionPhase::off, now);
    gauge_car.store(car.car);
    gauge_physics.store(car.state);
    switched_off_physics.store(car.state);
    platform->log(owner, "Ignition stopped; native drivetrain torque suppressed. Restart locked for 1500 ms.");
    if (parked_with_headlights.load()) platform->log(owner, "Headlights turned off for this ignition cycle.");
    return true;
}

bool needs_hud_sample() { return gauge_car.load() != nullptr; }

void observe_hud(const CarSample* sample) {
    if (!sample) return;
    const auto now = GetTickCount64();
    const auto phase = timing();
    if (phase.phase == IgnitionPhase::catching) {
        if (sample->car != gauge_car.load() || sample->state != gauge_physics.load() ||
            phase.elapsed(now) >= catch_ms || platform->playing_online()) {
            clear_gauges();
        }
        return;
    }
    if (!switched_off_car) return;
    if (sample->car != switched_off_car || sample->state != switched_off_physics.load()) {
        clear_lease("Ignition reset after the HUD car changed.");
        return;
    }
    if (!sample->presentation_engine || platform->playing_online() ||
        now - last_hud.load() > hud_timeout_ms) {
        clear_lease("Ignition reset after the native car or driving context changed.");
        return;
    }
    if (now - last_context_check >= 250) {
        last_context_check = now;
        if (!free_roam(*sample)) {
            clear_lease("Ignition reset after leaving local free roam.");
            return;
        }
    }
    last_hud.store(now);
    if (phase.crank_complete(now)) {
        if (!free_roam(*sample)) {
            idle_requested.store(false);
            starter_cue_end_ms = 0;
            enter_phase(IgnitionPhase::off, now);
            platform->log(owner, "Ignition start cancelled; the car must stay in offline free roam.");
            return;
        }
        idle_requested.store(true);
        enter_phase(IgnitionPhase::catching, now);
        switched_off_physics.store(nullptr);
        switched_off_car = nullptr;
        native_radio::restart(reinterpret_cast<const void*>(base), sample->car);
        starter_cue_end_ms = 0;
        char line[128];
        std::snprintf(line, sizeof line, "Ignition started after %llu ms of cranking; drivetrain torque restored.",
                      static_cast<unsigned long long>(phase.elapsed(now)));
        platform->log(owner, line);
        return;
    }
    if (!idle_requested.load() && phase.should_prime_idle(now, starter_cue_end_ms) &&
        free_roam(*sample)) {
        idle_requested.store(true);
        char line[160];
        std::snprintf(line, sizeof line,
                      "Native idle audio requested at %llu ms; starter audible to about %llu ms.",
                      static_cast<unsigned long long>(phase.elapsed(now)),
                      static_cast<unsigned long long>(starter_cue_end_ms));
        platform->log(owner, line);
    }
    if (!throttle_logged && sample->throttle >= 0.2f) {
        throttle_logged = true;
        char line[160];
        std::snprintf(line, sizeof line, "Ignition off throttle check: speed %.2f m/s; torque suppressions %u.",
                      sample->speed, suppressed_torque.load());
        platform->log(owner, line);
    }
}

} // namespace engine_control::native_ignition
