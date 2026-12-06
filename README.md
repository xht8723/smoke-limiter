# Smoke Limiter

Smoke Limiter is a small, always-on-top timer for spacing out smoke breaks on Windows. Choose an interval from 1 to 1,440 minutes. Each time it ends, the widget plays a short chime, adds one to **Available**, and starts the next interval. Unused counts carry over.

<img src="design/use-one/c-compact.png" width="420" alt="Compact layout design with a countdown on the left and a Use one button below the available count on the right">

## Run it

Download **SmokeLimiter.exe** from the latest release and run it from any folder on a Windows 10 or 11 x64 PC. [Download the Windows executable](https://github.com/xht8723/smoke-limiter/releases/latest/download/SmokeLimiter.exe)

1. Enter the number of minutes between breaks and select **Start timer**.
2. Drag the widget to a convenient place. **Remaining** shows the time until the next count.
3. When you take a break, choose **Use one**. The compact layout places the button below the balance. The same command is available in the right-click menu, including in version 1.0.0. Spending a count keeps the current countdown running.

## Controls

Right-click the widget, or focus it and press **Shift+F10**, to open the menu.

| Command | What it does |
| --- | --- |
| **Use one** | Spends one count. Available when the balance is at least one. |
| **Set interval…** | Starts a fresh interval at the chosen duration and keeps the balance. |
| **Sound on** | Toggles the chime that marks a completed interval. |
| **Appearance** | Selects **Follow Windows**, **Light**, or **Dark**. Windows contrast themes take precedence. |
| **Exit** | Ends the session. The next launch opens interval setup with zero available. |

If the PC sleeps while the widget is running, elapsed time still counts. For example, sleeping for 90 minutes at the start of a 30-minute interval adds three to the balance. The widget plays at most one chime when catching up.

## Local data

The current source keeps the timer, balance, and preferences in memory for one session. Every launch opens setup with a 45-minute interval, zero available, sound on, and **Follow Windows** selected. The widget creates no settings or temporary files.

Earlier builds, including v1.0.0, saved state in `%LOCALAPPDATA%\SmokeLimiter\state.txt`. The session-only version ignores that file.

## Build from source

Install CMake 3.20 or later and Visual Studio 2022 Build Tools with the **Desktop development with C++** workload and a Windows SDK. From the repository root, run these commands in PowerShell.

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
```

The resulting executable is `build\Release\SmokeLimiter.exe`. It uses C++17, Win32 and GDI, links the C++ runtime statically, and embeds the chime. The GitHub Actions build also launches the widget to exercise setup, interval completion, spending a count, theme changes, and restarting with a fresh session. [Implementation notes](design/implementation.md)
