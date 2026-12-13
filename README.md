# FH2-ANNA Engine Control

An offline Forza Horizon 2 add-on for the FH2-ANNA **Car > Engine Control** menu. See the [specification](specification.md) for the intended in-game behavior.

## Development status

Version 0.3.0 adds playable automatic shift modes on the supported FH2 Azimuth build.

FH2 Mod Platform checks this repository's GitHub releases for updates. The Windows DLL embeds file and product version 0.3.0 and credits suderek in its version properties.

## Automatic shift modes

In offline driving, open **ANNA > Car > Engine Control > Drive Mode**. Sport keeps the stock automatic schedule. Normal uses 75% of each stock upshift and downshift RPM threshold, and Eco uses 50%. Normal is selected by default. Manual and Manual with Clutch use the game's original shift behavior. A selected mode takes effect when the game next evaluates an ordinary automatic shift.

## Ignition playtest

With the driving HUD enabled, stop on level ground in offline free roam. Open **ANNA > Car > Engine Control > Engine On - Stop Engine**. The tachometer goes to zero and the local car receives zero engine torque. The car can still roll on a slope. Wait 1.5 seconds after shutdown, then select **Engine Off - Start Engine**. You can start the engine while the car is rolling. The starter sound and gauge animation run during a 650 ms cranking phase. FH2 starts its native engine audio while the recorded starter is still playing. Torque returns when the engine catches. The add-on releases the torque override if the local car or driving context changes.

Cockpit information displays wired to the native ignition flag turn off until the engine catches. The cockpit tachometer eases up from cranking speed to live RPM on startup. The fuel needle fades down on shutdown and rises during cranking. The starter cue comes from the local FH3 sound library when the installed engine can be matched. It suppresses the engine torque fed into the drivetrain while the engine is off and leaves the internal physics simulation running. The platform log records the commands and the first accelerator sample while off, including the number of torque calculations intercepted.

### FH3 Forzavista startup sound

The local library contains 48 distinct FH3 Opus 1.0.125.0 recordings. The add-on resolves the active car's installed engine and displacement parts against FH2's resolved database file in read-only mode. Selection favors the same cylinder count, then weighs displacement and vehicle model year. Rotary engines use a rotary cue. Car packs and swapped engines use the same matcher when their game database records supply the required metadata. Missing metadata or a missing library falls back to native FH2 audio.

The log reports the resolved parts, engine specs, and chosen cue. The add-on checks the active driving setup on the HUD and again when cranking begins. The game audio stays in the test installation under fh2-mods/FH2ANNAEngineControl. Run tools/import_fh3_startup.py with the local GLB_Forzavista.bank, the vgmstream-cli executable, and the FH2 Azimuth folder.

Starter volume is set in `fh2-mods/FH2ANNAEngineControl.ini`. The add-on creates the file on first run. Restart Azimuth after editing it. The setting controls only the recorded starter cues. Use 0 to mute them or 1 for full volume.

```ini
[Audio]
StarterVolume=0.5
```

## Read-only game diagnostics

In offline free roam on the supported Azimuth game build, choose **Car > Engine Control > Record Car Sample**. The platform log records RPM, redline, limiter, speed, throttle, raw gear, and a raw engine presentation flag for the active local car. The diagnostic only appears when the executable fingerprint and getter signatures match.

For a shift run, choose **Record Shift Trace (30 s)**, close ANNA, then accelerate or slow down in free roam. The log shows consecutive HUD samples around each observed gear change, including RPM, speed, throttle, and the time between samples. The trace header records the local profile's raw Main/Shifting value, redline, and limiter. Compare the raw value with the selected difficulty setting for each run. A value of -1 indicates an unavailable read. The profile value alone cannot identify event overrides. When the native automatic adapter is active, each logged gear change also includes the stock and scaled RPM thresholds for the previous gear. Choose **Stop Shift Trace** to end a run early.

A car sample includes the raw physics RPM and engine presentation flag. During the ignition playtest the tachometer displays zero while the underlying physics RPM is still available in the diagnostic.

### Findings from the test installation

Five FH2 free-roam snapshots captured raw gears 3 through 5 and 4,151-5,055 RPM. The engine presentation flag was 1 in every sample. These were manual snapshots between gear changes, so they show the telemetry working and leave the exact shift thresholds and the transmission setting undetermined.

The FH3 Forzavista audio bank and FMOD string table contain dedicated startup events such as `E92M3/AV_STARTUP`. The FH2 FMOD string table examined contained no matching `AV_STARTUP` entries. Both executables pass `GameInputs:EngineStart` to the car animation graph. FH3's Forzavista startup assets are a reference for presentation. The ignition playtest uses FH2's engine audio and torque paths and preserves the native car state for cockpit accessories.

Both executables also register the physics settings `ShiftRPMScaleAutomaticTrans` and `FullThrottleShiftDownSafetyScale`. The shift adapter uses the runtime per-gear upshift and downshift comparisons in the local car's automatic transmission path.

## Build and test

Build for Windows x64 using CMake 3.21+ and a Windows C++ toolchain. CMake fetches pinned FH2-ANNA and FH2 Mod Platform headers.

```powershell
cmake -S . -B build
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
cmake --install build --config Release --prefix dist
```

The install step writes `dist/fh2-mods/FH2ANNAEngineControl.dll`. The add-on targets FH2 Mod Platform 2.9.2 or newer and requires FH2-ANNA's menu interface v4 or newer. Use `-DBUILD_FH2_ADDON=OFF` for a policy-only build.

## Game adapter

The two versioned platform interfaces are declared in [game_interface.hpp](src/game_interface.hpp). The adapter publishes the game interface by the end of its initialization. ANNA calls it on the game thread to read the active car, check whether ignition can change, and request a change. The adapter must recheck the active driving context for either command and require the car to be stationary for shutdown.

The adapter calls the policy interface at ordinary automatic shift decisions with the current stock RPM thresholds. It retains responsibility for stock kickdown, protection rules, and other special decisions. The adapter scales both thresholds by 0.50 in Eco, 0.75 in Normal, and 1.00 in Sport. Manual and Manual with Clutch use the original thresholds.
