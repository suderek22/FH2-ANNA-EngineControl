# FH2-ANNA Engine Control

**Version 0.8.0 · Forza Horizon 2 on Azimuth · Offline free roam**

Turn the engine off for a roadside stop, choose how early the automatic gearbox shifts, or use adaptive cruise to follow traffic. The add-on also includes parking sensors, Launch Control, Neutral, and manual wipers. Open the driving controls in **ANNA → Car → Engine Control**.

![Player controls. Use ANNA for ignition, drive modes and cruise. Use MODS for starter volume, cruise settings and optional gear skipping.](docs/graphics/controls.png)

## What you can do in ANNA

| Menu | What it does |
| --- | --- |
| **Engine On / Engine Off** | Stop the engine while stationary. After a 1.5-second lockout, start it again while stopped or rolling. Supported cockpit displays and gauges follow the ignition, and the release DLL matches one of its 48 starter recordings to the installed engine. |
| **Wipers** | Cycle **Auto / Off / Low / High** from the Engine Control menu. Off lets the blades finish their current sweep and leaves new rain on the windscreen. |
| **Drive Mode** | Choose **Sport**, **Normal**, **Eco**, or **Auto**. ANNA remembers your last selection. |
| **Engine Braking+** | Use Sport downshifts while braking in automatic. The selected drive mode resumes two seconds after you release the brake by default. |
| **Cruise Control** | Capture your current speed, use the signed **+ / −** rows to adjust the target, or select **Restore last speed**. Brake or select **Cruise On** to cancel. |

Engage cruise in offline free roam from **18 km/h** (about **11 mph**). With Adaptive Cruise off, cruise eases off the throttle when needed. Use the brake to slow down on steep descents.
Vehicle controls continue sampling with the game's HUD disabled. Opening a menu pauses cruise control without discarding its target; it resumes when you return to driving. Braking still cancels cruise.
When NitroSystem already owns the speedometer layout, Engine Control preserves its HUD and adds the cruise indicator to NitroSystem's layout.

### Follow traffic with Adaptive Cruise

![Adaptive Cruise target gaps. The 10, 20, and 30 m presets taper below 30 km/h and converge at 2 m when stopped.](docs/graphics/adaptive-cruise.png)

The graph uses the higher speed of the two cars to show when the gap starts to shrink.

In **ANNA → Car → Engine Control → Cruise Control**, switch **Adaptive Cruise** on. Engage cruise as usual. If cruise is already active, switching to adaptive keeps your set speed. Adaptive following is off by default and works with automatic transmission in offline free roam. In Manual and Manual with Clutch, cruise holds your set speed using standard cruise even when Adaptive Cruise is selected.

Your set speed remains the upper limit. With a vehicle ahead, adaptive cruise eases off the throttle or brakes to follow it. Brake lights come on when the system brakes. Choose a **10, 20, or 30 m** gap in MODS. As both cars slow below **30 km/h**, the target gap narrows gradually toward **2 m** at a full stop. The car can hold at a stop and pull away when it can track the lead vehicle moving again.

Press the accelerator to take over temporarily. Release it to resume adaptive control at the saved set speed. Press the brake to cancel cruise.

### Choose a drive mode

![Eco uses 50% of stock shift points, Normal 75%, and Sport 100%. Auto selects Eco below 60% throttle, Normal from 60% to below 80%, and Sport at 80% or higher.](docs/graphics/drive-modes.png)

**Sport** is the default on first launch and uses FH2's stock automatic shift points. Your last selection is restored on the next launch. **Normal** uses **75%** and **Eco** uses **50%** of stock for both upshifts and downshifts. Drive modes change shift points in Automatic only.

In **Auto**, a brief tap in the Normal band keeps you in Eco. Hold 60–79% throttle for a second to enter Normal, or reach 80% to enter Sport immediately. Dropping to a lower mode requires staying below its boundary for **5 seconds** by default. Change the delay to **3–10 seconds** in the INI.

### Use the cruise shortcut

![A single press resumes, engages, or cancels cruise. A double press sets the current speed. Braking cancels cruise.](docs/graphics/cruise-shortcut.png)

Bind **Left Stick click**, **Right Stick click**, **LB**, or **Back** from MODS. A **single press** cancels active cruise, resumes the previous target, or captures the current speed on first use. A **double press** within 350 ms sets the current speed, including while cruise is already active. The original FH2 action assigned to the button still works.

## Parking and launch assists

### Parking Sensors

![Parking sensor activation. Select Reverse to arm. In All mode the front sensors stay active in first gear up to 15 km/h. Going faster disarms the sensors until Reverse is selected again.](docs/graphics/parking-sensors.png)

**Rear** warns behind the car in reverse. **All** checks both ends in reverse and keeps the front sensors available in first gear after you reverse. The sensors detect vehicles and solid terrain such as walls and barriers, and the beeps come from the end of the car that detected the obstacle. Above **15 km/h (about 9 mph)** the sensors switch off until you select Reverse at parking speed again.

### Launch Control

![Example launch targets of 2,300 RPM for a 5,000 RPM limit, 3,220 RPM for 7,000 RPM, and 4,140 RPM for 9,000 RPM.](docs/graphics/launch-control.png)

**Launch Control** is on by default and can be changed in MODS. Hold the brake and accelerator in first gear while stopped. In **Manual with Clutch**, hold the clutch as well. The mod controls throttle to hold RPM near **46% of the lower of the redline and rev limiter**. Release the brake, or the clutch in Manual with Clutch, to release the RPM hold. The optional dashboard notification appears when Launch Control arms.

### Neutral and manual reverse selection

Enable **Neutral gear** to shift through **Reverse / Neutral / first** in Manual and Manual with Clutch, or **Reverse / Neutral / Drive** in Automatic. Neutral lets you coast and rev freely. Enable **Manual Reverse in Automatic** if you want to use your usual shift buttons to select Reverse and return to Drive in Automatic.

## What you can change in MODS

Open **Pause / MODS / YOUR MODS / FH2 ANNA Engine Control**.

| Setting | What it changes | Default |
| --- | --- | --- |
| **Starter volume** | Volume of the starter recordings built into the release DLL. | 20% |
| **Headlights follow ignition** | Headlights that were on at shutdown go dark and come back on at restart. | On |
| **Radio follows ignition** | Turns off the radio at shutdown and restores the last station when the engine starts. | On |
| **Steering Memory** | Holds the steering angle with the engine off. You can still steer at 30% of the normal adjustment rate. | On |
| **Skip gears on downshift / upshift** | Allow separate automatic gear-skipping options in each direction. | Off |
| **Manual Reverse in Automatic** | Use shift buttons to move between Drive and Reverse in Automatic. | Off |
| **Neutral gear** | Add Neutral between Reverse and first gear or Drive. | Off |
| **Engine Braking+** | Keep the Sport shift schedule while braking and briefly after brake release. | Off |
| **Emergency Stop Signal** | Flash the brake lights during emergency braking on eligible cars. The default cutoff applies to cars made after 2005. | On |
| **Hazards after emergency stop** | Flash the hazards automatically after a qualifying emergency stop. | On |
| **Launch Control** | Hold a launch RPM while stopped in first. | On |
| **Launch Control notification** | Show a dashboard notification when Launch Control arms. | On |
| **Parking Sensors** | Choose Off, Rear, or All. | Off |
| **Cruise speed step** | Choose 2, 5, or 10 km/h, or 1, 3, or 5 mph. ANNA shows the step in the game's units. | 5 km/h or 3 mph |
| **Cruise shortcut** | Choose the controller button for single-press and double-press cruise actions. | Off |
| **Adaptive cruise following distance** | Choose 10, 20, or 30 m (33, 66, or 98 ft). | 20 m |
| **Cruise HUD indicator** | Show the icon and set speed beside the speedometer. The icon is grey when idle and green when engaged. | On |

The add-on creates `fh2-mods/FH2ANNAEngineControl.ini`. Close Azimuth before editing it. These INI-only settings control the Auto mode delay, the Engine Braking+ hold, and the minimum model year for Emergency Stop Signal.

```ini
[DriveMode]
AutoModeDropDelaySeconds=5
EngineBrakingHoldSeconds=2

[Braking]
EmergencyAfterModelYear=2005
```

ANNA and MODS follow the game's language, including Japanese, Korean, and Traditional Chinese.

## Requirements

- **Forza Horizon 2** for Azimuth on Windows, game build **1.0.0.64**.
- **Azimuth 1.0.4** and [FH2 Mod Platform 2.9.3 or newer](https://fh2mods.com/mods/fh2-mod-platform).
- **[FH2 ANNA](https://fh2mods.com/mods/fh2-anna)** with menu interface v4 or newer. The platform's `DWrite.dll` goes beside `azimuth.exe` and `FH2ANNA.dll` goes in `fh2-mods`. [FH2 ANNA installation guide](https://fh2mods.com/developers/docs/anna)

## Installation

1. Close Azimuth and extract the release ZIP.
2. Copy **`FH2ANNAEngineControl.dll`** into **`fh2-mods`**, beside `FH2ANNA.dll`.
3. Launch FH2 through Azimuth, enter offline free roam, and open **ANNA → Car → Engine Control**.

On update, replace the DLL in the same folder. Your INI is stored separately.

The DLL includes the starter audio and cruise HUD badge. No separate HUD installation is needed.

### NitroSystem compatibility

With NitroSystem 2.0.2, 2.0.3, or 2.1.0 installed, the cruise badge and NOS gauge share the speedometer,
including NitroSystem's selected HUD theme. Restart after changing that theme. Depending on startup
order, the platform log may report that NitroSystem could not replace the combined speedometer, or
that Engine Control combined its badge with NitroSystem's existing layout.

When NitroSystem and the cruise shortcut both use **LB**, a single or double tap controls cruise.
Hold LB for **0.5 seconds** to activate NOS. Other bindings keep their usual behavior. Shared LB
is supported with NitroSystem 2.0.2 and 2.0.3. If it is unavailable, check `platform.log` and assign different buttons.

### Building with your own starter library

For a source build, use the local `GLB_Forzavista.bank` from FH3 Opus **1.0.125.0** and [vgmstream CLI](https://github.com/vgmstream/vgmstream/releases). The importer prepares the 48 cues and their matching profiles. Point CMake at that prepared directory to build them into the DLL. Source builds without the embed setting can still read the local library. FH2 uses its native audio when a matching cue is unavailable.

```powershell
python tools/import_fh3_startup.py "<FH3 GLB_Forzavista.bank>" "<vgmstream-cli.exe>" "<Azimuth folder>"
cmake -S . -B build "-DFH2_STARTER_LIBRARY=<Azimuth folder>/fh2-mods/FH2ANNAEngineControl"
```

Made by **suderek** · [MIT licence](LICENSE)
