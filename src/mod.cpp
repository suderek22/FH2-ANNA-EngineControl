#include "car_probe.hpp"
#include "fh2mod.h"
#include "fh2anna.h"
#include "game_interface.hpp"
#include "native_ignition.hpp"
#include "native_shift.hpp"
#include "policy.hpp"
#include "shift_trace.hpp"
#include "startup_audio.hpp"

#include <atomic>
#include <cstdio>
#include <windows.h>

namespace {

using engine_control::Mode;

const FH2ModApi* platform;
FH2Mod* mod;
const void* probe_base;
const EngineControlGame* game;
std::atomic<Mode> drive_mode{Mode::normal};
bool ignition_failed;
constexpr std::uint64_t trace_duration_ms = 30000;
std::uint64_t trace_started;
const void* trace_car;
const void* trace_state;
engine_control::ShiftTrace shift_trace;

struct ModeRow {
    Mode mode;
    const char* key;
    const char* label;
    const char* selected;
};

ModeRow modes[] = {
    {Mode::eco, "enginecontrol.eco", "Eco", "Eco (selected)"},
    {Mode::normal, "enginecontrol.normal", "Normal", "Normal (selected)"},
    {Mode::sport, "enginecontrol.sport", "Sport", "Sport (selected)"},
};

void adjust(EngineControlTransmission transmission, float idle, float redline,
            float* upshift, float* downshift) {
    if (transmission != transmission_automatic || !upshift || !downshift) return;
    const auto points = engine_control::shift_points(
        drive_mode.load(), engine_control::Transmission::automatic,
        {*upshift, *downshift}, idle, redline);
    *upshift = points.upshift;
    *downshift = points.downshift;
}

const EngineControlPolicy policy{sizeof(EngineControlPolicy), adjust};

EngineControlIgnition ignition() {
    return game && game->ignition ? game->ignition() : engine_control::native_ignition::state();
}

bool can_toggle(EngineControlIgnition state) {
    if (state == ignition_unavailable) return false;
    if (!game || !game->ignition) return engine_control::native_ignition::can_toggle();
    return game->can_toggle_ignition &&
           game->set_ignition && game->can_toggle_ignition();
}

const char* engine_label(void*, const char*) {
    const auto state = ignition();
    if (state == ignition_unavailable) return "Engine control unavailable";
    if (!game || !game->ignition) {
        if (const auto* label = engine_control::native_ignition::transition_label()) return label;
    }
    if (ignition_failed) {
        return state == ignition_on ? "Engine On (command failed)"
                                    : "Engine Off (command failed)";
    }
    if (!can_toggle(state)) {
        return state == ignition_on ? "Engine On (action unavailable)"
                                    : "Engine Off (action unavailable)";
    }
    return state == ignition_on ? "Engine On - Stop Engine" : "Engine Off - Start Engine";
}

void toggle_engine(void*, const char*) {
    const auto state = ignition();
    if (!can_toggle(state)) return;
    const bool running = state == ignition_off;
    ignition_failed = game && game->ignition ? game->set_ignition(running) == 0
                                             : !engine_control::native_ignition::set(running);
}

EngineControlTransmission transmission() {
    return game && game->transmission ? game->transmission() :
           engine_control::native_shift::transmission();
}

const char* drive_label(void*, const char*) {
    const auto current = transmission();
    if (current == transmission_unavailable) return "Drive Mode unavailable";
    return current == transmission_automatic ? "Drive Mode" : "Drive Mode (Automatic only)";
}

int modes_shown(void*, const char*) {
    return transmission() != transmission_unavailable;
}

const char* mode_label(void* user, const char*) {
    const auto& row = *static_cast<const ModeRow*>(user);
    return drive_mode.load() == row.mode ? row.selected : row.label;
}

void select_mode(void* user, const char*) {
    if (transmission() != transmission_unavailable) {
        drive_mode.store(static_cast<const ModeRow*>(user)->mode);
    }
}

void record_sample(void*, const char*) {
    engine_control::CarSample sample{};
    if (!engine_control::sample_local_car(probe_base, sample)) {
        platform->log(mod, "Car sample unavailable.");
        return;
    }
    char line[256];
    std::snprintf(line, sizeof line,
                  "Car sample: RPM %.0f, redline %.0f, limiter %.0f, speed %.2f m/s, "
                  "throttle %.3f, gear raw %d, engine presentation raw %u, profile shifting raw %d.",
                  sample.rpm, sample.redline, sample.limiter, sample.speed,
                  sample.throttle, sample.gear, sample.presentation_engine,
                  engine_control::read_profile_shifting(probe_base));
    platform->log(mod, line);
}

void stop_trace(const char* message) {
    trace_car = nullptr;
    trace_state = nullptr;
    shift_trace.reset();
    platform->log(mod, message);
}

void toggle_trace(void*, const char*) {
    if (trace_car && GetTickCount64() - trace_started < trace_duration_ms) {
        stop_trace("Shift trace stopped.");
        return;
    }
    engine_control::CarSample sample{};
    if (!engine_control::sample_local_car(probe_base, sample)) {
        stop_trace("Shift trace unavailable without an active local car.");
        return;
    }
    shift_trace.reset();
    trace_car = sample.car;
    trace_state = sample.state;
    trace_started = GetTickCount64();
    char line[256];
    std::snprintf(line, sizeof line,
                  "Shift trace started for 30 seconds: profile shifting raw %d, "
                  "redline %.0f RPM, limiter %.0f RPM.",
                  engine_control::read_profile_shifting(probe_base), sample.redline, sample.limiter);
    platform->log(mod, line);
}

const char* trace_label(void*, const char*) {
    return trace_car && GetTickCount64() - trace_started < trace_duration_ms ?
           "Stop Shift Trace" : "Record Shift Trace (30 s)";
}

void observe_shift(FH2Context* context, void*) {
    if (!trace_car && !engine_control::native_shift::needs_hud_sample() &&
        !engine_control::native_ignition::needs_hud_sample() &&
        !engine_control::startup_audio::needs_hud_sample()) return;
    engine_control::CarSample sample{};
    const bool sampled = engine_control::sample_speedometer(
        reinterpret_cast<const void*>(context->rdi), reinterpret_cast<const void*>(context->rax), sample);
    engine_control::native_shift::observe_hud(sampled ? &sample : nullptr);
    engine_control::native_ignition::observe_hud(sampled ? &sample : nullptr);
    engine_control::startup_audio::observe(sampled ? &sample : nullptr);
    if (!trace_car) return;
    const auto now = GetTickCount64();
    if (now - trace_started >= trace_duration_ms) {
        stop_trace("Shift trace finished.");
        return;
    }
    if (!sampled) {
        shift_trace.reset();
        return;
    }
    if (sample.car != trace_car || sample.state != trace_state) {
        stop_trace("Shift trace stopped because the HUD car changed.");
        return;
    }
    engine_control::ShiftFrame previous{};
    if (!shift_trace.observe({now, sample.rpm, sample.speed, sample.throttle, sample.gear},
                             previous)) return;
    char line[256];
    std::snprintf(line, sizeof line,
                  "Shift trace: raw gear %d -> %d, RPM %.0f -> %.0f, speed %.2f -> %.2f m/s, "
                  "throttle %.3f -> %.3f, gap %llu ms.",
                  previous.gear, sample.gear, previous.rpm, sample.rpm, previous.speed,
                  sample.speed, previous.throttle, sample.throttle,
                  static_cast<unsigned long long>(now - previous.time));
    platform->log(mod, line);
    engine_control::ShiftPoints stock{}, applied{};
    if (engine_control::native_shift::trace_thresholds(sample, previous.gear, stock, applied)) {
        std::snprintf(line, sizeof line, "Automatic thresholds for gear %d: up %.0f -> %.0f RPM, "
                      "down %.0f -> %.0f RPM.", previous.gear, stock.upshift, applied.upshift,
                      stock.downshift, applied.downshift);
        platform->log(mod, line);
    }
}

void add_entry(const FH2AnnaApi& anna, const char* key, const char* parent, const char* label,
               FH2AnnaChooseFn choose = nullptr, FH2AnnaLabelFn label_now = nullptr,
               FH2AnnaShownFn shown = nullptr, void* user = nullptr) {
    FH2AnnaEntry entry{};
    entry.size = sizeof entry;
    entry.key = key;
    entry.parent = parent;
    entry.label = label;
    entry.on_choose = choose;
    entry.label_now = label_now;
    entry.shown = shown;
    entry.user = user;
    entry.stays_open = 1;
    if (!anna.add_entry(&entry)) platform->log(mod, key);
}

DWORD WINAPI register_menu(void*) {
    if (!platform->wait_for_mods(30000)) {
        platform->log(mod, "Timed out waiting for mods to initialize.");
        return 0;
    }
    const auto* anna = static_cast<const FH2AnnaApi*>(platform->get_interface(FH2ANNA_INTERFACE, 4));
    if (!anna) {
        platform->log(mod, "FH2 ANNA menu interface v4 is required.");
        return 0;
    }

    const auto* adapter = static_cast<const EngineControlGame*>(
        platform->get_interface(ENGINE_CONTROL_GAME_INTERFACE, 1));
    if (adapter && adapter->size >= sizeof(EngineControlGame)) game = adapter;

    add_entry(*anna, "enginecontrol", "car", "Engine Control");
    auto* base = platform->wait_for_code(120000);
    if (engine_control::supports_car_probe(base)) {
        probe_base = base;
        platform->log(mod, "Car diagnostics matched the FH2 executable.");
        add_entry(*anna, "enginecontrol.sample", "enginecontrol", "Record Car Sample", record_sample);
        auto* site = engine_control::shift_probe_site(base);
        auto* hook = site ? platform->hook_instruction(mod, "Engine Control: HUD shift trace",
                                                       site, observe_shift, nullptr) : nullptr;
        if (hook && platform->enable_hooks(mod, hook)) {
            add_entry(*anna, "enginecontrol.trace", "enginecontrol", "Record Shift Trace (30 s)",
                      toggle_trace, trace_label);
            platform->log(mod, "Shift trace available.");
            if (!game || !game->transmission) {
                platform->log(mod, engine_control::native_shift::install(platform, mod, base, drive_mode)
                    ? "Native automatic shift modes available."
                    : "Native automatic shift modes unavailable on this game build or hook configuration.");
            }
            if (!game || !game->ignition) {
                platform->log(mod, engine_control::native_ignition::install(platform, mod, base)
                    ? "Native ignition prototype available in offline free roam."
                    : "Native ignition prototype unavailable on this game build or hook configuration.");
            }
        } else {
            platform->log(mod, "Shift trace unavailable on this game build or with this hook configuration.");
        }
    } else {
        platform->log(mod, "Car diagnostics unavailable on this game build.");
    }
    add_entry(*anna, "enginecontrol.ignition", "enginecontrol", "Engine",
              toggle_engine, engine_label);
    add_entry(*anna, "enginecontrol.drive", "enginecontrol", "Drive Mode",
              nullptr, drive_label, modes_shown);
    for (auto& row : modes) {
        add_entry(*anna, row.key, "enginecontrol.drive", row.label,
                  select_mode, mode_label, modes_shown, &row);
    }
    add_entry(*anna, "enginecontrol.status", "enginecontrol", "Drive Mode unavailable",
              [](void*, const char*) {}, nullptr,
              [](void*, const char*) -> int { return !modes_shown(nullptr, nullptr); });
    return 0;
}

} // namespace

FH2MOD_EXPORT int fh2mod_init(const FH2ModApi* api) {
    if (!api || api->api_version < 9) return 0;

    FH2ModInfo info{};
    info.size = sizeof info;
    info.name = "FH2 ANNA Engine Control";
    info.version = ENGINE_CONTROL_VERSION;
    info.github_repo = "suderek22/FH2-ANNA-EngineControl";
    info.platform_version = "2.9.2";
    info.check_updates = 1;
    info.description = "ANNA ignition and automatic shift modes for offline driving.";
    info.offline_only = 1;

    mod = api->register_mod(&info);
    if (!mod) return 0;
    platform = api;
    api->publish_interface(mod, ENGINE_CONTROL_POLICY_INTERFACE, 1, &policy);

    const HANDLE worker = CreateThread(nullptr, 0, register_menu, nullptr, 0, nullptr);
    if (worker) CloseHandle(worker);
    else api->log(mod, "Could not start ANNA menu registration.");
    return 0;
}
