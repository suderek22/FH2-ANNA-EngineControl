#include "auto_drive_mode.hpp"
#include "car_probe.hpp"
#include "cruise_hud.hpp"
#include "engine_braking_hold.hpp"
#include "fh2mod.h"
#include "fh2mod_l10n.h"
#include "fh2anna.h"
#include "game_interface.hpp"
#include "menu_strings.hpp"
#include "native_cruise.hpp"
#include "nitro_compat.hpp"
#include "native_ignition.hpp"
#include "native_shift.hpp"
#include "policy.hpp"
#include "parking_sensors.hpp"
#include "startup_audio.hpp"
#include "settings.hpp"

#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <windows.h>

namespace {

using engine_control::Mode;

const FH2ModApi* platform;
FH2Mod* mod;
const EngineControlGame* game;
void* game_base;
std::atomic<Mode> drive_mode{Mode::sport};
std::atomic<Mode> auto_band{Mode::sport};
std::atomic<bool> reset_auto_band{};
std::atomic<std::uint64_t> braking_until{};
engine_control::AutoDriveMode auto_mode;
const void* auto_car;
const void* auto_state;
std::uint64_t last_auto_sample;
std::uint64_t last_hud_sample;
std::uint64_t last_controller_sample;

using ControllerUpdate = void (*)(void*, float);
ControllerUpdate original_controller_update;

constexpr char mod_description[] = "ANNA ignition, automatic shift modes, and cruise control.";

const char* tr(const char* english) {
    return fh2_tr(platform, mod, nullptr, english);
}

void register_translations() {
    if (!FH2_L10N_HAS(platform, add_translation)) return;
    constexpr const char* languages[]{"en", "de", "fr", "es-ES", "it", "pt-BR", "nl", "pl", "ru",
                                      "cs", "hu", "ja", "ko", "zh-Hant"};
    static_assert(ARRAYSIZE(languages) == ARRAYSIZE(menu_strings[0]));
    for (unsigned index = 1; index < ARRAYSIZE(languages); ++index) {
        std::string catalogue;
        for (const auto& text : menu_strings) {
            if (std::strcmp(text[0], mod_description) == 0) catalogue += "msgctxt \"mod.description\"\n";
            catalogue += "msgid \"";
            catalogue += text[0];
            catalogue += "\"\nmsgstr \"";
            catalogue += text[index];
            catalogue += "\"\n\n";
        }
        platform->add_translation(mod, languages[index], catalogue.data(), catalogue.size());
        if (std::strcmp(languages[index], "es-ES") == 0)
            platform->add_translation(mod, "es-MX", catalogue.data(), catalogue.size());
    }
}

Mode effective_mode() {
    if (engine_control::settings::engine_braking_plus() && GetTickCount64() < braking_until.load()) {
        return Mode::sport;
    }
    const auto selected = drive_mode.load();
    return selected == Mode::automatic ? auto_band.load() : selected;
}

struct ModeRow {
    Mode mode;
    const char* key;
    const char* label;
};

ModeRow modes[] = {
    {Mode::eco, "enginecontrol.eco", "Eco"},
    {Mode::normal, "enginecontrol.normal", "Normal"},
    {Mode::sport, "enginecontrol.sport", "Sport"},
    {Mode::automatic, "enginecontrol.auto", "Auto"},
};

void adjust(EngineControlTransmission transmission, float idle, float redline,
            float* upshift, float* downshift) {
    if (transmission != transmission_automatic || !upshift || !downshift) return;
    const auto points = engine_control::shift_points(
        effective_mode(), engine_control::Transmission::automatic,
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
    return tr(ignition() == ignition_on ? "Engine On" : "Engine Off");
}

int engine_shown(void*, const char*) {
    return ignition() != ignition_unavailable;
}

void toggle_engine(void*, const char*) {
    const auto state = ignition();
    if (!can_toggle(state)) return;
    const bool running = state == ignition_off;
    const bool succeeded = game && game->ignition ? game->set_ignition(running) != 0
                                                  : engine_control::native_ignition::set(running);
    if (!succeeded) platform->log(mod, "Ignition command rejected.");
}

EngineControlTransmission transmission() {
    return game && game->transmission ? game->transmission() :
           engine_control::native_shift::transmission();
}

const char* drive_label(void*, const char*) {
    const auto current = transmission();
    if (current == transmission_unavailable) return tr("Drive Mode unavailable");
    return tr(current == transmission_automatic ? "Drive Mode" : "Drive Mode (Automatic only)");
}

int modes_shown(void*, const char*) {
    return transmission() != transmission_unavailable;
}

const char* mode_label(void* user, const char*) {
    const auto& row = *static_cast<const ModeRow*>(user);
    if (drive_mode.load() != row.mode) return tr(row.label);
    static thread_local std::string selected;
    selected = fh2_fill(tr("{mode} (selected)"), {{"mode", tr(row.label)}});
    return selected.c_str();
}

void select_mode(void* user, const char*) {
    if (transmission() != transmission_unavailable) {
        const auto selected = static_cast<const ModeRow*>(user)->mode;
        if (selected == Mode::automatic && drive_mode.load() != selected) {
            reset_auto_band.store(true);
            auto_band.store(Mode::sport);
        }
        if (drive_mode.exchange(selected) != selected && !engine_control::settings::set_drive_mode(selected)) {
            platform->log(mod, "Could not save the selected drive mode.");
        }
    }
}

void observe_auto_mode(const engine_control::CarSample* sample) {
    if (drive_mode.load() != Mode::automatic) return;
    if (!sample || transmission() != transmission_automatic) {
        auto_mode.reset();
        auto_car = nullptr;
        auto_state = nullptr;
        auto_band.store(Mode::sport);
        return;
    }
    const auto now = GetTickCount64();
    if (reset_auto_band.exchange(false) || sample->car != auto_car || sample->state != auto_state ||
        now - last_auto_sample > 750) {
        auto_mode.reset();
        auto_car = sample->car;
        auto_state = sample->state;
    }
    last_auto_sample = now;
    auto_band.store(auto_mode.update(sample->accelerator, now, engine_control::settings::auto_mode_drop_delay_ms()));
}

void observe_engine_braking(const engine_control::CarSample* sample) {
    using namespace engine_control;
    static EngineBrakingHold hold;
    static const void* previous_state;
    if (!sample || !settings::engine_braking_plus() || transmission() != transmission_automatic ||
        !native_ignition::engine_running(*sample)) {
        hold.reset();
        previous_state = nullptr;
        braking_until.store(0);
        return;
    }
    if (sample->state != previous_state) {
        previous_state = sample->state;
        hold.reset();
    }
    const auto now = GetTickCount64();
    const bool braking = sample->brake > 0.02f && sample->gear > 0;
    braking_until.store(hold.update(braking, now, settings::engine_braking_hold_ms()));
}

const char* engine_braking_label(void*, const char*) {
    return tr(engine_control::settings::engine_braking_plus() ? "Engine Braking+ On" : "Engine Braking+ Off");
}

void toggle_engine_braking(void*, const char*) {
    const bool value = !engine_control::settings::engine_braking_plus();
    if (!engine_control::settings::set_engine_braking_plus(value)) {
        platform->log(mod, "Could not save Engine Braking+.");
    }
    if (!value) braking_until.store(0);
    platform->set_setting(mod, "EngineBrakingPlus", value);
}

void observe_sample(const engine_control::CarSample* sample, const void* hud) {
    if (drive_mode.load() != Mode::automatic &&
        !engine_control::native_cruise::available() &&
        !engine_control::native_shift::needs_hud_sample() &&
        !engine_control::native_ignition::needs_hud_sample() &&
        !engine_control::startup_audio::needs_hud_sample()) return;
    engine_control::native_shift::observe_hud(sample);
    observe_auto_mode(sample);
    observe_engine_braking(sample);
    engine_control::native_ignition::observe_hud(sample);
    engine_control::startup_audio::observe(sample);
    engine_control::parking_sensors::observe(sample);
    engine_control::native_cruise::observe(sample, hud);
}

void observe_driving(FH2Context* context, void*) {
    engine_control::CarSample sample{};
    const bool sampled = engine_control::sample_speedometer(
        reinterpret_cast<const void*>(context->rdi), reinterpret_cast<const void*>(context->rax), sample);
    if (sampled) last_hud_sample = GetTickCount64();
    observe_sample(sampled ? &sample : nullptr, reinterpret_cast<const void*>(context->rdi));
}

void observe_controller(void* manager, float frame_seconds) {
    original_controller_update(manager, frame_seconds);
    if (!std::isfinite(frame_seconds) || frame_seconds <= 0.0f) return;
    const auto now = GetTickCount64();
    if (now - last_hud_sample < 100 || now - last_controller_sample < 30) return;
    last_controller_sample = now;

    engine_control::CarSample sample{};
    if (engine_control::sample_local_car(game_base, sample)) observe_sample(&sample, nullptr);
}

bool install_controller_sample(void* base) {
    if (!platform->hook_call || !engine_control::supports_controller_sample(base)) return false;
    auto* site = static_cast<std::uint8_t*>(base) + 0x226893;
    auto* hook = platform->hook_call(mod, "Engine Control: controller car sample",
        site, reinterpret_cast<void*>(&observe_controller),
        reinterpret_cast<void**>(&original_controller_update));
    return hook && platform->enable_hooks(mod, hook);
}

const char* cruise_label(void*, const char*) {
    return tr(engine_control::native_cruise::active() ? "Cruise On" : "Cruise Off");
}

const char* cruise_speed_label(void* direction, const char*) {
    static thread_local char increased[40], decreased[40];
    auto* label = direction ? increased : decreased;
    std::snprintf(label, 40, "%c%d %s", direction ? '+' : '-',
                  engine_control::native_cruise::speed_step(),
                  engine_control::native_cruise::speed_units());
    return label;
}

void add_entry(const FH2AnnaApi& anna, const char* key, const char* parent, const char* label,
               FH2AnnaChooseFn choose = nullptr, FH2AnnaLabelFn label_now = nullptr,
               FH2AnnaShownFn shown = nullptr, void* user = nullptr) {
    FH2AnnaEntry entry{};
    entry.size = sizeof entry;
    entry.key = key;
    entry.parent = parent;
    entry.label = tr(label);
    entry.on_choose = choose;
    entry.label_now = label_now;
    entry.shown = shown;
    entry.user = user;
    if (!label_now && !user) {
        entry.user = const_cast<char*>(label);
        entry.label_now = [](void* text, const char*) { return tr(static_cast<const char*>(text)); };
    }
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
        game_base = base;
        auto* hud_hook = platform->hook_instruction(mod, "Engine Control: local car HUD sample",
            engine_control::hud_sample_site(base), observe_driving, nullptr);
        const bool hud_sample = hud_hook && platform->enable_hooks(mod, hud_hook);
        const bool controller_sample = install_controller_sample(base);
        platform->log(mod, hud_sample && controller_sample
            ? "Local car sampling available from the HUD and controller."
            : hud_sample ? "Local car HUD sampling available; controller fallback unavailable."
            : controller_sample ? "Local car controller sampling available without the HUD."
            : "Local car sampling unavailable from the HUD and controller.");
        if (hud_sample || controller_sample) {
            if (!game || !game->transmission) {
                platform->log(mod, engine_control::native_shift::install(platform, mod, base, effective_mode)
                    ? "Native automatic shift modes available."
                    : "Native automatic shift modes unavailable on this game build or hook configuration.");
            }
            if (!game || !game->ignition) {
                platform->log(mod, engine_control::native_ignition::install(platform, mod, base)
                    ? "Native ignition prototype available in offline free roam."
                    : "Native ignition prototype unavailable on this game build or hook configuration.");
            }
            if (!engine_control::parking_sensors::install(platform, mod, base)) {
                platform->log(mod, "Parking sensor audio unavailable.");
            }
            const bool cruise_installed = engine_control::native_cruise::install(platform, mod, base);
            platform->log(mod, cruise_installed
                ? "Native cruise control available in offline free roam."
                : "Native cruise control unavailable on this game build or hook configuration.");
            if (cruise_installed) engine_control::nitro_compat::install(platform, mod);
            if (!engine_control::cruise_hud::install(platform, mod, base)) {
                platform->log(mod, "Cruise HUD unavailable. Check the speedometer control and HUD hooks.");
            }
        }
    } else {
        platform->log(mod, "Local car integration unavailable on this game build.");
    }
    add_entry(*anna, "enginecontrol.ignition", "enginecontrol", "Engine Off",
              toggle_engine, engine_label, engine_shown);
    add_entry(*anna, "enginecontrol.wipers", "enginecontrol", "Wipers Auto",
              [](void*, const char*) { engine_control::native_cruise::cycle_wipers(); },
              [](void*, const char*) {
                  constexpr const char* labels[]{"Wipers Auto", "Wipers Off", "Wipers Low", "Wipers High"};
                  return tr(labels[static_cast<unsigned>(engine_control::native_cruise::wipers())]);
              },
              [](void*, const char*) -> int { return engine_control::native_cruise::wipers_available(); });
    add_entry(*anna, "enginecontrol.cruise", "enginecontrol", "Cruise Control",
              nullptr, nullptr, [](void*, const char*) -> int {
                  return engine_control::native_cruise::available();
              });
    add_entry(*anna, "enginecontrol.cruise.toggle", "enginecontrol.cruise", "Cruise Off",
              [](void*, const char*) { engine_control::native_cruise::toggle(); }, cruise_label);
    add_entry(*anna, "enginecontrol.cruise.adaptive", "enginecontrol.cruise", "Adaptive Cruise Off",
              [](void*, const char*) { engine_control::native_cruise::toggle_adaptive(); },
              [](void*, const char*) -> const char* {
                  if (!engine_control::native_cruise::adaptive_available()) return tr("Adaptive Cruise Unavailable");
                  return tr(engine_control::native_cruise::adaptive() ? "Adaptive Cruise On" : "Adaptive Cruise Off");
              });
    add_entry(*anna, "enginecontrol.cruise.restore", "enginecontrol.cruise", "Restore last speed",
              [](void*, const char*) { engine_control::native_cruise::resume(); },
              nullptr, [](void*, const char*) -> int { return engine_control::native_cruise::can_resume(); });
    static int increase;
    add_entry(*anna, "enginecontrol.cruise.increase", "enginecontrol.cruise", "Increase set speed",
              [](void*, const char*) { engine_control::native_cruise::adjust(1); }, cruise_speed_label,
              [](void*, const char*) -> int { return engine_control::native_cruise::active(); }, &increase);
    add_entry(*anna, "enginecontrol.cruise.decrease", "enginecontrol.cruise", "Decrease set speed",
              [](void*, const char*) { engine_control::native_cruise::adjust(-1); }, cruise_speed_label,
              [](void*, const char*) -> int { return engine_control::native_cruise::active(); });
    add_entry(*anna, "enginecontrol.enginebraking", "enginecontrol", "Engine Braking+ Off",
              toggle_engine_braking, engine_braking_label, modes_shown);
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

void change_starter_volume(void*, const char*, float value) {
    if (!engine_control::settings::set_starter_volume(value)) {
        platform->log(mod, "Could not save StarterVolume to the INI file.");
    }
}

void register_starter_slider() {
    FH2Setting slider{};
    slider.size = sizeof slider;
    slider.key = "StarterVolume";
    slider.label = tr("Starter volume");
    slider.description = tr("Volume of the recorded engine starter, from 0 to 100 percent.");
    slider.kind = FH2_SETTING_SLIDER;
    slider.min = 0.0f;
    slider.max = 1.0f;
    slider.step = 0.01f;
    slider.slider_value = engine_control::settings::starter_volume();
    slider.display_scale = 100.0f;
    slider.on_slide = change_starter_volume;
    platform->add_setting(mod, &slider);
}

void register_cruise_settings() {
    static const char* const steps[]{"2 km/h / 1 mph", "5 km/h / 3 mph", "10 km/h / 5 mph"};
    const char* const shortcuts[]{tr("Off"), tr("LS - Left Stick"), tr("RS - Right Stick"), "LB", tr("Back")};

    FH2Setting option{};
    option.size = sizeof option;
    option.kind = FH2_SETTING_CHOICE;
    option.key = "CruiseSpeedStep";
    option.label = tr("Cruise speed step");
    option.description = tr("Speed change per press in the selected unit system.");
    option.choices = steps;
    option.choice_count = 3;
    option.value = static_cast<int>(engine_control::settings::cruise_step());
    option.on_change = [](void*, const char*, int value) {
        if (!engine_control::settings::set_cruise_step(static_cast<unsigned>(value))) {
            platform->log(mod, "Could not save cruise speed step.");
        }
    };
    platform->add_setting(mod, &option);
    option.key = "CruiseShortcut";
    option.label = tr("Cruise shortcut");
    option.description = tr("Press once to resume, engage, or cancel. Press twice to set current speed.");
    option.choices = shortcuts;
    option.choice_count = 5;
    option.value = static_cast<int>(engine_control::settings::cruise_shortcut());
    option.on_change = [](void*, const char*, int value) {
        if (!engine_control::settings::set_cruise_shortcut(static_cast<unsigned>(value))) {
            platform->log(mod, "Could not save cruise shortcut.");
        }
    };
    platform->add_setting(mod, &option);

    static const char* const distances[]{"10 m / 33 ft", "20 m / 66 ft", "30 m / 98 ft"};
    static constexpr unsigned meters[]{10, 20, 30};
    option.key = "FollowingDistance";
    option.label = tr("Adaptive cruise following distance");
    option.description = tr("Choose the gap to the vehicle ahead when adaptive cruise is active.");
    option.choices = distances;
    option.choice_count = 3;
    const auto distance = engine_control::settings::following_distance();
    option.value = distance == 10 ? 0 : distance == 30 ? 2 : 1;
    option.on_change = [](void*, const char*, int value) {
        if (value >= 0 && value < 3 && !engine_control::settings::set_following_distance(meters[value])) {
            platform->log(mod, "Could not save adaptive cruise following distance.");
        }
    };
    platform->add_setting(mod, &option);

    FH2Setting indicator{};
    indicator.size = sizeof indicator;
    indicator.key = "CruiseHud";
    indicator.label = tr("Cruise HUD indicator");
    indicator.description = tr("Show the cruise icon and set speed beside the speedometer.");
    indicator.kind = FH2_SETTING_ON_OFF;
    indicator.value = engine_control::settings::show_cruise_hud();
    indicator.on_change = [](void*, const char*, int value) {
        if (!engine_control::settings::set_show_cruise_hud(value != 0)) {
            platform->log(mod, "Could not save cruise HUD visibility.");
        }
    };
    platform->add_setting(mod, &indicator);
}

void register_shift_settings() {
    FH2Setting option{};
    option.size = sizeof option;
    option.key = "SkipDownshifts";
    option.label = tr("Skip gears on downshift");
    option.description = tr("Let the automatic gearbox go straight to a lower gear when it would downshift again.");
    option.kind = FH2_SETTING_ON_OFF;
    option.value = engine_control::settings::allow_skip_downshifts();
    option.on_change = [](void*, const char*, int value) {
        if (!engine_control::settings::set_allow_skip_downshifts(value != 0)) {
            platform->log(mod, "Could not save SkipDownshifts.");
        }
    };
    platform->add_setting(mod, &option);
    option.key = "SkipUpshifts";
    option.label = tr("Skip gears on upshift");
    option.description = tr("Let the automatic gearbox go straight to a higher gear when it would upshift again.");
    option.value = engine_control::settings::allow_skip_upshifts();
    option.on_change = [](void*, const char*, int value) {
        if (!engine_control::settings::set_allow_skip_upshifts(value != 0)) {
            platform->log(mod, "Could not save SkipUpshifts.");
        }
    };
    platform->add_setting(mod, &option);
}

void register_headlight_setting() {
    FH2Setting option{};
    option.size = sizeof option;
    option.kind = FH2_SETTING_ON_OFF;
    option.key = "SyncHeadlights";
    option.label = tr("Headlights follow ignition");
    option.description = tr("Switch off headlights that were lit when you stopped the engine and bring them back on restarting.");
    option.value = engine_control::settings::sync_headlights();
    option.on_change = [](void*, const char*, int value) {
        if (!engine_control::settings::set_sync_headlights(value != 0)) {
            platform->log(mod, "Could not save SyncHeadlights.");
        }
    };
    platform->add_setting(mod, &option);
}

void register_engine_braking_setting() {
    FH2Setting option{};
    option.size = sizeof option;
    option.kind = FH2_SETTING_ON_OFF;
    option.key = "EngineBrakingPlus";
    option.label = tr("Engine Braking+");
    option.description = tr("Use Sport shift points while braking in automatic, then return to the selected mode.");
    option.value = engine_control::settings::engine_braking_plus();
    option.on_change = [](void*, const char*, int value) {
        if (!engine_control::settings::set_engine_braking_plus(value != 0)) {
            platform->log(mod, "Could not save Engine Braking+.");
        }
        if (!value) braking_until.store(0);
    };
    platform->add_setting(mod, &option);
}

enum class SettingsTopic { ignition, gearbox, braking, launch };

void register_vehicle_settings(SettingsTopic topic) {
    using engine_control::settings::VehicleOption;
    struct Row {
        SettingsTopic topic;
        VehicleOption setting;
        const char* key;
        const char* label;
        const char* description;
    };
    static Row rows[]{
        {SettingsTopic::braking, VehicleOption::emergency_signal, "EmergencyStopSignal", "Emergency Stop Signal", "Flash the brake lights during emergency braking."},
        {SettingsTopic::braking, VehicleOption::emergency_hazards, "EmergencyHazards", "Hazards after emergency stop", "Show hazards after an emergency stop."},
        {SettingsTopic::gearbox, VehicleOption::manual_reverse, "ManualReverseInAutomatic", "Manual Reverse in Automatic", "Use shift buttons for Drive and Reverse in Automatic."},
        {SettingsTopic::gearbox, VehicleOption::neutral, "NeutralGear", "Neutral gear", "Select Neutral between first gear and Reverse, or between Drive and Reverse in Automatic."},
        {SettingsTopic::ignition, VehicleOption::radio_ignition, "RadioFollowsIgnition", "Radio follows ignition", "Turn the radio off with the engine and restore the station after restarting."},
        {SettingsTopic::launch, VehicleOption::launch_control, "LaunchControl", "Launch Control", "Hold brake and throttle in first gear while stationary to prepare a launch."},
        {SettingsTopic::launch, VehicleOption::launch_notification, "LaunchNotification", "Launch Control notification", "Show a game notification when Launch Control is ready."},
        {SettingsTopic::ignition, VehicleOption::steering_memory, "SteeringMemory", "Steering Memory", "Keep the wheel angle with the engine off and reduce steering speed."},
    };
    for (auto& row : rows) {
        if (row.topic != topic) continue;
        FH2Setting option{};
        option.size = sizeof option;
        option.key = row.key;
        option.label = tr(row.label);
        option.description = tr(row.description);
        option.kind = FH2_SETTING_ON_OFF;
        option.value = engine_control::settings::vehicle_option(row.setting);
        option.user = &row;
        option.on_change = [](void* user, const char* key, int value) {
            if (!engine_control::settings::set_vehicle_option(static_cast<Row*>(user)->setting, value))
                platform->log(mod, key);
        };
        platform->add_setting(mod, &option);
    }

}

void register_parking_setting() {
    using engine_control::settings::VehicleOption;
    const char* const choices[]{tr("Off"), tr("Rear"), tr("All")};
    FH2Setting sensors{};
    sensors.size = sizeof sensors;
    sensors.kind = FH2_SETTING_CHOICE;
    sensors.key = "ParkingSensors";
    sensors.label = tr("Parking Sensors");
    sensors.description = tr("Play a proximity warning while parking.");
    sensors.choices = choices;
    sensors.choice_count = ARRAYSIZE(choices);
    sensors.value = engine_control::settings::vehicle_option(VehicleOption::parking_sensors);
    sensors.on_change = [](void*, const char* key, int value) {
        if (!engine_control::settings::set_vehicle_option(VehicleOption::parking_sensors, value))
            platform->log(mod, key);
    };
    platform->add_setting(mod, &sensors);
}

} // namespace

FH2MOD_EXPORT int fh2mod_init(const FH2ModApi* api) {
    if (!api || api->api_version < 9) return 0;

    FH2ModInfo info{};
    info.size = sizeof info;
    info.name = "FH2 ANNA Engine Control";
    info.version = ENGINE_CONTROL_VERSION;
    info.github_repo = "suderek22/FH2-ANNA-EngineControl";
    info.platform_version = "2.9.3";
    info.check_updates = 1;
    info.description = mod_description;
    info.offline_only = 0;

    mod = api->register_mod(&info);
    if (!mod) return 0;
    platform = api;
    register_translations();
    engine_control::settings::load();
    drive_mode.store(engine_control::settings::saved_drive_mode());
    register_starter_slider();
    register_headlight_setting();
    register_vehicle_settings(SettingsTopic::ignition);
    register_shift_settings();
    register_vehicle_settings(SettingsTopic::gearbox);
    register_engine_braking_setting();
    register_vehicle_settings(SettingsTopic::braking);
    register_vehicle_settings(SettingsTopic::launch);
    register_parking_setting();
    register_cruise_settings();
    engine_control::cruise_hud::register_layout(api, mod);
    api->publish_interface(mod, ENGINE_CONTROL_POLICY_INTERFACE, 1, &policy);

    const HANDLE worker = CreateThread(nullptr, 0, register_menu, nullptr, 0, nullptr);
    if (worker) CloseHandle(worker);
    else api->log(mod, "Could not start ANNA menu registration.");
    return 0;
}
