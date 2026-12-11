# Game test with ONE game and a bot as the second player (vimp-bot --scenario car): the bot drives a car near our
# player, sending known pitch and roll; gets out; starts over with a new session number. The script does it all:
#
#   1. takes the shared lock (C:\Projects\VIctory-runs\JUEGO-EN-USO.txt); stops if it is someone else's or a game
#      is open;
#   2. backs up larp-runtime\mods\vimp.asi, vimp.ini and ViceHook.dll and puts the kit's there;
#   3. starts its own vimp-server on a free port (7811-7830) and one game, Jugador1, with the ultra-low profile;
#   4. waits for "welcome: we are player" in mods\vimp-Jugador1.log and 20 s more for the world;
#   5. runs the bot; reads the game's log from where it stood at the start and writes PASS or FAIL per check;
#   6. closes ITS game and ITS server by their PIDs, puts the mods back and lets the lock go.
#
#   powershell -ExecutionPolicy Bypass -File tools\test-bot-car.ps1 [-Kit <folder>] [-Path line|circle] [-Drive 30]
#   powershell -ExecutionPolicy Bypass -File tools\test-bot-car.ps1 -NoGame [-SampleLog <a vimp-*.log>]
#
# -Kit: a folder with vimp.exe, vimp-server.exe, vimp-bot.exe, vimp.asi, ViceHook.dll, vimp.ini.example, config.ini.
# -NoGame: no lock, no mods, no game: the server, a walking bot named Jugador1 in place of the game and the scenario
#   bot; the checks then run on -SampleLog (if given), to try the reading of a log.
param(
    [string]$Kit = 'C:\Projects\VIctory-runs\prueba-autos-20261210\ronda2-42e2fc8',
    [string]$Player = 'Jugador1',
    [ValidateSet('line', 'circle')][string]$Path = 'line',
    [int]$Drive = 30,
    [int]$StreamMB = 2560,
    [int]$WelcomeMinutes = 15,
    [switch]$NoGame,
    [string]$SampleLog = ''
)
$ErrorActionPreference = 'Stop'
[Threading.Thread]::CurrentThread.CurrentCulture = [Globalization.CultureInfo]::InvariantCulture
$Runs = 'C:\Projects\VIctory-runs'
$Rt = "$Runs\larp-runtime"
$Mods = "$Rt\mods"
$Game = 'C:\filemanager\GTA6\game_scarlett_master.exe'
$Lock = "$Runs\JUEGO-EN-USO.txt"
$Stamp = Get-Date -Format 'yyyyMMdd-HHmmss'
$Out = Join-Path $Kit "logs\test-bot-car-$Stamp"
New-Item -ItemType Directory -Force $Out | Out-Null
$Resp = "$Out\respaldo-mods"
$Files = 'vimp.asi', 'vimp.ini', 'ViceHook.dll'
$Tag = "test-bot-car $Stamp"
$results = New-Object System.Collections.Generic.List[string]
function Say($m) { $l = "{0:HH:mm:ss} {1}" -f (Get-Date), $m; Write-Host $l; Add-Content "$Out\test.log" $l }
function Check($name, [bool]$ok, $detail) {
    $l = "{0}  {1}: {2}" -f $(if ($ok) { 'PASS' } else { 'FAIL' }), $name, $detail
    $results.Add($l); Say $l
}
function Games { @(Get-Process larp, vodka, victory -ErrorAction SilentlyContinue) }
function FreePort { $p = 7811; while ((Get-NetUDPEndpoint -LocalPort $p -ErrorAction SilentlyContinue) -and $p -lt 7830) { $p++ }; $p }

foreach ($f in 'vimp.exe', 'vimp-server.exe', 'vimp-bot.exe', 'vimp.asi', 'ViceHook.dll', 'vimp.ini.example') {
    if (-not (Test-Path "$Kit\$f")) { throw "the kit has no $f ($Kit)" }
}
$server = $null; $gamePid = $null; $tookLock = $false; $modsSwapped = $false; $fake = $null
$logFile = "$Mods\vimp-$Player.log"
$logFrom = 0
try {
    if (-not $NoGame) {
        # 1. The lock.
        if (Test-Path $Lock) { throw "the lock is taken: $(Get-Content $Lock -Raw)" }
        $g = Games
        if ($g) { throw "a game is open (pid $($g.Id -join ', '))" }
        "$Tag (one game and a bot; tools\test-bot-car.ps1)" | Set-Content -Encoding utf8 $Lock
        $tookLock = $true
        # 2. Mods.
        New-Item -ItemType Directory -Force $Resp | Out-Null
        foreach ($f in $Files) {
            if (Test-Path "$Mods\$f") { Copy-Item "$Mods\$f" "$Resp\$f" } else { New-Item -ItemType File "$Resp\$f.no-habia" | Out-Null }
        }
        $modsSwapped = $true
        Copy-Item -Force "$Kit\vimp.asi" "$Mods\vimp.asi"
        Copy-Item -Force "$Kit\ViceHook.dll" "$Mods\ViceHook.dll"
        Copy-Item -Force "$Kit\vimp.ini.example" "$Mods\vimp.ini"
        Say "mods: the kit's vimp.asi ($((Get-FileHash "$Kit\vimp.asi").Hash.Substring(0, 12))), ViceHook.dll and vimp.ini; backup in $Resp"
    }
    # 3. The server.
    $port = FreePort
    $server = Start-Process "$Kit\vimp-server.exe" -ArgumentList "--bind 127.0.0.1:$port --name test-bot-car" -WorkingDirectory $Kit `
        -PassThru -WindowStyle Hidden -RedirectStandardOutput "$Out\server.log" -RedirectStandardError "$Out\server-err.log"
    Start-Sleep 1
    if ($server.HasExited) { throw "the server did not start (see $Out\server-err.log)" }
    Say "server: pid $($server.Id), 127.0.0.1:$port"
    if ($NoGame) {
        $fake = Start-Process "$Kit\vimp-bot.exe" -ArgumentList "--server 127.0.0.1:$port --count 1 --names $Player --center 100,200,10 --seconds $($Drive + 60)" `
            -PassThru -WindowStyle Hidden -RedirectStandardOutput "$Out\player-bot.log"
        Say "no game: a walking bot named $Player (pid $($fake.Id)) stands in for it"
    } else {
        if (Test-Path $logFile) { $logFrom = (Get-Item $logFile).Length }
        $env:VIMP_CONFIG = "$Kit\config.ini"
        $ups = 'off'
        $sl = 'C:\Projects\_respaldo-codigo-2026-12-10\streamline-x64'
        if (Test-Path "$sl\sl.interposer.dll") { $env:VIMP_STREAMLINE = $sl; $ups = 'dlss' }
        $a = @('play', "127.0.0.1:$port", '--name', $Player, '--no-install', '--game', $Game, '--cache', "$Rt\cache", '--log', "$Out\larp.log",
            '--console', 's', '--resolution', '1280x720', '--fps', '30', '--upscaler', $ups, '--fg', 'off', '--controls', 'mnk',
            '--set', 'LARP_TEXTURE_DETAIL=2 levels down', '--set', 'LARP_PRELOAD_THREADS=low', '--set', 'LARP_DSTORAGE_WORKERS=4',
            '--set', 'LARP_KEPT_MIPS_MB=128', '--set', 'LARP_PERF_OVERLAY=0', '--set', 'LARP_FIRST_PERSON=off')
        if ($ups -eq 'dlss') { $a += '--quality', 'ultra-performance' }
        $a += '--', '--card-budget', '4096', '--stream-budget', "$StreamMB"
        $before = @(Games | ForEach-Object Id)
        & "$Kit\vimp.exe" @a
        if ($LASTEXITCODE -ne 0) { throw "vimp play failed ($LASTEXITCODE)" }
        for ($i = 0; $i -lt 60 -and -not $gamePid; $i++) {
            Start-Sleep 1
            $gamePid = (Games | Where-Object { $before -notcontains $_.Id } | Select-Object -First 1).Id
        }
        if (-not $gamePid) { throw 'no game process appeared in 60 s' }
        Say "game: pid $gamePid ($Player, stream budget $StreamMB MB)"
        # 4. Welcome.
        $deadline = (Get-Date).AddMinutes($WelcomeMinutes)
        $welcome = $false
        while (-not $welcome -and (Get-Date) -lt $deadline) {
            Start-Sleep 5
            if (-not (Get-Process -Id $gamePid -ErrorAction SilentlyContinue)) { throw 'the game closed before the welcome' }
            if (Test-Path $logFile) {
                $fs = [IO.File]::Open($logFile, 'Open', 'Read', 'ReadWrite')
                try { if ($fs.Length -lt $logFrom) { $logFrom = 0 }; $fs.Seek($logFrom, 'Begin') | Out-Null; $txt = (New-Object IO.StreamReader($fs)).ReadToEnd() } finally { $fs.Close() }
                $welcome = $txt -match 'welcome: we are player'
            }
        }
        if (-not $welcome) { throw "no 'welcome: we are player' in $WelcomeMinutes min" }
        Say 'welcome seen; 20 s for the world'
        Start-Sleep 20
    }
    # 5. The bot.
    $botOut = "$Out\scenario.log"
    $bot = Start-Process "$Kit\vimp-bot.exe" -ArgumentList "--server 127.0.0.1:$port --scenario car --for $Player --path $Path --drive $Drive --wait 120" `
        -PassThru -WindowStyle Hidden -RedirectStandardOutput $botOut -RedirectStandardError "$Out\scenario-err.log"
    if (-not $bot.WaitForExit(($Drive + 180) * 1000)) { Stop-Process -Id $bot.Id; Say "the bot did not finish: stopped (pid $($bot.Id))" }
    $sc = Get-Content $botOut, "$Out\scenario-err.log" -ErrorAction SilentlyContinue
    $sc | ForEach-Object { Say "  $_" }
    Check 'bot scenario' (($sc -match 'done: bye sent').Count -gt 0 -and ($sc -match 'FAIL').Count -eq 0) ($(($sc | Select-Object -Last 1)))
    $srvLog = Get-Content "$Out\server.log" -ErrorAction SilentlyContinue
    Check 'server: starting over is a new session' (($srvLog -match 'botcar \(id \d+\): reconnecting').Count -eq 1) `
        ("{0} reconnecting, {1} joins of botcar" -f ($srvLog -match 'reconnecting').Count, ($srvLog -match 'join: botcar').Count)

    # The game's log.
    $log = @()
    if ($NoGame) { if ($SampleLog) { $log = Get-Content $SampleLog } }
    elseif (Test-Path $logFile) {
        $fs = [IO.File]::Open($logFile, 'Open', 'Read', 'ReadWrite')
        try { $fs.Seek($logFrom, 'Begin') | Out-Null; $log = (New-Object IO.StreamReader($fs)).ReadToEnd() -split "`r?`n" } finally { $fs.Close() }
        $log | Set-Content "$Out\vimp-$Player.log"
    }
    if ($log.Count -eq 0) { Say 'no game log to check' }
    else {
        # The copy of the bot's car: announced -> made, and how long it took.
        $made = $log | Select-String 'entity (\d+) \(car\): creating \(try \d+\) -> made' | Select-Object -First 1
        $ann = $log | Select-String '^\[(\d\d):(\d\d):(\d\d)\.(\d+).*entity (\d+) \(car\): announced -> creating' | Select-Object -First 1
        $took = ''; $secs = -1
        if ($made -and $ann -and $made.Line -match '^\[(\d\d):(\d\d):(\d\d)\.(\d+)') {
            $t1 = [TimeSpan]::new(0, [int]$Matches[1], [int]$Matches[2], [int]$Matches[3], [int]$Matches[4])
            $g = $ann.Matches[0].Groups
            $t0 = [TimeSpan]::new(0, [int]$g[1].Value, [int]$g[2].Value, [int]$g[3].Value, [int]$g[4].Value)
            $secs = ($t1 - $t0).TotalSeconds; $took = '{0:N1} s' -f $secs
        }
        $fails = ($log | Select-String 'entity \d+ \(car\): creating \(try \d+\) -> failed').Count
        Check 'copy of the car made' ([bool]$made -and $secs -le 30) "in $took, $fails failed tries before"
        $loaded = $log | Select-String 'model 0x[0-9A-F]+ (loaded after \d+ ms|still not loaded.*)' | ForEach-Object { $_.Matches[0].Value }
        if ($loaded) { Say "  models: $($loaded -join '; ')" }
        # Pitch and roll: shown within 0.05 rad of sent.
        $rows = @(foreach ($m in ($log | Select-String 'car \d+: rot sent p/r/y (-?[\d.]+)/(-?[\d.]+)/(-?[\d.]+) vs shown (-?[\d.]+)/(-?[\d.]+)/(-?[\d.]+)')) {
            $g = $m.Matches[0].Groups
            [pscustomobject]@{ P = [double]$g[1].Value; R = [double]$g[2].Value; SP = [double]$g[4].Value; SR = [double]$g[5].Value }
        })
        if (-not $rows) { Check 'pitch and roll shown as sent' $false 'no "car N: rot sent" line' }
        else {
            $bad = @($rows | Where-Object { [Math]::Abs($_.P - $_.SP) -ge 0.05 -or [Math]::Abs($_.R - $_.SR) -ge 0.05 })
            $worst = ($rows | ForEach-Object { [Math]::Max([Math]::Abs($_.P - $_.SP), [Math]::Abs($_.R - $_.SR)) } | Measure-Object -Maximum).Maximum
            Check 'pitch and roll shown as sent' ($bad.Count -le [Math]::Max(1, $rows.Count / 10)) ("{0} of {1} seconds off by 0.05 rad or more; worst {2:N3}" -f $bad.Count, $rows.Count, $worst)
            $sentSet = ($rows | ForEach-Object { '{0:N2}/{1:N2}' -f $_.P, $_.R } | Sort-Object -Unique) -join ' '
            Say "  sent p/r seen in the game: $sentSet (the bot sends 0/0, -0.05/0, 0.05/0, 0/-0.05, 0/0.05)"
        }
        # Height: the copy on our ground, not floating above its pose.
        $h = @(foreach ($m in ($log | Select-String 'car \d+: off its pose ([\d.]+) m \(max ([\d.]+)\) across, (-?[\d.]+) m above our ground \(max (-?[\d.]+)\), its pose (-?[\d.]+) m; (\d+) put back')) {
            $g = $m.Matches[0].Groups
            [pscustomobject]@{ Agl = [double]$g[3].Value; Pose = [double]$g[5].Value; Snaps = [int]$g[6].Value; OffMax = [double]$g[2].Value }
        })
        if (-not $h) { Check 'height above the ground' $false 'no "car N: off its pose" line' }
        else {
            $float = ($h | ForEach-Object { $_.Agl - $_.Pose } | Measure-Object -Average -Maximum)
            Check 'height above the ground' ($float.Average -lt 0.3 -and $float.Maximum -lt 0.6) ("above its pose: avg {0:N2} m, max {1:N2} m; put back at once {2} times in {3} s" -f `
                $float.Average, $float.Maximum, ($h | Measure-Object Snaps -Sum).Sum, $h.Count)
        }
        # Long pauses of our pass.
        $pauses = @($log | Select-String 'pause: our pass took (\d+) ms' | Where-Object { [int]$_.Matches[0].Groups[1].Value -ge 1000 })
        Check 'no long pauses (1 s or more)' ($pauses.Count -eq 0) ("{0} pause lines of 1 s or more{1}" -f $pauses.Count, $(if ($pauses) { ': ' + $pauses[0].Line } else { '' }))
        # The phone.
        $off = @($log | Select-String 'phone: action 0x[0-9A-F]+ disabled every frame').Count
        $took = @($log | Select-String 'phone: our ped took out the phone').Count
        Check 'phone kept away' ($off -gt 0 -and $took -eq 0) "disabled lines $off, taken out $took"
    }
} catch {
    Say "stopped: $($_.Exception.Message)"
    $results.Add("FAIL  run: $($_.Exception.Message)")
} finally {
    # 6. Ours only, by PID.
    if ($fake -and -not $fake.HasExited) { Stop-Process -Id $fake.Id -ErrorAction SilentlyContinue }
    if ($gamePid -and (Get-Process -Id $gamePid -ErrorAction SilentlyContinue)) {
        Stop-Process -Id $gamePid -ErrorAction SilentlyContinue; Say "game pid $gamePid closed"
        for ($i = 0; $i -lt 30 -and (Get-Process -Id $gamePid -ErrorAction SilentlyContinue); $i++) { Start-Sleep 1 }
    }
    if ($server -and -not $server.HasExited) { Stop-Process -Id $server.Id -ErrorAction SilentlyContinue; Say "server pid $($server.Id) closed" }
    if ($modsSwapped) {
        foreach ($f in $Files) {
            if (Test-Path "$Resp\$f") { Copy-Item -Force "$Resp\$f" "$Mods\$f" }
            elseif ((Test-Path "$Resp\$f.no-habia") -and (Test-Path "$Mods\$f")) { Remove-Item -Force "$Mods\$f" }
        }
        Say 'mods put back'
    }
    if ($tookLock -and (Test-Path $Lock) -and ((Get-Content $Lock -Raw) -match [regex]::Escape($Tag))) { Remove-Item -Force $Lock; Say 'lock let go' }
    Say "results in $Out\test.log"
    $results | ForEach-Object { Write-Host $_ }
}
if ($results | Where-Object { $_ -like 'FAIL*' }) { exit 1 } else { exit 0 }
