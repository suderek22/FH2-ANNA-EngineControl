#include "native_cruise.hpp"
#include "adaptive_cruise.hpp"
#include "cruise_control.hpp"
#include "cruise_shortcut.hpp"
#include "fh2mod_pad.h"
#include "native_ignition.hpp"
#include "nitro_compat.hpp"
#include "settings.hpp"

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
void brake_after_transmission(FH2Context* context, void*) {
    const auto command = pending_brake;
    pending_brake = {};
    if (!command.dynamics || command.dynamics != context->rbx) return;
    auto& brake = *reinterpret_cast<float*>(context->rbx + processed_brake);
    brake = std::max(brake, command.value);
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

void add_adaptive_brake_light(FH2Context* context, void*) {
    // The car is about to store the presentation brake signal calculated
    // from the native pedal inputs. Keep any input the game already supplied.
    std::unique_lock lock(state_mutex, std::try_to_lock);
    if (!lock || context->rbx != reinterpret_cast<std::uintptr_t>(local_car) ||
        !last_adaptive_brake || GetTickCount64() - last_adaptive_brake > 125) return;
    float signal;
    std::memcpy(&signal, &context->xmm[7].u32[0], sizeof signal);
    const auto lit = std::max(signal, adaptive_brake);
    std::memcpy(&context->xmm[7].u32[0], &lit, sizeof lit);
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

void apply_action(CruiseAction action) {
    CarSample sample{};
    const auto allowed = can_engage(sample);
    const auto now = GetTickCount64();
    std::lock_guard lock(state_mutex);
    if (action == CruiseAction::toggle && cancel()) return;
    if (!allowed || brake_held || last_sample == 0 || now - last_sample > sample_timeout ||
        local_state != reinterpret_cast<std::uintptr_t>(sample.state) || local_car != sample.car) return;
    if (adaptive_enabled.load() && (!traffic_available || !local_automatic)) return;
    if (hold_needs_resume && action == CruiseAction::resume) {
        // At a stop, resume only when the former lead can be observed again.
        const auto result = follow(local_state, now, sample.speed);
        if (result && std::any_of(traffic.begin(), traffic.end(), [now](const auto& candidate) {
            return candidate.car == lead_car && now - candidate.time <= sample_timeout;
        })) hold_needs_resume = false;
        return;
    }
    if (cruise.engage(sample.speed, action == CruiseAction::resume)) {
        if (adaptive_enabled.load()) platform->log(owner, "Adaptive cruise engaged.");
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
    if (brake_held) {
        reset_shortcut_after_brake = true;
        cancel();
        return;
    }
    local_automatic = read<int>(context->rcx, transmission_offset) == 0;
    if (!cruise.target()) return;

    float accelerator;
    std::memcpy(&accelerator, &context->xmm[0].u32[0], sizeof accelerator);
    const auto gear = *reinterpret_cast<const std::uint8_t*>(context->rcx + current_gear);
    const auto speed = *reinterpret_cast<const float*>(state + vehicle_speed);
    if (!std::isfinite(accelerator) || !std::isfinite(speed) ||
        gear == 0 || gear >= 9 || (!adaptive_enabled.load() && speed < CruiseControl::minimum_speed) ||
        !context_valid || now - last_sample > sample_timeout || platform->playing_online()) {
        cancel();
        return;
    }
    const auto dt = static_cast<float>(std::min(now - previous_physics, std::uint64_t{50})) * 0.001f;
    previous_physics = now;
    if (adaptive_enabled.load()) {
        if (!local_automatic) {
            cancel();
            return;
        }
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
                                                 light_site, add_adaptive_brake_light, nullptr);
        if (light_hook) api->enable_hooks(mod, light_hook);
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
    bool reset_shortcut = !running;
    {
        std::lock_guard lock(state_mutex);
        if (!sample || local_car != sample->car || local_state != state || now - last_sample > sample_timeout) {
            cancel();
            context_valid = false;
            reset_shortcut = true;
            brake_held = false;
            local_automatic = false;
            traffic.fill({});
        }
        reset_shortcut = reset_shortcut || brake_held || reset_shortcut_after_brake;
        reset_shortcut_after_brake = false;
        local_state = state;
        local_car = sample ? sample->car : nullptr;
        last_sample = now;
        if (!running) cancel();
        if (running && adaptive_enabled.load() && now - last_roster >= 50) {
            last_roster = now;
            visit_player_car_roster(base, observe_roster_car, &now);
        }
        check_context = running && cruise.target() && now - last_context_check >= 100;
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
