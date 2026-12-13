#include "native_cruise.hpp"
#include "cruise_control.hpp"
#include "cruise_shortcut.hpp"
#include "fh2mod_pad.h"
#include "native_ignition.hpp"
#include "nitro_compat.hpp"
#include "settings.hpp"

#include <atomic>
#include <cmath>
#include <cstring>
#include <mutex>
#include <windows.h>

namespace engine_control::native_cruise {
namespace {

constexpr std::uintptr_t input_copy = 0x12ECA35;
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
bool reset_shortcut_after_brake{};
unsigned previous_binding{};
bool previous_shared_lb{};
CruiseShortcut shortcut;
std::atomic<bool> imperial{};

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
    if (action == CruiseAction::toggle && cruise.cancel()) return;
    if (!allowed || brake_held || last_sample == 0 || now - last_sample > sample_timeout ||
        local_state != reinterpret_cast<std::uintptr_t>(sample.state) || local_car != sample.car) return;
    if (cruise.engage(sample.speed, action == CruiseAction::resume)) {
        previous_physics = now;
        last_context_check = now;
        context_valid = true;
    }
}

void input(FH2Context* context, void*) {
    const auto state = context->rcx + dynamics_to_state;
    const auto now = GetTickCount64();
    std::unique_lock lock(state_mutex, std::try_to_lock);
    if (!lock || state != local_state) return;

    float brake;
    std::memcpy(&brake, &context->xmm[0].u32[1], sizeof brake);
    brake_held = !std::isfinite(brake) || brake > brake_cancel;
    if (brake_held) {
        reset_shortcut_after_brake = true;
        cruise.cancel();
        return;
    }
    if (!cruise.target()) return;

    float accelerator;
    std::memcpy(&accelerator, &context->xmm[0].u32[0], sizeof accelerator);
    const auto gear = *reinterpret_cast<const std::uint8_t*>(context->rcx + current_gear);
    const auto speed = *reinterpret_cast<const float*>(state + vehicle_speed);
    if (!std::isfinite(accelerator) || !std::isfinite(speed) ||
        gear == 0 || gear >= 9 || speed < CruiseControl::minimum_speed ||
        !context_valid || now - last_sample > sample_timeout || platform->playing_online()) {
        cruise.cancel();
        return;
    }
    const auto dt = static_cast<float>(std::min(now - previous_physics, std::uint64_t{50})) * 0.001f;
    previous_physics = now;
    const auto throttle = std::max(accelerator, cruise.throttle(speed, dt));
    std::memcpy(&context->xmm[0].u32[0], &throttle, sizeof throttle);
}

} // namespace

bool install(const FH2ModApi* api, FH2Mod* mod, void* game_base) {
    constexpr std::uint8_t signature[]{0xC5, 0xF8, 0x11, 0x81, 0x30, 0x15, 0, 0};
    auto* site = static_cast<std::uint8_t*>(game_base) + input_copy;
    if (std::memcmp(site, signature, sizeof signature) != 0) return false;
    platform = api;
    base = game_base;
    const auto* pad_api = static_cast<const FH2PadInterface*>(api->get_interface(FH2_PAD_INTERFACE, 1));
    if (pad_api && pad_api->size >= sizeof(*pad_api)) pad = pad_api;
    auto* hook = api->hook_instruction(mod, "Engine Control: cruise throttle and brake", site, input, nullptr);
    if (!hook || !api->enable_hooks(mod, hook)) return false;
    enabled.store(true);
    return true;
}

bool available() { return enabled.load(); }

void observe(const CarSample* sample, const void* hud) {
    if (!available()) return;
    if (sample && hud) observe_units(hud);
    const auto now = GetTickCount64();
    const auto state = sample ? reinterpret_cast<std::uintptr_t>(sample->state) : 0;
    const bool running = sample && native_ignition::engine_running(*sample);
    bool check_context;
    bool reset_shortcut = !running;
    {
        std::lock_guard lock(state_mutex);
        if (!sample || local_car != sample->car || local_state != state || now - last_sample > sample_timeout) {
            cruise.cancel();
            context_valid = false;
            reset_shortcut = true;
            brake_held = false;
        }
        reset_shortcut = reset_shortcut || brake_held || reset_shortcut_after_brake;
        reset_shortcut_after_brake = false;
        local_state = state;
        local_car = sample ? sample->car : nullptr;
        last_sample = now;
        if (!running) cruise.cancel();
        check_context = cruise.target() && now - last_context_check >= 100;
    }
    if (check_context) {
        const auto valid = native_ignition::driving_with_engine(*sample);
        std::lock_guard lock(state_mutex);
        last_context_check = now;
        context_valid = valid;
        if (!valid) cruise.cancel();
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

bool active() {
    std::lock_guard lock(state_mutex);
    return cruise.target().has_value();
}

bool can_resume() {
    std::lock_guard lock(state_mutex);
    return cruise.can_resume();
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
