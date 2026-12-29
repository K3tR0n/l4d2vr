# Puts the mod next to the game, starts it, and takes everything back when the game is closed.
# That way the normal game (and VAC servers) never sees the mod.
param([switch]$RestoreOnly)
. (Join-Path $PSScriptRoot 'Common.ps1')
$game = Split-Path -Parent $PSScriptRoot
$mod = Join-Path $PSScriptRoot 'd3d9.dll'
$installed = Join-Path $PSScriptRoot 'installed.dll'
$root = Join-Path $game 'd3d9.dll'
$settings = Join-Path $game 'left4dead2/cfg'
$backup = Join-Path $PSScriptRoot 'normal_settings'
$names = 'video.txt', 'config.cfg'

function Restore-Game {
    if ((Test-SameFile $root $mod) -or (Test-SameFile $root $installed)) {
        for ($i = 0; $i -lt 10 -and (Test-Path -LiteralPath $root); ++$i) {
            Remove-Item -LiteralPath $root -Force -ErrorAction SilentlyContinue
            if (Test-Path -LiteralPath $root) { Start-Sleep -Seconds 1 }
        }
        if (Test-Path -LiteralPath $root) { Say "Could not remove $root. Delete it yourself before playing without VR." "Silinemedi: $root. VR'siz oynamadan once elle sil." 'Red' }
    }
    foreach ($name in $names) {
        $saved = Join-Path $backup $name
        if (Test-Path -LiteralPath $saved) {
            Copy-Item -LiteralPath $saved -Destination (Join-Path $settings $name) -Force
            Remove-Item -LiteralPath $saved -Force
        }
    }
}

function Stop-WithMessage {
    Read-Host $(if ($IsTurkish) { 'Kapatmak icin Enter' } else { 'Press Enter to close' }) | Out-Null
    exit 1
}

try {
    if ($RestoreOnly) { Restore-Game; exit 0 }
    if (Test-Running 'left4dead2') {
        Say 'Left 4 Dead 2 is already running. Close it first.' 'Oyun zaten acik. Once kapat.' 'Red'
        Stop-WithMessage
    }
    if ((Test-Path -LiteralPath $root) -and -not (Test-SameFile $root $mod) -and -not (Test-SameFile $root $installed)) {
        Say "There is another d3d9.dll in the game folder: $root" "Oyun klasorunde baska bir d3d9.dll var: $root" 'Red'
        Stop-WithMessage
    }
    $steam = Get-SteamPath
    if (-not $steam) { throw 'Steam' }

    while (-not (Test-Running 'vrserver')) {
        Say 'SteamVR is not running. Connect your headset (ALVR, Steam Link, Virtual Desktop, ...) and start SteamVR.' `
            'SteamVR kapali. Gozlugu bagla (ALVR, Steam Link, Virtual Desktop, ...) ve SteamVR''i ac.' 'Yellow'
        Read-Host $(if ($IsTurkish) { 'SteamVR ortamini gorunce Enter''a bas' } else { 'Press Enter when you see SteamVR in the headset' }) | Out-Null
    }

    # The mod runs in a small window without a crosshair, so keep the settings of the normal game.
    # If they are still there, the last game didn't end well, and those are the ones to keep.
    New-Item -ItemType Directory -Force -Path $backup | Out-Null
    foreach ($name in $names) {
        $from = Join-Path $settings $name
        $to = Join-Path $backup $name
        if ((Test-Path -LiteralPath $from) -and -not (Test-Path -LiteralPath $to)) { Copy-Item -LiteralPath $from -Destination $to }
    }
    Copy-Item -LiteralPath $mod -Destination $installed -Force
    Copy-Item -LiteralPath $mod -Destination $root -Force

    Say 'Starting Left 4 Dead 2 in VR...' 'L4D2 VR modunda aciliyor...' 'Green'
    Start-Process -FilePath (Join-Path $steam 'steam.exe') -ArgumentList ('-applaunch 550 -insecure -window -novid -w 1280 -h 720 ' +
        '+mat_motion_blur_percent_of_screen_max 0 +crosshair 0 +mat_queue_mode 0 +mat_vsync 0 +mat_antialias 0 +mat_grain_scale_override 0 +engine_no_focus_sleep 0')
    for ($i = 0; $i -lt 90 -and -not (Test-Running 'left4dead2'); ++$i) { Start-Sleep -Seconds 2 }
    if (Test-Running 'left4dead2') {
        Say 'Keep this window open. It turns the mod off again when you quit the game.' 'Bu pencereyi kapatma. Oyundan cikinca modu kapatir.' 'Yellow'
        while (Test-Running 'left4dead2') { Start-Sleep -Seconds 3 }
        Start-Sleep -Seconds 2
    }
    else { Say 'The game did not start within 3 minutes.' 'Oyun 3 dakikada acilmadi.' 'Red' }
    Restore-Game
    Say 'The game is back to normal.' 'Oyun normal haline dondu.' 'Green'
    Start-Sleep -Seconds 3
}
catch {
    Say "It did not work: $_" "Olmadi: $_" 'Red'
    if (-not (Test-Running 'left4dead2')) { try { Restore-Game } catch { Write-Host $_ } }
    Stop-WithMessage
}
