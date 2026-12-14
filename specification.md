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

## 0.7.0 vehicle controls and assists

Use these features on the active player-controlled car in free roam. Bind to the new car after a swap or reset. Release temporary controls and clear transient state on session changes, when the car stops accepting player input, or when the add-on unloads. Each feature must fall back to the game's behavior when its required capability is unavailable. Verify offline behavior first and validate each feature separately before enabling it in online free roam.

### Emergency Stop Signal

- Add **Emergency Stop Signal** to MODS. Default **On**. Also expose **Hazards after emergency stop**, default **On**, as a separate option that applies only when Emergency Stop Signal is enabled.
- Persist both settings in the INI. Add an INI-only cutoff year, default **2005**. With the default cutoff, cars from **2006 onward** qualify. Setting the year to **0** allows all model years. Use the selected car's model year, including modded cars with valid year data. When the cutoff is active and the year is unknown, leave the feature inactive.
- During emergency braking, rapidly flash the eligible car's brake lamps through the native light output. Detect an emergency using sustained hard service braking and measured deceleration above a minimum road speed. Consider both driver and adaptive cruise brake requests. Tune the thresholds and flash cadence in-game. Ordinary braking, parking manoeuvres, and a stopped car holding its brakes use steady native lamps.
- End flashing when the emergency ends or the car stops. If the hazard option is enabled and the car comes to a full stop as part of that braking event, turn on the native hazards. Turn the hazards this feature activated off when the car moves away or the driver manually changes their state. Preserve hazards the driver already had on, and leave normal indicators and brake lamps under the game's control outside the event.
- Verify that a hard stop flashes the brake lamps on a 2006-or-newer car at the default cutoff, including with the headlights on. Check a 2005 car, normal braking, a hard slowdown that ends without stopping, and the optional hazard handoff after a full stop.

### Neutral

- Add **Neutral gear** to MODS. Default **Off** and persist the choice in the INI. When enabled on a supported car, include **N** in the gear roster.
- Find the game's native neutral state, shift requests, gear indexing, and HUD bindings. Verify the existing Neutral swatchbins and use the native **N** indicator in both analog and digital HUDs. Confirm this on the supported game build before exposing the setting as available.
- Neutral disconnects engine torque from the driven wheels. The engine can idle or rev while the car coasts, and the service brake still works. Enter Neutral only through a deliberate driver selection. In Automatic, keep the car in Neutral until the driver deliberately selects a drive gear. Preserve the game's reverse and forward gear protections and suspend cruise and launch control while Neutral is selected.
- Verify deliberate selection of **N** and return to drive in Automatic, Manual, and Manual with Clutch where supported. Test stationary and rolling selection, free revving, braking, and the HUD indicator. With Neutral disabled, verify the stock gear roster and shift sequence.

### Manual Reverse selection in Automatic

- Add **Manual Reverse in Automatic** to MODS and persist it in the INI. Default **Off**.
- When enabled, use the driver's configured manual shift-down and shift-up controls to move between Drive and Reverse. When **Neutral gear** is enabled, the sequence is Drive, Neutral, Reverse on shift-down and the reverse sequence on shift-up.
- The accelerator and brake no longer select forward or reverse automatically in this mode. Forward gear changes still follow the automatic schedule. Only accept direction changes near a standstill, and retain the current selection on an invalid request. A held button issues one selection per press. Manual and Manual with Clutch keep their existing controls.
- Verify both directions with Neutral enabled and disabled, remapped shift controls, a held button, and attempted reversal while moving. Check that the normal automatic shift schedule and both manual transmission modes still work.

### Parking Sensors

- Add **Parking Sensors** to MODS with **Off**, **Rear**, and **All**. Default **Off** and persist the selection in the INI. Rear mode works in Reverse up to 15 km/h. All adds the front zone in Reverse and keeps it available in first gear after selecting Reverse. Exceeding 15 km/h or leaving the car disarms the sensors. The driver must select Reverse at parking speed to rearm them.
- Use the car's dimensions and heading to detect obstacles near its bumpers. The beeps start within sensing range, repeat faster as clearance decreases, and become continuous at very short range. Filter brief detections and use separate front and rear zones. Ignore the player's own car, the road surface, and obstacles outside the relevant zone.
- Use the game's 3D audio engine with emitters at the front and rear bumpers. Evaluate native sounds first, then use a suitable licensed or original parking-sensor beep if needed. The sound should be distinct from game UI sounds and follow the car, with the correct front or rear location in the mix.
- Verify the three settings while reversing toward a wall or car. In All, verify the front zone, including when moving forward during the manoeuvre. Verify spatial placement in cockpit and chase view and silence with no obstacle, outside parking speeds, and after leaving the manoeuvre.

### Radio Off

- Add **Radio follows ignition** to MODS. Default **On** and persist the option in the INI.
- After confirmed engine shutdown, remember the playing station and switch the radio to the game's Off state. After a successful restart, tune back to that station if it is still available. If the radio was already off, leave it off. If the driver changed the radio while the engine was off, respect the driver's choice.
- Scope the remembered station to the ignition cycle and discard it on car or session changes. Restore the station through the game's radio controls. Verify stock and custom stations, FH2 Radio Wheel, and a failed or delayed restart. With the option off, ignition leaves the radio as the driver set it.

### Wiper Control

- Add **Wipers** under **ANNA → Car → Engine Control**. Default **Auto**. Offer **Auto**, **Off**, **Low**, and **High**, with additional positions only if the car exposes distinct native speeds. Show the selected mode in ANNA.
- Auto uses the game's rain response. Off keeps the wipers parked even in rain. Low and High run the requested speed on supported cars in wet or dry conditions. Use the native animation, park position, and sound where supported. Return control of the wipers to the weather system immediately when selecting Auto.
- Verify in changing weather, in cockpit and chase view. Check that Off works in rain, the supported manual speeds differ, and Auto restores the weather response. Re-evaluate the available modes on a car swap and hide unsupported commands.

### Launch Control

- Add optional **Launch Control** in MODS, default **On**, with a separate **Launch Control notification** toggle, default **On** when the feature is enabled. Show the optional notification in the native dashboard or HUD style. Localize the status text.
- Arm only with a running engine, a stationary car, a valid forward launch gear, and the driver holding the brake. The driver requests launch RPM with the accelerator while holding the brake. Use a target derived from the active engine and its rev limits, with calibration for individual vehicles or powertrains. Revalidate the target after vehicle changes or engine swaps. If a valid target cannot be determined, leave launch control unavailable for that car.
- Hold the launch RPM while the activation conditions are met. Release the hold when the driver releases the brake to launch. Adaptive cruise, Neutral, Reverse, loss of a valid gear, or lifting off the accelerator cancel arming. In Manual with Clutch, also hold the clutch while arming. Releasing either the brake or clutch ends the RPM hold. The driver controls clutch engagement throughout the launch. Retain the game's traction assists and rev protections.
- Verify distinct targets on cars with different engines, a launch after brake release, cancellation before launch, and any available native-style notification. Verify that ordinary starts remain unchanged with the feature disabled.

### Steering Memory

- Add **Steering Memory** to MODS. Default **On** and persist the option in the INI.
- When the engine shuts down, retain the front-wheel steering angle. A centred or released controller stick leaves the wheels where they are. Deliberate steering input can move the wheels in either direction, including back toward centre, at **30% of the normal steering rate**. Keep the vehicle's normal steering angle limits.
- Restore normal steering response on successful engine restart and clear the remembered angle on a car swap, reset, or feature disable. Use the applied steering angle so the front-wheel animation and vehicle steering agree if the car rolls with the engine off.
- Verify with the wheels turned both ways, centred controller input, and movement toward and away from centre. Compare the rate with the engine running, verify behavior while rolling, and confirm that switching the option Off restores stock steering behavior.
