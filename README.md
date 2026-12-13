# FH2-ANNA Engine Control

An offline Forza Horizon 2 add-on for the FH2-ANNA **Car > Engine Control** menu. See the [specification](specification.md) for the intended in-game behavior.

## Development status

Version 0.1.0 provides the ANNA menu, drive-mode selection, automatic shift calculations, and the interface for a game adapter. The game adapter still needs verified ignition and automatic shift integration for the supported FH2 build. With the DLL alone, the menu reports both controls as unavailable.

FH2 Mod Platform checks this repository's GitHub releases for updates. The Windows DLL embeds file and product version 0.1.0 and credits suderek in its version properties.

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

The two versioned platform interfaces are declared in [game_interface.hpp](src/game_interface.hpp). The adapter publishes the game interface by the end of its initialization. ANNA calls it on the game thread to read the active car, check whether ignition can change, and request a change. The adapter must recheck the stationary and active driving conditions when executing the command.

The adapter calls the policy interface at ordinary automatic shift decisions with the current stock RPM thresholds. It retains responsibility for stock kickdown, protection rules, and other special decisions. The initial Eco and Sport offset is 10% of the usable RPM range, limited to keep both thresholds in range and preserve their separation. This value needs in-game calibration. Normal and manual transmission paths preserve the original thresholds.
