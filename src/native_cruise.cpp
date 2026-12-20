#include "native_cruise.hpp"
#include "adaptive_cruise.hpp"
#include "cruise_control.hpp"
#include "cruise_shortcut.hpp"
#include "fh2mod_pad.h"
#include "native_ignition.hpp"
#include "nitro_compat.hpp"
#include "settings.hpp"
#include "startup_audio.hpp"
#include "vehicle_assists.hpp"
#include "fh2mod_l10n.h"

#include <array>
#include <atomic>
#include <cstdio>
#include <cmath>
#include <cstring>
#include <mutex>
#include <windows.h>

namespace engine_control::native_cruise {
namespace {

constexpr std::uintptr_t car_to_state = 0x4C08;
constexpr std::uintptr_t position_offset = 0x10;
constexpr std::uintptr_t forward_offset = 0x40;
constexpr std::uintptr_t velocity_offset = 0x50;
constexpr std::uintptr_t transmission_offset = 0xE54;
constexpr std::uintptr_t input_copy = 0x12ECA35;
constexpr std::uintptr_t brake_output = 0x12ECEE5;
constexpr std::uintptr_t processed_brake = 0x1534;
constexpr std::uintptr_t steering_input = 0x2FDBBB;
constexpr std::uintptr_t automatic_shift_request[]{0x12F0DB8, 0x12F1590};
constexpr std::uintptr_t automatic_shift_gate = 0x12ECA67;
constexpr std::uintptr_t drive_to_reverse_branch = 0x12ECB51;
constexpr std::uintptr_t reverse_pedal_path = 0x12ECCDD;
constexpr std::uintptr_t weather_call = 0x30071C;
constexpr std::uintptr_t wiper_timing = 0x1984D71;
constexpr std::uintptr_t wiper_start_branch = 0x1984DBE;
constexpr std::uintptr_t wiper_demand_branch = 0x1984DF3;
constexpr std::uintptr_t hazards_input = 0xF5CA58;
constexpr std::uintptr_t brake_light_input = 0xF7EA69;
constexpr std::uintptr_t dynamics_to_state = 0x3A0;
constexpr std::uintptr_t vehicle_speed = 0xE28;
constexpr std::uintptr_t current_gear = 0xE40;
constexpr std::uint64_t sample_timeout = 250;
constexpr float brake_cancel = 0.01f;
constexpr float metric_speed = 3.6f;
constexpr float imperial_speed = 2.2369363f;
constexpr std::uintptr_t unit_table = 0x3661A00;
constexpr std::uint32_t buttons[]{0, FH2_PAD_LTHUMB, FH2_PAD_RTHUMB, FH2_PAD_LB, FH2_PAD_BACK};

const FH2ModApi* platform;
FH2Mod* owner;
const FH2PadInterface* pad;
const void* base;
std::atomic<bool> enabled{};
std::mutex state_mutex;
CruiseControl cruise;
std::uintptr_t local_state{};
const void* local_car{};
std::uint64_t previous_physics{};
std::uint64_t last_sample{};
std::uint64_t last_context_check{};
bool context_valid{};
bool brake_held{};
bool local_automatic{};
bool assistance_context{};
bool local_engine_running{};
int local_model_year{};
bool model_year_checked{};
EmergencySignal emergency;
EmergencyLights emergency_lights{};
float service_brake{};
std::uint64_t brake_sample{};
float steering_position{};
std::uint64_t last_steering{};
bool launch_armed{};
bool launch_notified{};
float launch_rpm{};
float launch_idle{};
float launch_limit{};
bool wiper_hook_installed{};
bool local_has_wipers{};
bool selector_available{};
bool selector_active{};
bool shift_up_held{};
bool shift_down_held{};
int selected_direction{1}; // 0 Reverse, 9 Neutral, 1 Drive
float raw_accelerator{};
float raw_brake{};
Wipers wiper_mode{Wipers::automatic};
using WeatherUpdate = bool (*)(void*, float, void*);
WeatherUpdate update_weather{};
thread_local Wipers native_wiper_request{Wipers::automatic};
bool reset_shortcut_after_brake{};
unsigned previous_binding{};
bool previous_shared_lb{};
CruiseShortcut shortcut;
std::atomic<bool> imperial{};
std::atomic<bool> adaptive_enabled{};
bool traffic_available{};
struct TrafficSample {
    std::uintptr_t car{};
    std::uintptr_t state{};
    std::uint64_t time{};
    CruisePose pose{};
};
std::array<TrafficSample, 96> traffic;
std::uintptr_t lead_car{};
bool holding_stop{};
bool hold_needs_resume{};
float adaptive_brake{};
std::uint64_t last_adaptive_brake{};
std::uint64_t last_follow_report{};
std::uint64_t last_roster{};
unsigned sampled_drivatars{};
unsigned sampled_traffic{};
unsigned invalid_poses{};
struct BrakeCommand {
    std::uintptr_t dynamics{};
    float value{};
};
thread_local BrakeCommand pending_brake;

// Apply service brake after the gearbox has interpreted the driver's pedals.
// Injecting a pedal press before that point can select reverse at a stop.
bool selected_car(std::uintptr_t dynamics) {
    return selector_active && local_automatic && dynamics + dynamics_to_state == local_state &&
        GetTickCount64() - last_sample <= sample_timeout;
}

void request_selected_gear(FH2Context* context, void*) {
    std::unique_lock lock(state_mutex, std::try_to_lock);
    if (!lock || !selected_car(context->rbx)) return;
    auto* dynamics = reinterpret_cast<std::uint8_t*>(context->rbx);
    const auto target_gear = dynamics[current_gear + 1];
    if (selected_direction == 1 && target_gear > 0 && target_gear < 9) return;
    dynamics[0x1548] = static_cast<std::uint8_t>(selected_direction);
}

void block_automatic_reverse(FH2Context* context, void*) {
    std::unique_lock lock(state_mutex, std::try_to_lock);
    if (!lock || !selected_car(context->rbx)) return;
    // The automatic reverse timer is about to advance. With neither its
    // instant-shift flag nor elapsed time set, the native path keeps Drive.
    context->rcx &= ~std::uint64_t{0xFF};
    float elapsed;
    std::memcpy(&elapsed, &context->xmm[10].u32[0], sizeof elapsed);
    *reinterpret_cast<float*>(context->rbx + 0xE48) = -elapsed;
}

void keep_neutral(FH2Context* context, void*) {
    std::unique_lock lock(state_mutex, std::try_to_lock);
    if (!lock || context->rbx + dynamics_to_state != local_state ||
        GetTickCount64() - last_sample > sample_timeout) return;
    const auto* dynamics = reinterpret_cast<const std::uint8_t*>(context->rbx);
    const auto gear = dynamics[current_gear];
    const auto target = dynamics[current_gear + 1];
    const bool automatic_neutral = selected_car(context->rbx) && selected_direction == 9;
    const bool manual_neutral = !local_automatic && assistance_context &&
        settings::vehicle_option(settings::VehicleOption::neutral) &&
        (target == 9 || dynamics[0x1548] == 9);
    if (automatic_neutral || (selected_car(context->rbx) && gear == 9) || manual_neutral)
        context->rflags |= 1u << 6;
}

void block_reverse_pedal_shift(FH2Context* context, void*) {
    std::unique_lock lock(state_mutex, std::try_to_lock);
    if (!lock || !selected_car(context->rbx)) return;
    context->xmm[8].u32[0] = 0;
    context->xmm[5].u32[0] = 0;
}

unsigned shift_buttons() {
    const auto game = reinterpret_cast<std::uintptr_t>(base);
    __try {
        const auto all = *reinterpret_cast<const std::uintptr_t*>(game + 0x365D7C8);
        const auto input = all ? *reinterpret_cast<void* const*>(all + 0xAB28) : nullptr;
        if (!input) return 0;
        const auto digital = reinterpret_cast<float (*)(void*, int, int)>(game + 0x106E3E0);
        return (digital(input, 0, 4) > 0.5f ? 1u : 0u) |
               (digital(input, 0, 5) > 0.5f ? 2u : 0u);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

void brake_after_transmission(FH2Context* context, void*) {
    const auto command = pending_brake;
    pending_brake = {};
    auto& brake = *reinterpret_cast<float*>(context->rbx + processed_brake);
    if (command.dynamics && command.dynamics == context->rbx) brake = std::max(brake, command.value);
    std::unique_lock lock(state_mutex, std::try_to_lock);
    if (!lock || context->rbx + dynamics_to_state != local_state) return;
    if (selected_car(context->rbx) && selected_direction != 1) {
        auto* dynamics = reinterpret_cast<std::uint8_t*>(context->rbx);
        auto& throttle = *reinterpret_cast<float*>(dynamics + 0x1530);
        const bool valid_reverse = selected_direction == 0 && dynamics[current_gear] == 0;
        throttle = selected_direction == 9 || valid_reverse ? raw_accelerator : 0.0f;
        brake = std::max(brake, raw_brake);
    }
    service_brake = brake;
    brake_sample = GetTickCount64();
}

template<typename T>
T read(std::uintptr_t address, std::uintptr_t offset) {
    return *reinterpret_cast<const T*>(address + offset);
}

bool read_pose(std::uintptr_t state, CruisePose& pose) {
    if (!state) return false;
    __try {
        const auto dynamics = state - dynamics_to_state;
        pose.position = read<CruiseVector>(dynamics, position_offset);
        pose.forward = read<CruiseVector>(dynamics, forward_offset);
        const auto length = pose.forward.dot(pose.forward);
        if (!std::isfinite(pose.position.dot(pose.position)) || !(length > 0.8f && length < 1.2f)) return false;
        pose.forward = pose.forward * (1.0f / std::sqrt(length));
        pose.speed = read<CruiseVector>(dynamics, velocity_offset).dot(pose.forward);
        return std::isfinite(pose.speed) && std::abs(pose.speed) < 150.0f;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

std::uintptr_t read_car_state(std::uintptr_t car) {
    __try {
        return read<std::uintptr_t>(car, car_to_state);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

void observe_roster_car(const void* entity, int kind, void* user) {
    if (kind != 1 && kind != 2) return;
    const auto now = *static_cast<const std::uint64_t*>(user);
    const auto car = reinterpret_cast<std::uintptr_t>(entity);
    const auto state = read_car_state(car);
    CruisePose pose{};
    if (!read_pose(state, pose)) {
        ++invalid_poses;
        return;
    }
    auto slot = std::find_if(traffic.begin(), traffic.end(), [car](auto& sample) { return sample.car == car; });
    if (slot == traffic.end()) {
        slot = std::find_if(traffic.begin(), traffic.end(),
                            [now](auto& sample) { return !sample.car || now - sample.time > sample_timeout; });
    }
    if (slot != traffic.end()) {
        *slot = {car, state, now, pose};
        if (kind == 1) ++sampled_drivatars;
        else ++sampled_traffic;
    }
}

void brake_lights(FH2Context* context, void*) {
    std::unique_lock lock(state_mutex, std::try_to_lock);
    if (!lock || context->rbx != reinterpret_cast<std::uintptr_t>(local_car)) return;
    const auto now = GetTickCount64();
    float signal;
    std::memcpy(&signal, &context->xmm[7].u32[0], sizeof signal);
    if (last_adaptive_brake && now - last_adaptive_brake <= 125) signal = std::max(signal, adaptive_brake);
    if (emergency_lights.flashing && now - last_sample <= sample_timeout) {
        signal = (now / 105) % 2 == 0 ? 1.0f : 0.0f;
    }
    std::memcpy(&context->xmm[7].u32[0], &signal, sizeof signal);
}

void automatic_hazards(FH2Context* context, void*) {
    std::unique_lock lock(state_mutex, std::try_to_lock);
    if (!lock || !emergency_lights.hazards || context->rdi != reinterpret_cast<std::uintptr_t>(local_car) ||
        GetTickCount64() - last_sample > sample_timeout) return;
    // Merge with the renderer's native hazard input without owning the stalk.
    context->rax |= 1;
}

void steering(FH2Context* context, void*) {
    const auto game = reinterpret_cast<std::uintptr_t>(base);
    const auto inputs = read<std::uintptr_t>(game, 0x365D7C8);
    if (!inputs || read<std::uintptr_t>(inputs, 0xAB28) != context->rdi) return;
    std::unique_lock lock(state_mutex, std::try_to_lock);
    if (!lock || !local_car) return;
    float input;
    std::memcpy(&input, &context->xmm[0].u32[0], sizeof input);
    if (!std::isfinite(input)) return;
    const auto now = GetTickCount64();
    const auto dt = static_cast<float>(std::min(now - last_steering, std::uint64_t{40})) * 0.001f;
    last_steering = now;
    if (native_ignition::steering_unassisted(local_car) &&
        now - last_sample <= sample_timeout &&
        settings::vehicle_option(settings::VehicleOption::steering_memory)) {
        steering_position = unassisted_steering(steering_position, input, dt);
        std::memcpy(&context->xmm[0].u32[0], &steering_position, sizeof steering_position);
    } else {
        steering_position = input;
    }
}

bool player_weather(void* weather, float dt, void* output) {
    {
        std::unique_lock lock(state_mutex, std::try_to_lock);
        native_wiper_request = lock && local_has_wipers && GetTickCount64() - last_sample <= sample_timeout ?
            wiper_mode : Wipers::automatic;
    }
    const auto result = update_weather(weather, dt, output);
    native_wiper_request = Wipers::automatic;
    return result;
}

void native_wipe_timing(FH2Context* context, void*) {
    if (native_wiper_request != Wipers::low && native_wiper_request != Wipers::high) return;
    const bool high = native_wiper_request == Wipers::high;
    // An active sweep retains its existing start and end times.
    const float duration = high ? 0.55f : 0.90f;
    const float pause = high ? 0.12f : 0.65f;
    std::memcpy(&context->xmm[13].u32[0], &duration, sizeof duration);
    std::memcpy(&context->xmm[12].u32[0], &pause, sizeof pause);
}

void request_manual_sweep(FH2Context* context, void*) {
    // Take the native start branch without changing the weather intensity
    // that the game copies into the windscreen effect state.
    if (native_wiper_request == Wipers::low || native_wiper_request == Wipers::high)
        context->rflags &= ~std::uint64_t{(1u << 6) | 1u};
}

void inhibit_next_wipe(FH2Context* context, void*) {
    // The branch skips starting a sweep. Native completion, audio and
    // windscreen clearing still run on the sweep that was already in flight.
    if (native_wiper_request == Wipers::off) context->rflags &= ~(1u << 6);
}

void reset_following() {
    lead_car = 0;
    holding_stop = false;
    hold_needs_resume = false;
    adaptive_brake = 0.0f;
    last_adaptive_brake = 0;
}

bool cancel() {
    reset_following();
    return cruise.cancel();
}

void log_lead(const char* message, const LeadVehicle& lead) {
    char text[120];
    std::snprintf(text, sizeof text, "%s (gap %.1f m, lead %.1f km/h).", message, lead.gap, lead.speed * metric_speed);
    platform->log(owner, text);
}

// Called under state_mutex; only return an actuator demand for the local car.
std::optional<AdaptiveDemand> follow(std::uintptr_t state, std::uint64_t now, float speed) {
    CruisePose ego{};
    if (!read_pose(state, ego) || ego.speed < -0.5f) return {};
    std::optional<LeadVehicle> closest;
    std::optional<LeadVehicle> tracked;
    std::uintptr_t closest_car{};
    bool previous_fresh = false;
    unsigned fresh_count{};
    for (const auto& candidate : traffic) {
        if (!candidate.car || candidate.state == state || now - candidate.time > sample_timeout) continue;
        ++fresh_count;
        previous_fresh = previous_fresh || candidate.car == lead_car;
        const auto lead = lead_in_path(ego, candidate.pose, candidate.car == lead_car);
        if (!lead || lead->speed < -0.5f) continue;
        if (candidate.car == lead_car) tracked = lead;
        if (closest && lead->gap >= closest->gap) continue;
        closest = lead;
        closest_car = candidate.car;
    }
    if (tracked && closest && tracked->gap - closest->gap < 2.5f) {
        closest = tracked;
        closest_car = lead_car;
    }
    if (now - last_follow_report >= 2500) {
        char text[144];
        std::snprintf(text, sizeof text,
            "Adaptive cruise sample: %u fresh vehicles, %u Drivatar and %u traffic updates, %u invalid poses, lead %s.",
            fresh_count, sampled_drivatars, sampled_traffic, invalid_poses, closest ? "in path" : "none");
        platform->log(owner, text);
        last_follow_report = now;
        sampled_drivatars = 0;
        sampled_traffic = 0;
        invalid_poses = 0;
    }
    if (holding_stop && (!closest || !previous_fresh || closest_car != lead_car)) hold_needs_resume = true;
    if (hold_needs_resume) return AdaptiveDemand{0.0f, 0.35f};
    if (!closest && lead_car && !previous_fresh) return {};
    if (closest_car != lead_car && closest) log_lead("Adaptive cruise acquired a lead vehicle", *closest);
    lead_car = closest_car;
    if (!closest) return AdaptiveDemand{*cruise.target(), 0.0f};

    const auto demand = adaptive_demand(*cruise.target(), speed,
        static_cast<float>(settings::following_distance()), *closest);
    if (speed < 0.25f && demand.speed == 0.0f && !holding_stop) {
        holding_stop = true;
        log_lead("Adaptive cruise holding at a stop", *closest);
    }
    if (holding_stop && (closest->speed < 0.65f || demand.speed < 0.65f)) {
        return AdaptiveDemand{0.0f, 0.35f};
    }
    if (holding_stop) log_lead("Adaptive cruise resuming after stop", *closest);
    holding_stop = false;
    return demand;
}

void observe_units(const void* hud) {
    // Match the native digital speedometer's conversion descriptor.
    __try {
        const auto widget = *reinterpret_cast<const std::uintptr_t*>(
            reinterpret_cast<std::uintptr_t>(hud) + 0xE0);
        if (!widget) return;
        const auto descriptor = *reinterpret_cast<const std::uintptr_t*>(widget + 0x158);
        if (!descriptor) return;
        const int index = *reinterpret_cast<const int*>(descriptor + 4);
        if (index < 0 || index >= 64) return;
        const auto entry = reinterpret_cast<std::uintptr_t>(base) + unit_table + index * 40;
        if (*reinterpret_cast<const std::uintptr_t*>(entry + 0x18)) return;
        const auto factor = *reinterpret_cast<const double*>(entry + 0x10);
        if (std::abs(factor - imperial_speed) < 0.001) imperial.store(true);
        else if (std::abs(factor - metric_speed) < 0.001) imperial.store(false);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return;
    }
}

bool can_engage(CarSample& sample) {
    return available() && !platform->playing_online() &&
           sample_local_car(base, sample) && native_ignition::driving_with_engine(sample);
}

enum class CruiseAction { toggle, resume, set_current };

bool adaptive_engaged_for_transmission() {
    return adaptive_enabled.load() && traffic_available && local_automatic;
}

void apply_action(CruiseAction action) {
    CarSample sample{};
    const auto allowed = can_engage(sample);
    const auto now = GetTickCount64();
    std::lock_guard lock(state_mutex);
    if (action == CruiseAction::toggle && cancel()) return;
    if (!allowed || brake_held || last_sample == 0 || now - last_sample > sample_timeout ||
        local_state != reinterpret_cast<std::uintptr_t>(sample.state) || local_car != sample.car) return;
    const bool use_adaptive = adaptive_engaged_for_transmission();
    if (use_adaptive && hold_needs_resume && action == CruiseAction::resume) {
        // At a stop, resume only when the former lead can be observed again.
        const auto result = follow(local_state, now, sample.speed);
        if (result && std::any_of(traffic.begin(), traffic.end(), [now](const auto& candidate) {
            return candidate.car == lead_car && now - candidate.time <= sample_timeout;
        })) hold_needs_resume = false;
        return;
    }
    if (cruise.engage(sample.speed, action == CruiseAction::resume)) {
        if (use_adaptive) platform->log(owner, "Adaptive cruise engaged.");
        last_follow_report = 0;
        previous_physics = now;
        last_context_check = now;
        context_valid = true;
    }
}

void input(FH2Context* context, void*) {
    pending_brake = {};
    const auto state = context->rcx + dynamics_to_state;
    const auto now = GetTickCount64();
    std::unique_lock lock(state_mutex, std::try_to_lock);
    if (!lock || state != local_state) return;

    float brake;
    std::memcpy(&brake, &context->xmm[0].u32[1], sizeof brake);
    brake_held = !std::isfinite(brake) || brake > brake_cancel;
    const auto transmission = read<int>(context->rcx, transmission_offset);
    if (local_automatic && transmission != 0) reset_following();
    local_automatic = transmission == 0;
    const bool use_adaptive = adaptive_engaged_for_transmission();
    float clutch;
    std::memcpy(&clutch, &context->xmm[1].u32[0], sizeof clutch);
    float accelerator;
    std::memcpy(&accelerator, &context->xmm[0].u32[0], sizeof accelerator);
    raw_accelerator = std::isfinite(accelerator) ? accelerator : 0.0f;
    raw_brake = std::isfinite(brake) ? brake : 0.0f;
    const auto gear = read<std::uint8_t>(context->rcx, current_gear);
    const auto speed = read<float>(state, vehicle_speed);

    if (!local_automatic && selector_available && assistance_context &&
        now - last_sample <= sample_timeout && settings::vehicle_option(settings::VehicleOption::neutral)) {
        const auto target_gear = read<std::uint8_t>(context->rcx, current_gear + 1);
        const bool up = (context->r8 & 0xFF) != 0;
        const bool down = (context->rdx & 0xFF) != 0;
        if (up != down && ((target_gear == 0 && up) || (target_gear == 1 && down))) {
            // Replace only the Reverse ? first transition. Native shift flags
            // still handle all forward shifts and exits from Neutral.
            context->rax = (context->rax & ~std::uint64_t{0xFF}) | 9;
            context->r8 &= ~std::uint64_t{0xFF};
            context->rdx &= ~std::uint64_t{0xFF};
        } else if (target_gear == 9 && down && std::abs(speed) >= 0.6f) {
            context->rdx &= ~std::uint64_t{0xFF};
        }
    }

    const bool launch_clutch_ready = transmission != 2 || clutch >= 0.8f;
    const bool launch_active = launch_clutch_ready && assistance_context && local_engine_running &&
        !(use_adaptive && cruise.target()) &&
        now - last_sample <= sample_timeout && gear == 1 && std::abs(speed) < 0.45f &&
        (!selector_active || selected_direction == 1) && launch_idle > 0.0f && brake >= 0.60f && accelerator >= 0.70f &&
        settings::vehicle_option(settings::VehicleOption::launch_control);
    launch_armed = launch_active;
    if (launch_active) {
        const auto target = launch_target(launch_idle, launch_limit);
        const auto throttle = target > 0.0f ? std::clamp((target - launch_rpm) / 650.0f, 0.0f, accelerator) : accelerator;
        std::memcpy(&context->xmm[0].u32[0], &throttle, sizeof throttle);
    }
    if (brake_held) {
        reset_shortcut_after_brake = true;
        cancel();
        return;
    }
    if (!cruise.target()) return;
    if (!std::isfinite(accelerator) || !std::isfinite(speed) ||
        gear == 0 || gear >= 9 || (selector_active && selected_direction != 1) || (!use_adaptive && speed < CruiseControl::minimum_speed) ||
        !context_valid || now - last_sample > sample_timeout || platform->playing_online()) {
        cancel();
        return;
    }
    const auto dt = static_cast<float>(std::min(now - previous_physics, std::uint64_t{50})) * 0.001f;
    previous_physics = now;
    if (use_adaptive) {
        // The driver can accelerate through an adaptive slowdown. Return the
        // untouched pedal input and keep the set speed for when they let go.
        if (accelerator > 0.05f) {
            reset_following();
            cruise.stop_throttle();
            return;
        }
        const auto demand = follow(state, now, speed);
        if (!demand) {
            cancel();
            return;
        }
        adaptive_brake = ramp_adaptive_brake(adaptive_brake, *demand, dt);
        last_adaptive_brake = adaptive_brake > 0.02f ? now : 0;
        if (adaptive_brake > 0.0f) {
            const float zero = 0.0f;
            cruise.stop_throttle();
            std::memcpy(&context->xmm[0].u32[0], &zero, sizeof zero);
            pending_brake = {context->rcx, adaptive_brake};
            return;
        }
        const auto throttle = std::max(accelerator, cruise.throttle(speed, dt, demand->speed));
        std::memcpy(&context->xmm[0].u32[0], &throttle, sizeof throttle);
        return;
    }
    const auto throttle = std::max(accelerator, cruise.throttle(speed, dt));
    std::memcpy(&context->xmm[0].u32[0], &throttle, sizeof throttle);
}

} // namespace

bool install(const FH2ModApi* api, FH2Mod* mod, void* game_base) {
    constexpr std::uint8_t signature[]{0xC5, 0xF8, 0x11, 0x81, 0x30, 0x15, 0, 0};
    auto* site = static_cast<std::uint8_t*>(game_base) + input_copy;
    if (std::memcmp(site, signature, sizeof signature) != 0) return false;
    platform = api;
    owner = mod;
    base = game_base;
    const auto* pad_api = static_cast<const FH2PadInterface*>(api->get_interface(FH2_PAD_INTERFACE, 1));
    if (pad_api && pad_api->size >= sizeof(*pad_api)) pad = pad_api;
    auto* hook = api->hook_instruction(mod, "Engine Control: cruise throttle and brake", site, input, nullptr);
    if (!hook || !api->enable_hooks(mod, hook)) return false;
    constexpr std::uint8_t brake_signature[]{0x80, 0xBB, 0x6C, 0x11, 0, 0, 0};
    auto* brake_site = static_cast<std::uint8_t*>(game_base) + brake_output;
    FH2Hook* brake_hook = nullptr;
    if (std::memcmp(brake_site, brake_signature, sizeof brake_signature) == 0) {
        brake_hook = api->hook_instruction(mod, "Engine Control: adaptive service brake",
                                           brake_site, brake_after_transmission, nullptr);
    }
    traffic_available = brake_hook && api->enable_hooks(mod, brake_hook);
    api->log(mod, traffic_available ? "Adaptive cruise roster sampling and service brake available." :
                                     "Adaptive cruise service-brake hook unavailable.");
    constexpr std::uint8_t light_signature[]{0xC5, 0xFA, 0x11, 0xBB, 0xA8, 0x51, 0, 0};
    auto* light_site = static_cast<std::uint8_t*>(game_base) + brake_light_input;
    if (traffic_available && std::memcmp(light_site, light_signature, sizeof light_signature) == 0) {
        auto* light_hook = api->hook_instruction(mod, "Engine Control: adaptive brake lamps",
                                                 light_site, brake_lights, nullptr);
        if (light_hook) api->enable_hooks(mod, light_hook);
    }
    constexpr std::uint8_t steer_signature[]{0xC5, 0xFA, 0x11, 0x44, 0x24, 0x28};
    constexpr std::uint8_t hazards_signature[]{0x84, 0xC0, 0x74, 0x06, 0xC5, 0xF8, 0x28, 0xC2};
    for (const auto& assist : {std::pair{steering_input, steering}, std::pair{hazards_input, automatic_hazards}}) {
        auto* site = static_cast<std::uint8_t*>(game_base) + assist.first;
        const bool steer = assist.first == steering_input;
        if (std::memcmp(site, steer ? steer_signature : hazards_signature,
                        steer ? sizeof steer_signature : sizeof hazards_signature) != 0) continue;
        auto* h = api->hook_instruction(mod, steer ? "Engine Control: steering memory" :
            "Engine Control: emergency hazards", site, assist.second, nullptr);
        if (h) api->enable_hooks(mod, h);
    }
    const auto attach_wiper = [api, mod, game_base](std::uintptr_t rva, const char* name, FH2InstructionFn callback) {
        return api->hook_instruction(mod, name, static_cast<std::uint8_t*>(game_base) + rva, callback, nullptr);
    };
    auto* weather = api->hook_call(mod, "Engine Control: player weather update",
        static_cast<std::uint8_t*>(game_base) + weather_call, reinterpret_cast<void*>(&player_weather),
        reinterpret_cast<void**>(&update_weather));
    auto* timing = attach_wiper(wiper_timing, "Engine Control: native wiper timing", native_wipe_timing);
    auto* gate = attach_wiper(wiper_start_branch, "Engine Control: native wiper start", inhibit_next_wipe);
    auto* demand = attach_wiper(wiper_demand_branch, "Engine Control: manual wiper demand", request_manual_sweep);
    wiper_hook_installed = weather && timing && gate && demand && api->enable_hooks(mod, timing) &&
        api->enable_hooks(mod, gate) && api->enable_hooks(mod, demand) && api->enable_hooks(mod, weather);
    constexpr std::uint8_t gear_signature[]{0x0F, 0xB6, 0x8B, 0x48, 0x15, 0, 0};
    constexpr std::uint8_t reverse_signature[]{0xC5, 0xAA, 0x58, 0x83, 0x48, 0x0E, 0, 0};
    constexpr std::uint8_t neutral_gate_signature[]{0x0F, 0x84, 0x86, 0x03, 0, 0};
    constexpr std::uint8_t reverse_pedal_signature[]{0xC5, 0x78, 0x2F, 0xC7, 0x76, 0x37};
    struct SelectorHook { std::uintptr_t site; const std::uint8_t* bytes; std::size_t size; FH2InstructionFn callback; };
    const SelectorHook selector_hooks[]{
        {automatic_shift_request[0], gear_signature, sizeof gear_signature, request_selected_gear},
        {automatic_shift_request[1], gear_signature, sizeof gear_signature, request_selected_gear},
        {automatic_shift_gate, neutral_gate_signature, sizeof neutral_gate_signature, keep_neutral},
        {drive_to_reverse_branch, reverse_signature, sizeof reverse_signature, block_automatic_reverse},
        {reverse_pedal_path, reverse_pedal_signature, sizeof reverse_pedal_signature, block_reverse_pedal_shift},
    };
    selector_available = true;
    for (const auto& entry : selector_hooks) {
        auto* site = static_cast<std::uint8_t*>(game_base) + entry.site;
        if (std::memcmp(site, entry.bytes, entry.size) != 0) { selector_available = false; break; }
        auto* h = api->hook_instruction(mod, "Engine Control: automatic direction selector", site, entry.callback, nullptr);
        if (!h || !api->enable_hooks(mod, h)) { selector_available = false; break; }
    }
    enabled.store(true);
    return true;
}

bool available() { return enabled.load(); }

void observe(const CarSample* sample, const void* hud) {
    if (!available()) return;
    if (sample && hud) observe_units(hud);
    auto now = GetTickCount64();
    const auto state = sample ? reinterpret_cast<std::uintptr_t>(sample->state) : 0;
    const bool running = sample && native_ignition::engine_running(*sample);
    bool check_context;
    bool notify_launch = false;
    const bool assists = settings::vehicle_option(settings::VehicleOption::emergency_signal) ||
        settings::vehicle_option(settings::VehicleOption::steering_memory) ||
        settings::vehicle_option(settings::VehicleOption::launch_control) ||
        settings::vehicle_option(settings::VehicleOption::manual_reverse) ||
        settings::vehicle_option(settings::VehicleOption::neutral);
    const bool capable = assists && sample && native_ignition::in_local_free_roam(*sample);
    bool reset_shortcut = !running;
    {
        std::lock_guard lock(state_mutex);
        if (!sample || local_car != sample->car || local_state != state || now - last_sample > sample_timeout) {
            cancel();
            context_valid = false;
            reset_shortcut = true;
            brake_held = false;
            local_automatic = false;
            local_model_year = 0;
            model_year_checked = false;
            emergency = {};
            emergency_lights = {};
            service_brake = 0.0f;
            brake_sample = 0;
            steering_position = 0.0f;
            last_steering = 0;
            launch_armed = false;
            launch_idle = 0.0f;
            launch_notified = false;
            wiper_mode = Wipers::automatic;
            local_has_wipers = false;
            selector_active = false;
            shift_up_held = false;
            shift_down_held = false;
            traffic.fill({});
        }
        reset_shortcut = reset_shortcut || brake_held || reset_shortcut_after_brake;
        reset_shortcut_after_brake = false;
        local_state = state;
        local_car = sample ? sample->car : nullptr;
        local_has_wipers = wiper_hook_installed && sample && !platform->playing_online() &&
            read<std::uint8_t>(reinterpret_cast<std::uintptr_t>(sample->car), 0x51A0) != 0;
        last_sample = now;
        assistance_context = capable;
        local_engine_running = running;
        const auto manual_reverse = settings::vehicle_option(settings::VehicleOption::manual_reverse);
        const auto neutral = settings::vehicle_option(settings::VehicleOption::neutral);
        const auto use_selector = selector_available && capable && local_automatic && (manual_reverse || neutral);
        if (use_selector) {
            const auto dynamics = state - dynamics_to_state;
            const auto gear = read<std::uint8_t>(dynamics, current_gear);
            const auto actual = gear == 0 ? 0 : gear == 9 ? 9 : 1;
            const auto held = shift_buttons();
            const auto up = (held & 1u) != 0;
            const auto down = (held & 2u) != 0;
            const auto previous = selector_active ? selected_direction : actual;
            selected_direction = previous;
            if (std::abs(sample->speed) < 0.6f && up != down) {
                if (up && !shift_up_held && previous != 1)
                    selected_direction = previous == 0 && neutral ? 9 : 1;
                if (down && !shift_down_held && previous != 0)
                    selected_direction = previous == 1 && neutral ? 9 : 0;
                if (selected_direction != previous) cancel();
            }
            shift_up_held = up;
            shift_down_held = down;
            selector_active = manual_reverse || selected_direction == 9 || selected_direction != actual;
        } else {
            selector_active = false;
            shift_up_held = false;
            shift_down_held = false;
        }
        if (!running) cancel();
        if (sample && capable) {
            const auto cutoff = settings::emergency_cutoff_year();
            const auto signal_enabled = settings::vehicle_option(settings::VehicleOption::emergency_signal);
            if (signal_enabled && cutoff && !model_year_checked) {
                local_model_year = startup_audio::model_year(*sample);
                model_year_checked = true;
                char log[128];
                std::snprintf(log, sizeof log, "Emergency Stop Signal: model year %d, cutoff %u (%s).",
                    local_model_year, cutoff, local_model_year > static_cast<int>(cutoff) ? "eligible" : "excluded");
                platform->log(owner, log);
            }
            const auto eligible = signal_enabled && (!cutoff || local_model_year > static_cast<int>(cutoff));
            const auto applied_brake = std::max(sample->brake, now - brake_sample <= 125 ? service_brake : 0.0f);
            const auto previous_lights = emergency_lights;
            emergency_lights = emergency.update(now, sample->speed, applied_brake, eligible,
                settings::vehicle_option(settings::VehicleOption::emergency_hazards) != 0);
            if (emergency_lights.flashing && !previous_lights.flashing)
                platform->log(owner, "Emergency Stop Signal activated.");
            if (emergency_lights.hazards && !previous_lights.hazards)
                platform->log(owner, "Emergency stop hazards activated.");
            launch_rpm = sample->rpm;
            launch_limit = std::min(sample->limiter, sample->redline);
            if (!launch_idle && running) launch_idle = 850.0f;
        } else {
            emergency = {};
            emergency_lights = {};
        }
        notify_launch = launch_armed && !launch_notified;
        launch_notified = launch_armed;
        if (running && adaptive_engaged_for_transmission() && now - last_roster >= 50) {
            last_roster = now;
            visit_player_car_roster(base, observe_roster_car, &now);
        }
        check_context = running && cruise.target() && now - last_context_check >= 100;
    }
    if (notify_launch && settings::vehicle_option(settings::VehicleOption::launch_notification) &&
        FH2_L10N_HAS(platform, show_toast)) {
        FH2Toast toast{};
        toast.size = sizeof toast;
        toast.key = "launch_armed";
        toast.title = fh2_tr(platform, owner, nullptr, "Launch Control");
        toast.subtitle = fh2_tr(platform, owner, nullptr, "Release the brake to launch");
        toast.expire_s = 2;
        platform->show_toast(owner, &toast);
    }

    if (check_context) {
        const auto valid = native_ignition::driving_with_engine(*sample);
        std::lock_guard lock(state_mutex);
        last_context_check = now;
        context_valid = valid;
        if (!valid) cancel();
    }

    const auto binding = settings::cruise_shortcut();
    const bool shared_lb = nitro_compat::shared_binding(now);
    if (shared_lb != previous_shared_lb) {
        reset_shortcut = true;
        previous_shared_lb = shared_lb;
    }
    if (shared_lb) {
        const auto action = nitro_compat::consume(reset_shortcut || binding != previous_binding);
        previous_binding = binding;
        switch (action) {
        case CruisePress::double_press:
            apply_action(CruiseAction::set_current);
            break;
        case CruisePress::single:
            if (active() || !can_resume()) toggle();
            else resume();
            break;
        case CruisePress::none:
            break;
        }
        return;
    }
    std::uint32_t held{};
    if (!running || !pad || binding == 0 || !pad->buttons(&held)) {
        shortcut.reset();
        previous_binding = binding;
        return;
    }
    const bool pressed = (held & buttons[binding]) != 0;
    if (reset_shortcut || binding != previous_binding) {
        shortcut.reset(pressed);
        previous_binding = binding;
        return;
    }

    switch (shortcut.update(pressed, now)) {
    case CruisePress::double_press:
        apply_action(CruiseAction::set_current);
        break;
    case CruisePress::single:
        if (active() || !can_resume()) toggle();
        else resume();
        break;
    case CruisePress::none:
        break;
    }
}

void read_telemetry(const void* car, engine_telemetry::Snapshot& snapshot) {
    std::lock_guard lock(state_mutex);
    snapshot.cruiseAvailable = enabled.load();
    if (car != local_car || GetTickCount64() - last_sample > sample_timeout) return;
    if (local_has_wipers) snapshot.wipers = static_cast<int>(wiper_mode);
    if (!enabled.load()) return;
    const auto target = cruise.target();
    const bool adaptive_active = local_automatic && adaptive_enabled.load();
    snapshot.cruiseActive = target.has_value() && !(adaptive_active && raw_accelerator > 0.05f);
    snapshot.adaptiveCruise = adaptive_enabled.load();
    snapshot.cruiseOverride = target.has_value() && adaptive_active && raw_accelerator > 0.05f;
    snapshot.cruiseTarget = target.value_or(-1.0f);
    if (selector_active) snapshot.selector = selected_direction;
    snapshot.launchArmed = launch_armed;
    snapshot.emergencyBraking = emergency_lights.flashing;
    snapshot.emergencyHazards = emergency_lights.hazards;
}

bool wipers_available() {
    std::lock_guard lock(state_mutex);
    return local_has_wipers;
}

Wipers wipers() {
    std::lock_guard lock(state_mutex);
    return wiper_mode;
}

void cycle_wipers() {
    std::lock_guard lock(state_mutex);
    if (!local_has_wipers) return;
    wiper_mode = static_cast<Wipers>((static_cast<unsigned>(wiper_mode) + 1) % 4);
}

bool adaptive_available() { return traffic_available && !platform->playing_online(); }

bool adaptive() { return adaptive_enabled.load(); }

void toggle_adaptive() {
    if (!adaptive_available()) return;
    std::lock_guard lock(state_mutex);
    reset_following();
    traffic.fill({});
    last_roster = 0;
    const bool next = !adaptive_enabled.load();
    adaptive_enabled.store(next);
    platform->log(owner, next ? "Adaptive cruise mode enabled." : "Adaptive cruise mode disabled.");
}

bool active() {
    std::lock_guard lock(state_mutex);
    return cruise.target().has_value();
}

bool can_resume() {
    std::lock_guard lock(state_mutex);
    return hold_needs_resume || cruise.can_resume();
}

int target_speed() {
    std::lock_guard lock(state_mutex);
    return static_cast<int>(std::lround(cruise.target().value_or(0.0f) * (imperial.load() ? imperial_speed : metric_speed)));
}

const char* speed_units() { return imperial.load() ? "mph" : "km/h"; }

void toggle() { apply_action(CruiseAction::toggle); }
void resume() { apply_action(CruiseAction::resume); }

int speed_step() {
    constexpr int metric_steps[]{2, 5, 10};
    constexpr int imperial_steps[]{1, 3, 5};
    const auto step = settings::cruise_step();
    return imperial.load() ? imperial_steps[step] : metric_steps[step];
}

void adjust(int direction) {
    const auto scale = imperial.load() ? imperial_speed : metric_speed;
    const auto delta = static_cast<float>(direction * speed_step()) / scale;
    std::lock_guard lock(state_mutex);
    cruise.adjust(delta);
}

} // namespace engine_control::native_cruise
