# FH2-ANNA Engine Control

**Version 0.6.3 · Forza Horizon 2 on Azimuth · Offline free roam**

Turn the engine off for a roadside stop, choose how early the automatic gearbox shifts, or use adaptive cruise to follow traffic. Everything you use while driving is in **ANNA → Car → Engine Control**.

![Player controls. Use ANNA for ignition, drive modes and cruise. Use MODS for starter volume, cruise settings and optional gear skipping.](docs/graphics/controls.png)

## What you can do in ANNA

| Menu | What it does |
| --- | --- |
| **Engine On / Engine Off** | Stop the engine while stationary. After a 1.5-second lockout, start it again while stopped or rolling. Supported cockpit displays and gauges follow the ignition, and the release DLL matches one of its 48 starter recordings to the installed engine. |
| **Drive Mode** | Choose **Sport**, **Normal**, **Eco**, or **Auto**. ANNA remembers your last selection. |
| **Engine Braking+** | Use Sport downshifts while braking in automatic. The selected drive mode resumes two seconds after you release the brake by default. |
| **Cruise Control** | Capture your current speed, use the signed **+ / −** rows to adjust the target, or select **Restore last speed**. Brake or select **Cruise On** to cancel. |

Engage cruise in offline free roam from **18 km/h** (about **11 mph**). With Adaptive Cruise off, cruise eases off the throttle when needed. Use the brake to slow down on steep descents.

### Follow traffic with Adaptive Cruise

![Adaptive Cruise target gaps. The 10, 20, and 30 m presets taper below 30 km/h and converge at 2 m when stopped.](docs/graphics/adaptive-cruise.png)

The graph uses the higher speed of the two cars to show when the gap starts to shrink.

In **ANNA → Car → Engine Control → Cruise Control**, switch **Adaptive Cruise** on. Engage cruise as usual. If cruise is already active, switching to adaptive keeps your set speed. Adaptive following is off by default and works with automatic transmission in offline free roam.

Your set speed remains the upper limit. With a vehicle ahead, adaptive cruise eases off the throttle or brakes to follow it. Brake lights come on when the system brakes. Choose a **10, 20, or 30 m** gap in MODS. As both cars slow below **30 km/h**, the target gap narrows gradually toward **2 m** at a full stop. The car can hold at a stop and pull away when it can track the lead vehicle moving again.

Press the accelerator to take over temporarily. Release it to resume adaptive control at the saved set speed. Press the brake to cancel cruise.

### Choose a drive mode

![Eco uses 50% of stock shift points, Normal 75%, and Sport 100%. Auto selects Eco below 60% throttle, Normal from 60% to below 80%, and Sport at 80% or higher.](docs/graphics/drive-modes.png)

**Sport** is the default on first launch and uses FH2's stock automatic shift points. Your last selection is restored on the next launch. **Normal** uses **75%** and **Eco** uses **50%** of stock for both upshifts and downshifts. Manual and Manual with Clutch keep their original shifting behavior.

In **Auto**, a brief tap in the Normal band keeps you in Eco. Hold 60–79% throttle for a second to enter Normal, or reach 80% to enter Sport immediately. Dropping to a lower mode requires staying below its boundary for **5 seconds** by default. Change the delay to **3–10 seconds** in the INI.

### Use the cruise shortcut

![A single press resumes, engages, or cancels cruise. A double press sets the current speed. Braking cancels cruise.](docs/graphics/cruise-shortcut.png)

Bind **Left Stick click**, **Right Stick click**, **LB**, or **Back** from MODS. A **single press** cancels active cruise, resumes the previous target, or captures the current speed on first use. A **double press** within 350 ms sets the current speed, including while cruise is already active. The original FH2 action assigned to the button still works.

## What you can change in MODS

Open **Pause → MODS → YOUR MODS → FH2 ANNA Engine Control**.

| Setting | What it changes | Default |
| --- | --- | --- |
| **Headlights follow ignition** | Headlights that were on at shutdown go dark and come back on at restart. | On |
| **Engine Braking+** | Keep the Sport shift schedule while braking and briefly after brake release. | Off |
| **Starter volume** | Volume of the starter recordings built into the release DLL. | 20% |
| **Cruise speed step** | Choose 2, 5, or 10 km/h, or 1, 3, or 5 mph. ANNA shows the step in the game's units. | 5 km/h or 3 mph |
| **Cruise shortcut** | Choose the controller button for single-press and double-press cruise actions. | Off |
| **Cruise HUD indicator** | Show the icon and set speed beside the speedometer. The icon is grey when idle and green when engaged. | On |
| **Adaptive cruise following distance** | Choose 10, 20, or 30 m (33, 66, or 98 ft). | 20 m |
| **Skip gears on upshift** | Let the automatic gearbox go directly to a higher gear when another upshift would otherwise follow. | Off |
| **Skip gears on downshift** | Let the automatic gearbox go directly to a lower gear when another downshift would otherwise follow, such as 5th → 3rd. | Off |

The add-on creates `fh2-mods/FH2ANNAEngineControl.ini`. Close Azimuth before editing it. The default settings below include the INI-only hold time for Engine Braking+.

```ini
[Ignition]
SyncHeadlights=1

[DriveMode]
LastMode=Sport
AutoModeDropDelaySeconds=5
SkipDownshifts=0
SkipUpshifts=0
EngineBrakingPlus=0
EngineBrakingHoldSeconds=2

[CruiseControl]
FollowingDistanceMeters=20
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

With NitroSystem 2.0.2 or 2.0.3 installed, the cruise badge and NOS gauge share the speedometer, including
NitroSystem's selected HUD theme. Restart after changing that theme. The platform log may report
that NitroSystem could not replace the speedometer because Engine Control supplies the combined layout.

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
