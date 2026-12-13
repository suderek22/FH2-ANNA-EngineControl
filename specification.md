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
- Default to **Sport** when the add-on loads. Keep the selected mode during the session, including after car changes. Apply it only when compatible automatic shift control is available for the active car.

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
