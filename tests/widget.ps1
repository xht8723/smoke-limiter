param([Parameter(Mandatory)][string]$Executable)
$ErrorActionPreference = 'Stop'
$executablePath = (Resolve-Path -LiteralPath $Executable).Path
$testRoot = Join-Path ([IO.Path]::GetTempPath()) ("smoke-limiter-test-" + [Guid]::NewGuid())
Add-Type @'
using System;
using System.Text;
using System.Runtime.InteropServices;
public static class WidgetTest {
    [DllImport("user32.dll")] public static extern IntPtr GetDlgItem(IntPtr window, int id);
    [DllImport("user32.dll", EntryPoint="SendMessageW", CharSet=CharSet.Unicode)] public static extern IntPtr SetText(IntPtr window, uint msg, IntPtr w, string text);
    [DllImport("kernel32.dll")] public static extern uint SetThreadExecutionState(uint flags);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern IntPtr SendMessage(IntPtr window, uint msg, IntPtr w, StringBuilder text);
    [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr window);
    [DllImport("user32.dll")] public static extern bool IsWindowEnabled(IntPtr window);
    [DllImport("user32.dll", EntryPoint="SendMessageW")] public static extern IntPtr Send(IntPtr window, uint msg, IntPtr w, IntPtr l);
    [StructLayout(LayoutKind.Sequential)] public struct Rect { public int left, top, right, bottom; }
    [DllImport("user32.dll")] public static extern bool GetClientRect(IntPtr window, out Rect rect);
    [DllImport("user32.dll")] public static extern IntPtr GetDC(IntPtr window);
    [DllImport("user32.dll")] public static extern int ReleaseDC(IntPtr window, IntPtr dc);
    [DllImport("gdi32.dll")] public static extern uint GetPixel(IntPtr dc, int x, int y);
    [DllImport("user32.dll")] public static extern bool RedrawWindow(IntPtr window, IntPtr rect, IntPtr region, uint flags);
    public static bool HasUniformSides(IntPtr window, uint expected) {
        Rect r;
        if (!GetClientRect(window, out r)) return false;
        RedrawWindow(window, IntPtr.Zero, IntPtr.Zero, 0x101); // Invalidate and update now.
        IntPtr dc = GetDC(window);
        try {
            return GetPixel(dc, 0, r.bottom/2) == expected &&
                   GetPixel(dc, r.right-1, r.bottom/2) == expected;
        } finally { ReleaseDC(window, dc); }
    }
    public static bool HasBlendedCorner(IntPtr button) {
        Rect r;
        if (!GetClientRect(button, out r)) return false;
        RedrawWindow(button, IntPtr.Zero, IntPtr.Zero, 0x101);
        IntPtr dc = GetDC(button);
        try {
            uint surface = GetPixel(dc, 0, 0);
            uint fill = GetPixel(dc, r.right/2, 0);
            uint lo = Math.Min(surface, fill), hi = Math.Max(surface, fill);
            for (int x = 1; x < r.right/2; ++x) {
                uint pixel = GetPixel(dc, x, 0);
                if (lo < pixel && pixel < hi) return true;
            }
            return false;
        } finally { ReleaseDC(button, dc); }
    }
}
'@
function Start-Widget {
    $info = [Diagnostics.ProcessStartInfo]::new($executablePath)
    $info.UseShellExecute = $false
    $info.WorkingDirectory = $testRoot
    $info.EnvironmentVariables['LOCALAPPDATA'] = $testRoot
    $info.EnvironmentVariables['APPDATA'] = $testRoot
    $info.EnvironmentVariables['TEMP'] = $testRoot
    $info.EnvironmentVariables['TMP'] = $testRoot
    $script:widget = [Diagnostics.Process]::Start($info)
    for ($attempt = 0; $attempt -lt 100; $attempt++) {
        $widget.Refresh()
        if ($widget.HasExited) { throw "Widget exited during startup: $($widget.ExitCode)" }
        if ($widget.MainWindowHandle -ne 0) {
            $script:window = $widget.MainWindowHandle
            return
        }
        Start-Sleep -Milliseconds 100
    }
    throw 'Widget window did not appear'
}
function Invoke-CommandId([int]$id) {
    $null = [WidgetTest]::Send($window, 0x111, [IntPtr]$id, [IntPtr]::Zero)
}
function Read-Control([int]$id) {
    $buf = [Text.StringBuilder]::new(64)
    $control = [WidgetTest]::GetDlgItem($window, $id)
    $null = [WidgetTest]::SendMessage($control, 0x000D, [IntPtr]64, $buf)
    $buf.ToString()
}
function Exit-Widget {
    Invoke-CommandId 207
    if (!$widget.WaitForExit(5000) -or $widget.ExitCode -ne 0) { throw 'Unclean exit' }
}
function Wait-ForAward {
    $timeout = [Diagnostics.Stopwatch]::StartNew()
    while ((Read-Control 101) -eq '0' -and $timeout.Elapsed.TotalSeconds -lt 70) {
        Start-Sleep -Milliseconds 250
    }
    if ((Read-Control 101) -ne '1') { throw "Expected one available after the interval, got $(Read-Control 101) with $(Read-Control 100) remaining" }
}
function Assert-NoAppFiles {
    if (Get-ChildItem -LiteralPath $testRoot -Force) { throw 'Widget created an entry in its working, settings, or temporary directory' }
}
try {
    $null = New-Item -ItemType Directory -Path $testRoot
    # Keep the runner display awake while testing the visible widget's clock.
    $previousPowerState = [WidgetTest]::SetThreadExecutionState(0x80000003u)
    Start-Widget
    if ((Read-Control 107) -ne 'Start timer') { throw 'Missing setup form' }
    Invoke-CommandId 202 # Mute the chime in this test session.
    Invoke-CommandId 206 # Dark
    $minutes = [WidgetTest]::GetDlgItem($window, 105)
    $null = [WidgetTest]::SetText($minutes, 0x000C, [IntPtr]::Zero, '1')
    if ((Read-Control 105) -ne '1') { throw 'Cannot set the interval' }
    Invoke-CommandId 107 # Start
    $started = Read-Control 100
    if ($started -notmatch '^(01:00|00:[0-5][0-9])$') { throw "Expected one-minute countdown, got $started" }
    Assert-NoAppFiles
    Wait-ForAward
    $useButton = [WidgetTest]::GetDlgItem($window, 200)
    if (![WidgetTest]::IsWindowVisible($useButton) -or ![WidgetTest]::IsWindowEnabled($useButton) -or (Read-Control 200) -ne 'Use one') {
        throw 'Missing enabled Use one button'
    }
    if (![WidgetTest]::HasUniformSides($window, 0x252623)) { throw 'Dark side pixels differ from the widget surface' }
    if (![WidgetTest]::HasBlendedCorner($useButton)) { throw 'Enabled button has a hard pixel edge' }
    $widget.Refresh()
    $cpuBefore = $widget.TotalProcessorTime
    $sample = [Diagnostics.Stopwatch]::StartNew()
    Start-Sleep -Seconds 15
    $widget.Refresh()
    $cpuMs = ($widget.TotalProcessorTime - $cpuBefore).TotalMilliseconds
    $privateBytes = (Get-CimInstance Win32_PerfFormattedData_PerfProc_Process -Filter "IDProcess = $($widget.Id)").WorkingSetPrivate
    "Idle sample: {0:N0} ms CPU over {1:N1} s, {2:N2} MiB private working set" -f $cpuMs,$sample.Elapsed.TotalSeconds,($privateBytes/1MB)
    $remaining = Read-Control 100
    $null = [WidgetTest]::Send($useButton, 0x00F5, [IntPtr]::Zero, [IntPtr]::Zero) # BM_CLICK
    if ((Read-Control 101) -ne '0') { throw 'Use one button did not spend the count' }
    if ([WidgetTest]::IsWindowEnabled($useButton) -or ![WidgetTest]::IsWindowVisible($useButton)) {
        throw 'Button must remain visible and disabled at zero'
    }
    if ((Read-Control 100) -gt $remaining) { throw 'Spending a count reset the countdown' }
    $null = [WidgetTest]::Send($window, 0x111, [IntPtr]205, [IntPtr]::Zero) # Light
    if (![WidgetTest]::HasUniformSides($window, 0xEFF5F8)) { throw 'Light side pixels differ from the widget surface' }
    if (![WidgetTest]::HasBlendedCorner($useButton)) { throw 'Disabled button has a hard pixel edge' }
    Wait-ForAward # Exit with a positive balance to check it is discarded.
    Exit-Widget
    Assert-NoAppFiles
    Start-Widget
    if ((Read-Control 107) -ne 'Start timer' -or (Read-Control 105) -ne '45') { throw 'New session did not start in default setup' }
    Invoke-CommandId 107
    if ((Read-Control 101) -ne '0') { throw 'Balance carried over from the previous session' }
    Exit-Widget
    Assert-NoAppFiles
    'Widget setup, award, use, appearance, fresh restart, and file checks passed.'
} finally {
    if ($previousPowerState) { $null = [WidgetTest]::SetThreadExecutionState($previousPowerState) }
    if ($widget -and !$widget.HasExited) { $widget.Kill(); $widget.WaitForExit() }
    if ((Test-Path -LiteralPath $testRoot) -and !(Get-ChildItem -LiteralPath $testRoot -Force)) {
        [IO.Directory]::Delete($testRoot)
    }
}
