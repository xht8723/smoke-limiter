# Smoke Limiter for Windows

Build one native C++ executable for Windows 10 and 11 using MSVC and the Windows SDK. The steady-state workload is drawing two numbers and a thin progress line on a 220 × 80 logical-pixel window. One UI thread can own the clock, counter, commands and painting. Ship the small two-note WAV as an executable resource and use the installed Segoe UI font. The design PNGs are development references.

## Window and commands

Use a topmost Win32 popup with per-monitor DPI awareness. Drag the widget body to move it. Restore its position inside the nearest monitor’s work area. Keep the main window reachable with Alt+Tab. Use ordinary accessible text controls for Remaining and Available, reserving custom GDI painting for the surface, divider and progress line. Cache fonts and brushes until DPI or theme changes.

| Interaction | Behavior |
| --- | --- |
| First launch | Show the minutes field and Start timer. Accept a positive whole number in the supported range of 1–1,440 minutes. Start with zero available. Use hours in the display for intervals of an hour or more. |
| Countdown | Show remaining time rounded up to the second. The thin line fills as the interval elapses. On completion add one, play the short chime asynchronously if enabled, and begin the next interval automatically. |
| Right-click or Shift+F10 | Open a native popup menu with Use one, Set interval…, Sound on, Appearance and Exit. Disable Use one at zero. Preserve keyboard navigation, selection and checkmarks. |
| Use one | Deduct exactly one available smoke and keep the current deadline. |
| Change interval | Show the existing value. Applying a new duration starts a full interval and retains the balance. Cancel leaves the running interval intact. |
| Exit | Save the remaining duration and balance and end the process. Next launch resumes from that duration. Route ordinary user exits through the menu and honor Windows session shutdown. |

## Clock and power use

Block in the standard Win32 message loop. While the countdown is visible, request one coalescable timer at roughly one-second intervals. Its message prompts a clock read. Calculate the display from a deadline in 64-bit interrupt-time units. This keeps the countdown accurate when a menu is open, Windows delivers a late timer message, or the wall clock changes. Invalidate only the digits and progress pixels that changed. [Windows timers](https://learn.microsoft.com/en-us/windows/win32/winmsg/about-timers) · [QueryInterruptTime](https://learn.microsoft.com/en-us/windows/win32/api/realtimeapiset/nf-realtimeapiset-queryinterrupttime)

At or after the deadline, calculate `earned = 1 + (now - deadline) / interval` using integer division. Add that many to the balance and move the deadline forward by `earned × interval`. Run this same operation before a command that reads or changes the balance, on resume and on a timer message. Advancing from the previous deadline preserves the partial interval. A delayed callback immediately after resume then adds zero.

Before the timer is started, leave it disarmed. While the session is locked or the display is off, disarm the display timer and reconcile on unlock or display-on. Sleep counts as elapsed time while the app is running. On return, credit all completed intervals together and play at most one chime. For example, with 10 minutes remaining on a 30-minute interval, returning after 75 minutes adds three and leaves 25 minutes remaining. Use session and display-power notifications to enter and leave this state. The app never requests a machine wakeup.

## Appearance

Default to **Follow Windows**. The Appearance submenu also offers **Light** and **Dark**. Persist the choice and apply it immediately to the widget, setup form, input, buttons, menus and focus indicators. Keep the layout identical in all modes. The approved [light draft](timer.png) and [dark menu draft](dark-mode.png) show the two palettes.

| Role | Light | Dark |
| --- | --- | --- |
| Surface | `#F8F5EF` | `#232625` |
| Countdown and menu text | `#252724` | `#F1F3EF` |
| Secondary labels | `#505650` | `#BBC3BC` |
| Counter, progress and focus | `#316642` | `#99D9A4` |
| Text on accent-filled buttons | `#FFFFFF` | `#17241B` |

Read the Windows app theme through UISettings. Post theme-change notifications to the UI thread, replace cached colors and repaint once. Use native menu commands and owner-draw their surfaces where needed for explicit theme overrides. Retain menu item strings for assistive technology. Windows contrast themes override both palettes with the user’s system colors. [Windows app themes](https://learn.microsoft.com/en-us/windows/apps/desktop/modernize/ui/apply-windows-themes) · [High contrast](https://learn.microsoft.com/en-us/windows/win32/winauto/high-contrast-parameter)

## Local state

Keep one versioned settings file under `%LOCALAPPDATA%\SmokeLimiter`. Save interval, remaining duration at checkpoint, available count, theme, sound preference and window position. Take a checkpoint on start, award, use, settings change, drag end and clean exit. Commit the balance and remaining time together using a same-directory temporary file and atomic replacement. A second launch activates the existing instance. After an abrupt termination, restore the last complete checkpoint. Progress since that checkpoint can be lost. A visible clock tick alone never writes to disk.

## Release checks

Build the x64 Release executable with size optimization and dead-code elimination. The following are provisional budgets to measure on the target PC.

| Measure | Initial acceptance target |
| --- | --- |
| Distribution | One EXE under 1 MiB including the chime |
| Memory | Under 10 MiB private working set after warm-up, including after opening settings and playing the first chime |
| CPU | Under 0.1% of one logical core averaged over 10 visible minutes, equivalent to under 0.6 seconds of process CPU time |
| Idle activity | About one timer callback per visible second, zero display callbacks while locked, zero per-tick file writes |

Record the binary size, Windows version, private working set and process CPU time. Use a short Windows Performance Recorder trace to check timer activity and file writes. Test several awards, use at zero, an award at the instant of a menu command, sleep across several intervals, clean exit and abrupt termination. Exercise theme changes with the form and menu open, Windows contrast themes, and dragging between monitors at different DPI settings.
