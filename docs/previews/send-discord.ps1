# Sends VI:MP preview images to the foreground Discord chat (paste from clipboard).
# Requires: Discord desktop open on the target DM/channel.
Add-Type -AssemblyName System.Windows.Forms
Add-Type -AssemblyName System.Drawing
Add-Type @"
using System;
using System.Runtime.InteropServices;
public class NativeWin {
  [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr hWnd);
  [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr hWnd, int nCmdShow);
}
"@

# Only real repo screenshots (no AI mockups). See docs/IDENTITY.md and design/screenshots/.
$imgs = @(
    "c:\Projects\vimp-cursor\docs\previews\join-detail-brand.png",
    "c:\Projects\vimp-cursor\design\screenshots\launcher.png",
    "c:\Projects\vimp-cursor\design\screenshots\ingame.png"
)

$proc = Get-Process | Where-Object { $_.MainWindowTitle -match "Discord" -and $_.MainWindowHandle -ne 0 } |
    Sort-Object { if ($_.MainWindowTitle -match "@") { 0 } else { 1 } } |
    Select-Object -First 1
if (-not $proc) {
    Write-Error "No Discord window found."
    exit 1
}
Write-Host "Using window: $($proc.MainWindowTitle)"

[void][NativeWin]::ShowWindow($proc.MainWindowHandle, 9)
[void][NativeWin]::SetForegroundWindow($proc.MainWindowHandle)
Start-Sleep -Milliseconds 900

$msg = "VI:MP - fotos REALES del brand kit (repo). La imagen neon/Vinewood era IA, no es nuestro UI. Adjunto: join overlay + launcher + ingame oficiales."
[System.Windows.Forms.SendKeys]::SendWait($msg)
[System.Windows.Forms.SendKeys]::SendWait("{ENTER}")
Start-Sleep -Milliseconds 700

foreach ($p in $imgs) {
    if (-not (Test-Path $p)) {
        Write-Warning "Missing $p"
        continue
    }
    $img = [System.Drawing.Image]::FromFile($p)
    [System.Windows.Forms.Clipboard]::SetImage($img)
    $img.Dispose()
    [void][NativeWin]::SetForegroundWindow($proc.MainWindowHandle)
    Start-Sleep -Milliseconds 500
    [System.Windows.Forms.SendKeys]::SendWait("^v")
    Start-Sleep -Milliseconds 1500
    [System.Windows.Forms.SendKeys]::SendWait("{ENTER}")
    Start-Sleep -Milliseconds 1000
    Write-Host "Sent: $p"
}
Write-Host "Done."