<# : batch part
@echo off
title CS2 tick test - clean up
powershell -NoProfile -ExecutionPolicy Bypass -Command "$f='%~f0'; iex ((Get-Content -LiteralPath $f -Raw) -replace '(?s)^.*?#[>]','')"
echo.
pause
exit /b
#>
# ---------------------------------------------------------------------------------------------
# Removes what the CS2 128-tick test kit left on this PC. Files go to the Recycle Bin.
# It does not touch your own configs, binds, Steam settings or any game DLL.
# ---------------------------------------------------------------------------------------------
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName Microsoft.VisualBasic
function Say($t, $c = 'Gray') { Write-Host $t -ForegroundColor $c }
function Bin($p) {
    if (Test-Path -LiteralPath $p -PathType Container) {
        [Microsoft.VisualBasic.FileIO.FileSystem]::DeleteDirectory($p, 'OnlyErrorDialogs', 'SendToRecycleBin')
    } else {
        [Microsoft.VisualBasic.FileIO.FileSystem]::DeleteFile($p, 'OnlyErrorDialogs', 'SendToRecycleBin')
    }
}
function Ask($q) { (Read-Host "$q [y/N]") -match '^(y|yes)$' }

Say "CS2 128-tick test kit - clean up" 'Cyan'
Say ""

# 1. CS2 must be closed (a dedicated server on this PC is fine)
$client = Get-CimInstance Win32_Process -Filter "Name='cs2.exe'" | Where-Object { $_.CommandLine -notmatch '-dedicated' }
if ($client) { Say "CS2 is running. Close it and run this again." 'Yellow'; return }

# 2. Find the CS2 install through Steam
$steam = (Get-ItemProperty 'HKCU:\Software\Valve\Steam' -ErrorAction SilentlyContinue).SteamPath
if (-not $steam) { Say "Steam was not found." 'Yellow'; return }
$steam = $steam -replace '/', '\'
$libs = @($steam)
$vdf = Join-Path $steam 'steamapps\libraryfolders.vdf'
if (Test-Path $vdf) {
    foreach ($m in [regex]::Matches((Get-Content $vdf -Raw), '"path"\s+"([^"]+)"')) { $libs += ($m.Groups[1].Value -replace '\\\\', '\') }
}
$cs2 = $null
foreach ($l in ($libs | Select-Object -Unique)) {
    if (Test-Path (Join-Path $l 'steamapps\appmanifest_730.acf')) { $cs2 = Join-Path $l 'steamapps\common\Counter-Strike Global Offensive'; break }
}
if (-not $cs2 -or -not (Test-Path $cs2)) { Say "CS2 install not found." 'Yellow'; return }
Say "CS2: $cs2"

# 3. Is the game back at 64 tick? The launchers and the runner keep backups only while it is patched.
$store = Join-Path $env:LOCALAPPDATA 'CS2-128-tick\backup'
$backups = @(); if (Test-Path $store) { $backups = @(Get-ChildItem $store -Recurse -File) }
if ($backups.Count -gt 0) {
    Say ""
    Say "Your game is still patched (backups are waiting in $store)." 'Yellow'
    Say "Open the Client Launcher and click 'Restore 64 tick now', then run this again." 'Yellow'
    Say "Nothing was changed." 'Yellow'
    return
}
Say "Game files: at 64 tick (no patch backups left)." 'Green'

# 4. Files the test kit wrote into CS2
$cfg = Join-Path $cs2 'game\csgo\cfg'
$found = @()
foreach ($n in 'ticktest_auto.cfg', 'ticktest_auto_off.cfg', 'tt_cmd.cfg', 'ticktest_client.cfg', 'ticktest.cfg') {
    $p = Join-Path $cfg $n; if (Test-Path -LiteralPath $p) { $found += $p }
}
$log = Join-Path $cs2 'game\csgo\console.log'; if (Test-Path -LiteralPath $log) { $found += $log }
if (Test-Path $store) { $found += $store }

Say ""
if ($found.Count -eq 0) { Say "No test files left in CS2." 'Green' }
else {
    Say "Test files found:"
    $found | ForEach-Object { Say "  $_" }
    if (Ask "Move these to the Recycle Bin?") {
        foreach ($p in $found) { Bin $p; Say "  removed  $p" 'Green' }
        $top = Join-Path $env:LOCALAPPDATA 'CS2-128-tick'
        if ((Test-Path $top) -and -not (Get-ChildItem $top -Force)) { Remove-Item $top }
    } else { Say "  kept" }
}

# 5. Results and settings next to ticktest_runner.exe (this .bat's folder)
$here = Split-Path -Parent $f
$kit = @()
foreach ($n in 'results', 'ticktest_runner.ini') { $p = Join-Path $here $n; if (Test-Path -LiteralPath $p) { $kit += $p } }
if ($kit.Count -gt 0) {
    Say ""
    Say "Test results and runner settings in this folder:"
    $kit | ForEach-Object { Say "  $_" }
    if (Ask "Move these to the Recycle Bin too? (keep them if you still want the reports)") {
        foreach ($p in $kit) { Bin $p; Say "  removed  $p" 'Green' }
    } else { Say "  kept" }
}

# 6. A server folder on this PC (only if you copied ticktest.cfg there for the manual tests)
Say ""
$srv = Read-Host "Server folder to clean too (the folder with game\csgo\cfg; Enter to skip)"
if ($srv) {
    $p = Join-Path $srv.Trim('"') 'game\csgo\cfg\ticktest.cfg'
    if (Test-Path -LiteralPath $p) { if (Ask "Move $p to the Recycle Bin?") { Bin $p; Say "  removed  $p" 'Green' } }
    else { Say "  no ticktest.cfg there" }
}

Say ""
Say "Done. Not changed by this script:" 'Cyan'
Say "  - Keypad binds: the runner removes them when it closes CS2. If numpad keys still do test things,"
Say "    run this once in CS2's console:"
Say "    unbind KP_MULTIPLY; unbind KP_0; unbind KP_1; unbind KP_2; unbind KP_4; unbind KP_5; unbind KP_6; unbind KP_8; unbind KP_9" 'White'
Say "  - Steam launch options: if you added -condebug or -insecure to CS2's launch options yourself, remove them"
Say "    there (Steam > CS2 > Properties > Launch options)."
Say "  - Server settings were put back over RCON after each run. Restart the server to get warmup and bots back."
