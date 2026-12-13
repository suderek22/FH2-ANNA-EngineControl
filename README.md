# FH2-ANNA Engine Control

An offline Forza Horizon 2 add-on for the FH2-ANNA **Car > Engine Control** menu. See the [specification](specification.md) for the intended in-game behavior.

## Development status

Version 0.5.6 adds optional automatic skip downshifts and shows the configured cruise speed steps in ANNA.

FH2 Mod Platform checks this repository's GitHub releases for updates. The Windows DLL embeds file and product version 0.5.6 and credits suderek in its version properties.

## Automatic shift modes

In offline driving, open **ANNA > Car > Engine Control > Drive Mode**. Sport keeps the stock automatic schedule. Normal uses 75% of each stock upshift and downshift RPM threshold, and Eco uses 50%. Sport is selected by default. Manual and Manual with Clutch use the game's original shift behavior. A selected mode takes effect when the game next evaluates an ordinary automatic shift.

Auto uses Eco below 60% throttle, Normal from 60% to below 80%, and Sport from 80% upward. It enters Normal from Eco after one continuous second in the Normal band. Sport engages immediately. It drops to a lower band after throttle has stayed below that boundary for the configured delay. Set `AutoModeDropDelaySeconds` under `[DriveMode]` in `fh2-mods/FH2ANNAEngineControl.ini`. The default is 5 seconds, and accepted values range from 3 to 10 seconds. Restart Azimuth after changing the delay.

Enable **Skip gears on downshift** under **Pause > MODS > YOUR MODS > FH2 ANNA Engine Control**, or set `SkipDownshifts=1` under `[DriveMode]` in the INI. It defaults to off. When FH2 requests a downshift, the add-on can choose a lower gear directly if the intermediate gear would still be below its downshift threshold. The target must pass the engine RPM and upshift checks.

## Ignition playtest

With the driving HUD enabled, stop on level ground in offline free roam. Open **ANNA > Car > Engine Control > Engine On**. The tachometer goes to zero and the local car receives zero engine torque. The car can still roll on a slope. Wait 1.5 seconds after shutdown, then select **Engine Off**. You can start the engine while the car is rolling. The starter sound and gauge animation run during a 650 ms cranking phase. FH2 starts its native engine audio while the recorded starter is still playing. Torque returns when the engine catches. The add-on releases the torque override if the local car or driving context changes.

Cockpit information displays wired to the native ignition flag turn off until the engine catches. The cockpit tachometer eases up from cranking speed to live RPM on startup. The fuel needle fades down on shutdown and rises during cranking. The starter cue comes from the local FH3 sound library when the installed engine can be matched. It suppresses the engine torque fed into the drivetrain while the engine is off and leaves the internal physics simulation running. The platform log records the commands and the first accelerator sample while off, including the number of torque calculations intercepted.

### FH3 Forzavista startup sound

The local library contains 48 distinct FH3 Opus 1.0.125.0 recordings. The add-on resolves the active car's installed engine and displacement parts against FH2's resolved database file in read-only mode. Selection favors the same cylinder count, then weighs displacement and vehicle model year. Rotary engines use a rotary cue. Car packs and swapped engines use the same matcher when their game database records supply the required metadata. Missing metadata or a missing library falls back to native FH2 audio.

The log reports the resolved parts, engine specs, and chosen cue. The add-on checks the active driving setup on the HUD and again when cranking begins. The game audio stays in the test installation under fh2-mods/FH2ANNAEngineControl. Run tools/import_fh3_startup.py with the local GLB_Forzavista.bank, the vgmstream-cli executable, and the FH2 Azimuth folder.

Change **Starter volume** under **Pause > MODS > YOUR MODS > FH2 ANNA Engine Control**. It applies to the next recorded starter cue and saves to `fh2-mods/FH2ANNAEngineControl.ini`. You can edit the INI directly while Azimuth is closed. Use 0 to mute the recordings or 1 for full volume.

```ini
[Audio]
StarterVolume=0.2

[DriveMode]
AutoModeDropDelaySeconds=5
```

## Cruise control playtest

In offline free roam, open **ANNA > Car > Engine Control > Cruise Control** while driving at least 18 km/h (about 11 mph). Turn cruise on to capture current speed. Adjust the target using the signed speed-step rows, such as **+5 km/h** and **-5 km/h**. Press the brake or select **Cruise On** again to cancel and remember the target. **Restore last speed** resumes that target.

**Cruise speed step** and **Cruise shortcut** are on the mod's **YOUR MODS** page. The shortcut is off by default. Choose LS, RS, LB, or Back. Press once to resume, engage, or cancel. Press twice within 350 ms to activate cruise at your current speed or retarget it while active. A single press takes effect after the double-press window. FH2 still receives the chosen button, so any action assigned to it remains active. The playtest supports throttle-only speed control. The [cruise control implementation plan](cruise-control-plan.md) documents the driving behavior.

### Cruise HUD indicator

Use **Cruise HUD indicator** on the mod's **YOUR MODS** page. The icon sits below the assist indicators on the analog dial and at the upper-left of the digital speedometer. It is light grey when cruise is off. When cruise is active, it lights up and shows the set speed in the speedometer's units.

Prepare the local speedometer control once before launching Azimuth. Run `tools/install_cruise_hud.py` with your local FH2 `Mount/media/UI.zip` and Azimuth folder. If NitroSystem is enabled, also pass `--nitro-dll` with the local `fh2-mods/FnFNitro.dll` so the prepared control includes its gauge. Repeat when changing the NitroSystem installation. Cruise remains usable through ANNA when the local control is absent.

## Game integration notes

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
