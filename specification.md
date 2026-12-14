# FH2-ANNA Engine Control

## Overview

Engine Control is an add-on for the FH2-ANNA mod in Forza Horizon 2. It adds manual ignition control and four drive modes that change when the automatic gearbox shifts. Both features apply to the player-controlled car.

## ANNA controls

Add an **Engine Control** submenu to FH2-ANNA with these entries:

| Entry | Action |
| --- | --- |
| Engine | Show **Engine On** or **Engine Off**. Selecting the row requests the opposite state. |
| Drive Mode | Select **Eco**, **Normal**, **Sport**, or **Auto** and highlight the current selection. |

Show the engine state after the game confirms the command. If the command is unavailable or fails, keep the displayed state in sync with the car and retain the current label. With manual transmission selected, show that the drive mode applies when Automatic is enabled.

## Engine start and stop

- Allow stopping only when the car is stationary. Allow starting while stationary or rolling. Disable both actions during loading, cutscenes, or other sequences that take control of the car.
- Stopping the engine removes propulsion. Pressing the accelerator leaves the engine off until the player selects **Start Engine** or the game reinitializes the car.
- Starting the engine returns the car to its normal idle state. Subsequent acceleration uses the game's regular inputs and driving assists.
- Read ignition state from the active car. If the game respawns, resets, or replaces the car, refresh the displayed state from the new driving context.

## Drive modes

| Mode | Automatic upshifts | Automatic downshifts |
| --- | --- | --- |
| **Eco** | 50% of the stock threshold | 50% of the stock threshold |
| **Normal** | 75% of the stock threshold | 75% of the stock threshold |
| **Sport** | Stock threshold | Stock threshold |
| **Auto** | Use the active throttle band's threshold | Use the active throttle band's threshold |

Auto uses Eco below 60% throttle, Normal from 60% to below 80%, and Sport at 80% or higher. Eco moves to Normal after one continuous second in the Normal band. Sport engages immediately. Lower bands require throttle to stay below the relevant boundary for the duration specified by `[DriveMode] AutoModeDropDelaySeconds` in the INI file. The default is 5 seconds and the supported range is 3 to 10 seconds.

- Keep the stock speed and gear limits, kickdown behavior, and over-rev protection. Where a stock protection rule takes priority, let it determine the shift.
- Scale the stock thresholds for each gear and driving condition. Verify that adjacent gears do not repeatedly shift back and forth during ordinary driving.
- Apply a new mode on the next automatic shift decision. Selecting a mode does not directly command a gear change.
- With Manual or Manual with Clutch selected, the drive mode has no effect on shifting, clutch behavior, or existing transmission assists. Remember the selection and apply it when the player switches to Automatic.
- Default to **Sport** on first launch. Keep the selected mode across car changes and save it for the next launch. Apply it only when compatible automatic shift control is available for the active car.

## FH2-ANNA integration

Use FH2-ANNA's menu and input routing if the installed version exposes compatible extension points. Before implementation, verify how the supported FH2 build exposes the active car, ignition state, transmission setting, and automatic shift decisions. The specific APIs and supported build versions are open implementation decisions.

If ignition control is unavailable, disable the engine action. If automatic shift control is unavailable, use stock shift behavior and indicate that the drive mode is unavailable. Rebind to the active car after a swap or reset. On add-on unload, remove any shift override and release control of ignition back to the game.

## Acceptance criteria

1. With the car stopped, **Stop Engine** changes the displayed state to **Off** and accelerator input produces no engine propulsion. **Start Engine** restores idle and allows the car to drive.
2. While the car is moving, **Stop Engine** is unavailable. If the engine is already off and the restart delay has elapsed, **Start Engine** restores propulsion while the car is rolling.
3. On the same automatic car, verify 50%, 75%, and stock thresholds for Eco, Normal, and Sport during acceleration and deceleration. Actual shift events remain subject to the game's stock protections.
4. **Sport** reproduces the stock automatic shift schedule under the same test conditions. Test Eco and Normal on cars with different RPM ranges and verify that neither mode causes persistent gear hunting or invalid shifts.
5. Selecting any mode in Manual or Manual with Clutch leaves manual shifting and clutch behavior unaffected. Switching back to Automatic applies the selected mode.
6. After a car swap or respawn, the submenu reflects the active car's ignition state and the session's drive mode. If an integration capability is missing or the add-on unloads, the base ANNA menu and stock automatic shifting continue to work.

## Cruise control in 0.6.x

### ANNA controls

Under **Car → Engine Control → Cruise Control**, keep the existing engage, cancel, signed speed adjustment, and restore-last-speed actions. Add two rows:

| Entry | Action |
| --- | --- |
| **Adaptive Cruise Off / On** | Toggle adaptive following. Default to Off. Turning the option on leaves cruise idle until the driver engages it. Changing the option while driving with cruise engaged keeps the current set speed and switches the controller between fixed-speed and adaptive operation. |

Select **Following distance** in MODS. The three choices are **10 m / 33 ft**, **20 m / 66 ft**, and **30 m / 98 ft**. Save the selected distance in metres to `[CruiseControl] FollowingDistanceMeters` in the INI file. Default to 20 m.

Keep the existing shortcut bindings and single- and double-press behavior. A single press can cancel or resume cruise as before. A double press captures the current speed. When Adaptive Cruise is enabled, the set speed is the upper limit for following. The driver can change the set speed or distance while following. Keep the optional HUD and show the driver's set speed even when traffic makes the car travel slower.

### Following and stop-and-go

- Select the closest valid vehicle ahead in the player's projected driving path. Account for curves and heading so parallel traffic, oncoming vehicles, and cars the player is passing do not become targets. Use the gap between the vehicles rather than their center-to-center distance. Filter brief changes in target position to avoid hunting, while reacting promptly to a vehicle cutting in.
- Follow the lead vehicle up to the set speed and regulate the selected gap. Ease off the throttle first and ramp in service braking when coasting is insufficient. Allow a faster brake response for a close cut-in with a high closing speed. Coordinate throttle and braking so they do not fight each other. When the path is clear, return smoothly toward the set speed.
- As both cars slow below 30 km/h, gradually reduce the chosen gap toward 2 m. If the lead vehicle stops, bring the player's car to a full stop at that gap and hold it. Light the brake lamps when adaptive cruise applies the service brake. Resume automatically when a valid lead vehicle pulls away and the path ahead is clear. If the target disappears while stopped or its data becomes unreliable, keep the car stopped and require an explicit resume after the path and vehicle state can be verified. The minimum speed for a fresh cruise engagement does not apply to a stop and restart in an active following session.
- Manual throttle temporarily overrides the adaptive controller and keeps the set speed. Adaptive control resumes when the accelerator is released. Player brake input, ANNA cancel, or the configured shortcut cancel cruise immediately. Release mod-controlled inputs when cancelled, when the engine is switched off, or when the player loses control of the car. Cancel across resets, car swaps, and session changes. Keep the game's existing protections and driver inputs available.
- Remove the add-on's offline-only flag in the implementation. Allow adaptive following in online free roam when valid remote-player vehicle data is available. Read remote vehicle state only and apply throttle or braking only to the local player car. If remote vehicle data is stale, unavailable, or unsuitable for tracking during a follow, suspend the controller and require the driver to resume. When reliable tracking is unavailable at engagement, show that adaptive following is unavailable. Verify this separately from offline AI traffic support.

### Other changes in 0.6.x

- Add **Skip gears on upshift** to MODS, off by default, independently of **Skip gears on downshift**. In automatic transmission, allow a direct upshift when the active schedule would request another upshift immediately after the first. Respect the stock car and transmission limits. Manual and Manual with Clutch remain unaffected.
- Extend NitroSystem compatibility to **2.0.3** while retaining **2.0.2** support. Keep the cruise HUD embedded in the DLL. Verify the combined speedometer and NOS layout with analog and digital speedometers and verify shared **LB** behavior for a cruise tap, double tap, and nitro hold.

### Cruise acceptance criteria

1. With Adaptive Cruise off, verify conventional cruise, speed adjustments, shortcuts, HUD, and brake cancellation.
2. With Adaptive Cruise on and a clear road, verify that the car holds the set speed. Follow slower traffic and verify that the car settles near the selected gap without repeated throttle or brake surges. Check all three distance settings and both display unit systems.
3. Follow a car to a full stop, verify that the player's car stays stopped, then verify automatic pullaway after the lead car moves. Repeat with the lead car disappearing while stopped and verify that the player car does not pull away on its own.
4. Verify target selection through curves, adjacent-lane traffic, a cut-in, and when the lead vehicle leaves the driving path. Verify that manual braking cancels both during moving follow and while stopped.
5. Check offline traffic and online player vehicles separately. In online tests, verify safe handling of stale data and disconnects, and confirm inputs affect only the local car.
