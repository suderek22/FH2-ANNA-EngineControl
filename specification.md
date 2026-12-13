# FH2-ANNA Engine Control

## Overview

Engine Control is an add-on for the FH2-ANNA mod in Forza Horizon 2. It adds manual ignition control and three drive modes that change when the automatic gearbox shifts. Both features apply to the player-controlled car.

## ANNA controls

Add an **Engine Control** submenu to FH2-ANNA with these entries:

| Entry | Action |
| --- | --- |
| Engine | Show **On** or **Off** and offer **Start Engine** or **Stop Engine** as appropriate. |
| Drive Mode | Select **Eco**, **Normal**, or **Sport** and highlight the current selection. |

Show the engine state after the game confirms the command. If the command is unavailable or fails, keep the displayed state in sync with the car and show a short reason when available. With manual transmission selected, show that the drive mode applies when Automatic is enabled.

## Engine start and stop

- Allow stopping only when the car is stationary. Allow starting while stationary or rolling. Disable both actions during loading, cutscenes, or other sequences that take control of the car.
- Stopping the engine removes propulsion. Pressing the accelerator leaves the engine off until the player selects **Start Engine** or the game reinitializes the car.
- Starting the engine returns the car to its normal idle state. Subsequent acceleration uses the game's regular inputs and driving assists.
- Read ignition state from the active car. If the game respawns, resets, or replaces the car, refresh the displayed state from the new driving context.

## Drive modes

| Mode | Automatic upshifts | Automatic downshifts |
| --- | --- | --- |
| **Eco** | Shift up at lower RPM under comparable throttle and load. | Generally wait for lower RPM before downshifting. |
| **Normal** | Use the stock FH2 shift schedule. | Use the stock FH2 shift schedule. |
| **Sport** | Hold the current gear to higher RPM under comparable throttle and load. | Generally downshift at higher RPM to keep the engine in a higher RPM range. |

- Keep the stock speed and gear limits, kickdown behavior, and over-rev protection. Where a stock protection rule takes priority, let it determine the shift.
- Calibrate Eco and Sport relative to each car's stock shift schedule and usable RPM range. Exact thresholds are tuning values to validate in-game. Check that the upshift and downshift thresholds leave enough separation to avoid repeated shifts between the same two gears.
- Apply a new mode on the next automatic shift decision. Selecting a mode does not directly command a gear change.
- With Manual or Manual with Clutch selected, the drive mode has no effect on shifting, clutch behavior, or existing transmission assists. Remember the selection and apply it when the player switches to Automatic.
- Default to **Normal** when the add-on loads. Keep the selected mode during the session, including after car changes. Apply it only when compatible automatic shift control is available for the active car.

## FH2-ANNA integration

Use FH2-ANNA's menu and input routing if the installed version exposes compatible extension points. Before implementation, verify how the supported FH2 build exposes the active car, ignition state, transmission setting, and automatic shift decisions. The specific APIs and supported build versions are open implementation decisions.

If ignition control is unavailable, disable the engine action. If automatic shift control is unavailable, use stock shift behavior and indicate that the drive mode is unavailable. Rebind to the active car after a swap or reset. On add-on unload, remove any shift override and release control of ignition back to the game.

## Acceptance criteria

1. With the car stopped, **Stop Engine** changes the displayed state to **Off** and accelerator input produces no engine propulsion. **Start Engine** restores idle and allows the car to drive.
2. While the car is moving, **Stop Engine** is unavailable. If the engine is already off and the restart delay has elapsed, **Start Engine** restores propulsion while the car is rolling.
3. On the same car and gear pair, with comparable throttle and load outside stock protection overrides, recorded upshift RPM satisfies Eco < Normal < Sport. A controlled deceleration run shows the same ordering for downshift RPM where the modes are calibrated to differ.
4. **Normal** reproduces the stock automatic shift schedule under the same test conditions. Test Eco and Sport on cars with different RPM ranges and verify that neither mode causes persistent gear hunting or invalid shifts.
5. Selecting any mode in Manual or Manual with Clutch leaves manual shifting and clutch behavior unaffected. Switching back to Automatic applies the selected mode.
6. After a car swap or respawn, the submenu reflects the active car's ignition state and the session's drive mode. If an integration capability is missing or the add-on unloads, the base ANNA menu and stock automatic shifting continue to work.
