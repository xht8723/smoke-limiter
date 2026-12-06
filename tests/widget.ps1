param([Parameter(Mandatory)][string]$Executable)
$ErrorActionPreference = 'Stop'
$executablePath = (Resolve-Path -LiteralPath $Executable).Path
$testRoot = Join-Path ([IO.Path]::GetTempPath()) ("smoke-limiter-test-" + [Guid]::NewGuid())
$statePath = Join-Path $testRoot 'SmokeLimiter/state.txt'
Add-Type @'
using System;
using System.Text;
using System.Runtime.InteropServices;
public static class WidgetTest {
    [DllImport("user32.dll")] public static extern IntPtr GetDlgItem(IntPtr window, int id);
    [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr window, uint msg, IntPtr w, IntPtr l);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern IntPtr SendMessage(IntPtr window, uint msg, IntPtr w, StringBuilder text);
    [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr window);
}
'@
function Start-Widget {
    $info = [Diagnostics.ProcessStartInfo]::new($executablePath)
    $info.UseShellExecute = $false
    $info.EnvironmentVariables['LOCALAPPDATA'] = $testRoot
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
    if (![WidgetTest]::PostMessage($window, 0x111, [IntPtr]$id, [IntPtr]::Zero)) { throw "Command $id failed" }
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
try {
    Start-Widget
    if ((Read-Control 107) -ne 'Start timer') { throw 'Missing setup form' }
    Invoke-CommandId 202 # Mute the chime in this test session.
    Invoke-CommandId 206 # Dark
    Invoke-CommandId 107 # Start
    Exit-Widget
    $snapshot = (Get-Content -Raw -LiteralPath $statePath).Trim().Split(' ')
    if ($snapshot[1] -ne '45' -or [long]$snapshot[2] -le 0 -or $snapshot[4] -ne '2' -or $snapshot[5] -ne '0') {
        throw "Wrong setup checkpoint: $snapshot"
    }
    # Resume close to the boundary to exercise a real WM_TIMER without a minute-long wait.
    Set-Content -LiteralPath $statePath -Encoding ascii -Value 'v1 1 300 2 2 1 100 100'
    Start-Widget
    for ($attempt = 0; $attempt -lt 60 -and (Read-Control 101) -ne '3'; $attempt++) {
        Start-Sleep -Milliseconds 100
    }
    if ((Read-Control 101) -ne '3') { throw 'Live countdown failed to stack an award' }
    $widget.Refresh()
    $cpuBefore = $widget.TotalProcessorTime
    $sample = [Diagnostics.Stopwatch]::StartNew()
    Start-Sleep -Seconds 15
    $widget.Refresh()
    $cpuMs = ($widget.TotalProcessorTime - $cpuBefore).TotalMilliseconds
    $privateBytes = (Get-CimInstance Win32_PerfFormattedData_PerfProc_Process -Filter "IDProcess = $($widget.Id)").WorkingSetPrivate
    "Idle sample: {0:N0} ms CPU over {1:N1} s, {2:N2} MiB private working set" -f $cpuMs,$sample.Elapsed.TotalSeconds,($privateBytes/1MB)
    Invoke-CommandId 200 # Use one
    Invoke-CommandId 205 # Light
    Exit-Widget
    $snapshot = (Get-Content -Raw -LiteralPath $statePath).Trim().Split(' ')
    if ($snapshot[3] -ne '2' -or $snapshot[4] -ne '1' -or [long]$snapshot[2] -gt 60000) {
        throw "Wrong final checkpoint: $snapshot"
    }
    'Widget setup, award, use, appearance, mute, save, and restart passed.'
} finally {
    if ($widget -and !$widget.HasExited) { $widget.Kill(); $widget.WaitForExit() }
    if (Test-Path -LiteralPath $statePath) { Remove-Item -LiteralPath $statePath }
}
