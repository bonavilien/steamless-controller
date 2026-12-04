# Steamless Controller

Use the Steam Controller (2026) and its Puck on Windows without Steam running.

- The controller shows up as an Xbox controller (XInput), with the right trackpad as a mouse and buttons that can send keys,
  mouse clicks or combinations.
- Lives in the notification area and starts at sign-in.
- Updates the controller and Puck firmware without Steam, using Valve's own updater (downloaded from Valve's update server).
- Settings window for buttons, sticks, trackpads and haptics.

Not affiliated with or endorsed by Valve. Steam and Steam Controller are trademarks of Valve Corporation.

## Install

Download `SteamlessController-Setup.exe` from the [latest release](../../releases/latest) and run it. It asks for
administrator rights once, to install the virtual Xbox controller driver. Uninstall from Windows' Apps list.

The driver is signed during setup with a certificate created on your PC (its private key is deleted right away), so
Windows does not need test-signing mode.

## Build

Needs, in `tools/`: [llvm-mingw](https://github.com/mstorsjo/llvm-mingw) (UCRT, x86_64) in `tools/llvm/` and the
Windows Driver Kit headers and UMDF libraries in `tools/wdk/` (from the `Microsoft.Windows.WDK.x64` NuGet package).

```sh
sh tools/build-driver.sh     # build/driver
sh installer/build.sh        # build/steamless.exe, build/steamless-settings.exe, build/SteamlessController-Setup.exe
```

`src/` holds the app (`main.cpp`, `tray.h`, `settings_app.cpp`), the controller protocol (`triton.h`) and the driver
(`src/driver`). Layout syntax: `src/layout.h`.

## Third-party code

See [THIRD_PARTY.md](THIRD_PARTY.md). Steamless Controller itself is under the [MIT License](LICENSE).
