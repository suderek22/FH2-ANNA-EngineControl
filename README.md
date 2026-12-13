# FH2-ANNA Engine Control

**Version 0.5.8 · Forza Horizon 2 on Azimuth · Offline free roam**

Turn the engine off for a roadside stop, choose how early the automatic gearbox shifts, or set a cruising speed. Everything you use while driving is in **ANNA → Car → Engine Control**.

![Player controls. Use ANNA for ignition, drive modes and cruise. Use MODS for starter volume, cruise settings and optional skip downshifts.](docs/graphics/controls.png)

## What you can do in ANNA

| Menu | What it does |
| --- | --- |
| **Engine On / Engine Off** | Stop the engine while stationary. After a 1.5-second lockout, start it again while stopped or rolling. Supported cockpit displays and gauges follow the ignition, and the release DLL matches one of its 48 starter recordings to the installed engine. |
| **Drive Mode** | Choose **Sport**, **Normal**, **Eco**, or **Auto**. ANNA remembers your last selection. |
| **Engine Braking+** | Use Sport downshifts while braking in automatic. The selected drive mode resumes two seconds after you release the brake by default. |
| **Cruise Control** | Capture your current speed, use the signed **+ / −** rows to adjust the target, or select **Restore last speed**. Brake or select **Cruise On** to cancel. |

Cruise works in offline free roam from **18 km/h** (about **11 mph**). It can ease off the throttle on a downhill stretch. Use the brake when you need to slow down.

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
| **Cruise HUD indicator** | Show the icon and set speed beside the speedometer after preparing the local HUD. The icon is grey when idle and green when engaged. | On |
| **Skip gears on downshift** | Let the automatic gearbox go directly to a lower gear when another downshift would otherwise follow, such as 5th → 3rd. | Off |

The add-on creates `fh2-mods/FH2ANNAEngineControl.ini`. Close Azimuth before editing it. The default settings below include the INI-only hold time for Engine Braking+.

```ini
[Ignition]
SyncHeadlights=1

[DriveMode]
LastMode=Sport
AutoModeDropDelaySeconds=5
SkipDownshifts=0
EngineBrakingPlus=0
EngineBrakingHoldSeconds=2
```

## Requirements

- **Forza Horizon 2** for Azimuth on Windows, game build **1.0.0.64**.
- **Azimuth 1.0.4** and [FH2 Mod Platform 2.9.2 or newer](https://fh2mods.com/mods/fh2-mod-platform).
- **[FH2 ANNA](https://fh2mods.com/mods/fh2-anna)** with menu interface v4 or newer. The platform's `DWrite.dll` goes beside `azimuth.exe` and `FH2ANNA.dll` goes in `fh2-mods`. [FH2 ANNA installation guide](https://fh2mods.com/developers/docs/anna)

## Installation

1. Close Azimuth and extract the release ZIP.
2. Copy **`FH2ANNAEngineControl.dll`** into **`fh2-mods`**, beside `FH2ANNA.dll`.
3. Launch FH2 through Azimuth, enter offline free roam, and open **ANNA → Car → Engine Control**.

On update, replace the DLL in the same folder. Your INI and optional local assets are stored separately.

### Optional cruise HUD

The ZIP contains the add-on DLL, player instructions, and licence. The release DLL includes the starter audio. To add the optional cruise HUD, get the [HUD tool](tools/install_cruise_hud.py) and use your local FH2 files. In the examples below, replace the quoted placeholders with your own paths.

**Cruise speedometer badge.** Run this once before launching Azimuth. With NitroSystem enabled, add `--nitro-dll "<path to FnFNitro.dll>"` to preserve its gauge. Cruise still works from ANNA without the badge.

```powershell
python tools/install_cruise_hud.py "<FH2 Mount/media/UI.zip>" "<Azimuth folder>"
```

### Building with your own starter library

For a source build, use the local `GLB_Forzavista.bank` from FH3 Opus **1.0.125.0** and [vgmstream CLI](https://github.com/vgmstream/vgmstream/releases). The importer prepares the 48 cues and their matching profiles. Point CMake at that prepared directory to build them into the DLL. Source builds without the embed setting can still read the local library. FH2 uses its native audio when a matching cue is unavailable.

```powershell
python tools/import_fh3_startup.py "<FH3 GLB_Forzavista.bank>" "<vgmstream-cli.exe>" "<Azimuth folder>"
cmake -S . -B build "-DFH2_STARTER_LIBRARY=<Azimuth folder>/fh2-mods/FH2ANNAEngineControl"
```

Made by **suderek** · [MIT licence](LICENSE)
