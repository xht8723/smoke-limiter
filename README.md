# Smoke Limiter

Smoke Limiter is a small, always-on-top timer for spacing out smoke breaks on Windows. Choose an interval from 1 to 1,440 minutes. Each time it ends, the widget plays a short chime, adds one to **Available**, and starts the next interval. Unused counts carry over.

<img src="design/timer.png" width="420" alt="Design preview of the widget showing 18 minutes and 42 seconds remaining and two breaks available">

## Run it

The app ships as a single `SmokeLimiter.exe` for Windows 10 and 11 on x64 PCs. To get a recent build, sign in to GitHub, open a successful **Windows build** run, and download **SmokeLimiter-windows-x64** under **Artifacts**. Extract the ZIP and run the EXE from any folder. GitHub retains each build artifact for seven days. [Windows builds](https://github.com/xht8723/smoke-limiter/actions/workflows/windows-build.yml)

1. Enter the number of minutes between breaks and select **Start timer**.
2. Drag the widget to a convenient place. **Remaining** shows the time until the next count.
3. When you take a break, right-click the widget and choose **Use one**. This spends one available count and keeps the current countdown running.

## Controls

Right-click the widget, or focus it and press **Shift+F10**, to open the menu.

| Command | What it does |
| --- | --- |
| **Use one** | Spends one count. Available when the balance is at least one. |
| **Set interval…** | Starts a fresh interval at the chosen duration and keeps the balance. |
| **Sound on** | Toggles the chime that marks a completed interval. |
| **Appearance** | Selects **Follow Windows**, **Light**, or **Dark**. Windows contrast themes take precedence. |
| **Exit** | Saves the balance and remaining time, then closes the widget. The countdown resumes on the next launch. |

If the PC sleeps while the widget is running, elapsed time still counts. For example, sleeping for 90 minutes at the start of a 30-minute interval adds three to the balance. The widget plays at most one chime when catching up.

## Local data

The widget works offline. It stores the current balance, interval, remaining time, sound and theme preferences, and window position in `%LOCALAPPDATA%\SmokeLimiter\state.txt`. To reset it, choose **Exit** and delete that file. After an unexpected shutdown, the widget restores its most recent saved state.

## Build from source

Install CMake 3.20 or later and Visual Studio 2022 Build Tools with the **Desktop development with C++** workload and a Windows SDK. From the repository root, run these commands in PowerShell.

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
```

The resulting executable is `build\Release\SmokeLimiter.exe`. It uses C++17, Win32 and GDI, links the C++ runtime statically, and embeds the chime. The GitHub Actions build also launches the widget to exercise setup, interval completion, spending a count, theme changes, saving, and restart. [Implementation notes](design/implementation.md)
