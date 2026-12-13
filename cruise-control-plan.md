# Cruise control implementation plan

## Playtest status

Version 0.5.0 adds the ANNA cruise control, throttle and brake integration, speed-step presets, and selectable shortcut. The shortcut currently shares its button with the game's original action. The anchored HUD indicator and exclusive handling for conflicting shortcuts remain follow-up work.

## ANNA controls

Add **Cruise Control** alongside ignition and drive modes under **ANNA > Car > Engine Control**. Reuse this add-on and its existing offline driving context.

| Row | Behavior |
| --- | --- |
| **Cruise Off / Cruise On** | Turn cruise on at the current vehicle speed, or turn it off and remember the set speed. |
| **Increase set speed** and **Decrease set speed** | Show the current set speed and adjust it by the configured step. Enable these rows while cruise is active. |
| **Restore last speed** | Engage or retarget cruise to the previous saved setting. Disable this action until a setting has been saved. |

Keep the active target separate from the previous saved target. Engaging at the current speed must leave the previous target available to restore while cruise is active. On brake cancellation or manual deactivation, save the active target for the next resume. Keep it across ANNA menu closes and pause during the driving session. Start each launch with cruise off.

## MODS settings and controller

- **Cruise speed step** offers **2, 5, or 10 km/h** in metric and **1, 3, or 5 mph** in imperial. Store the selected step as a preset, default to the middle option, and use the exact step for the active unit system.
- **Cruise shortcut** offers **Off**, **LS (Left Stick)**, **RS (Right Stick)**, **LB**, and **Back**. Start with **Off**. Use the digital stick clicks and apply only one action per press.
- When the shortcut is pressed with cruise active, deactivate it. With cruise inactive, resume the saved target if one exists. On the first use, engage at the current speed. Brake input takes priority over a shortcut press on the same frame.
- Feed the shortcut into the game-thread cruise state, and accept it only during compatible driving. Test what LS, RS, LB, and Back do with each supported FH2 controller preset. For conflicting bindings, verify selective interception in free roam before exposing them. Preserve normal accelerator and menu input. The pad interface reports these digital buttons. Verify any required conflict handling separately at the game input boundary. [FH2 Mod Platform API](https://fh2mods.com/developers/docs/api)
- **Cruise HUD indicator** enables or disables the icon and speed readout together. Persist it along with the shortcut and speed-step choices in the existing INI.

## Driving integration

1. Verify native speed, raw accelerator and brake input, unit preference, and a local-only throttle request point on the supported Azimuth build. Read physical brake input before throttle is applied. Use a physics update or native input callback for control and keep the HUD reads for menu/display state.
2. Start with ordinary offline free roam on an active local car with the engine running. Model cruise as inactive or active with a target. Cancel immediately on brake input, engine shutdown, loss of a valid car or driving context, car swap, teleport, and game modes that take over input. Test a low-speed engagement limit before allowing resume. Keep the vehicle under normal player control whenever cruise is inactive.
3. Apply bounded throttle through the same input path as the player's accelerator. Use a small speed deadband, limit the rate of throttle change, and let the player press the accelerator to request more torque. Reduce cruise throttle to zero above target. Keep the first implementation throttle-only, so speed can drift above target on steep descents. FH2 owns the gearbox, traction control, and braking. Keep Auto drive mode tied to physical pedal input so cruise-generated throttle cannot trigger its Sport band.
4. Store targets internally in m/s. Read the game's unit preference for both menus and HUD, and convert the configured step into m/s before applying it. Changing units updates the display and future adjustments while preserving the physical target speed.

## HUD placement

Display a compact cruise icon at the upper-right edge of the speedometer, with the target speed and `km/h` or `mph` to its right while cruise is active. Show a dim icon without a speed when inactive. Respect the game's HUD visibility and safe area.

Prototype this with the installed FH2 Mod Platform 2.9.3 build. Its public HUD preview exposes a shared, fixed-layout layer. Verify whether the installed build supports a cooperative widget anchored to the speedometer. If it does, use that interface. Otherwise, investigate a cooperative insertion through the native `Controls/HUDSpeedometerControl.xaml` template and its data bindings. Keep the platform-owned `A_Hud.xaml` available for the platform notice and other HUD layers. Prototype on the native speedometer control and verify that it survives HUD recreation and coexists with other HUD mods. Cruise remains usable through ANNA with the indicator disabled or unavailable. [FH2 Mod Platform HUD documentation](https://fh2mods.com/developers/docs/writing-a-mod)

## Playtest criteria

- Engagement captures current speed. Adjustments use exactly the selected metric or imperial increment. Switching units preserves the physical set speed.
- From a saved 90 km/h target, engage again at 70 km/h and restore 90 km/h. Brake during the resume and verify cruise releases throttle on the same update. Test light brake input and simultaneous brake and shortcut input.
- With no saved target, the first shortcut press engages at current speed. A second press disengages. Check all four bindings on supported controller layouts, including held-button release and rearm, and confirm pause and map behavior.
- Check speed holding and response to uphill, downhill, accelerator override, and a stopped engine. Confirm Sport/Normal/Eco and Auto still behave normally with cruise off and that cruise never takes over another car.
- Check icon location and active state with both unit systems, HUD disabled, other HUD mods loaded, and at different resolutions.
