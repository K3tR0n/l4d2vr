# Removes the mod. Your own music and anything else that isn't from the mod stays.
param([string]$Game)
. (Join-Path $PSScriptRoot 'Common.ps1')
try {
    if (-not $Game) { $Game = Find-InLibraries @(Get-SteamLibraries (Get-SteamPath)) 'Left 4 Dead 2' }
    if (-not $Game -or -not (Test-Path -LiteralPath (Join-Path $Game 'VR'))) {
        Say 'The mod is not installed.' 'Mod kurulu degil.' 'Yellow'
        exit 0
    }
    if (Test-Running 'left4dead2') { Say 'Close the game first.' 'Once oyunu kapat.' 'Red'; exit 1 }
    $vr = Join-Path $Game 'VR'
    $launcher = Join-Path $vr 'Launch.ps1'
    if (Test-Path -LiteralPath $launcher) { & $launcher -RestoreOnly }

    foreach ($name in 'd3d9.dll', 'installed.dll', 'Common.ps1', 'Launch.ps1', 'config.txt', 'config.default.txt', 'manifest.vrmanifest', 'sights.txt',
        'sight_metal.vrtex', 'son_adim.txt', 'l4d2vr_capsule_main.png', 'l4d2vr_portrait_main.png', 'SteamVRActionManifest', 'hands', 'music/README.txt') {
        $path = Join-Path $vr $name
        if (Test-Path -LiteralPath $path) { Remove-Item -LiteralPath $path -Recurse -Force }
    }
    foreach ($path in (Join-Path $vr 'normal_settings'), (Join-Path $vr 'music'), $vr) {
        if ((Test-Path -LiteralPath $path) -and -not (Get-ChildItem -LiteralPath $path -Force)) { Remove-Item -LiteralPath $path -Force }
    }
    foreach ($path in (Join-Path $Game 'openvr_api.dll'), (Join-Path $Game 'vrmod_log.txt'), (Join-Path $Game 'left4dead2/scripts/vscripts/l4d2vr.nut'),
        (Join-Path $Game 'left4dead2/ems/l4d2vr.txt')) {
        if (Test-Path -LiteralPath $path) { Remove-Item -LiteralPath $path -Force }
    }
    $desktop = [Environment]::GetFolderPath('Desktop')
    if ($desktop -and (Test-Path -LiteralPath (Join-Path $desktop 'L4D2 VR.lnk'))) { Remove-Item -LiteralPath (Join-Path $desktop 'L4D2 VR.lnk') -Force }
    Say 'The mod is gone.' 'Mod kaldirildi.' 'Green'
}
catch {
    Say "It did not work: $_" "Olmadi: $_" 'Red'
    exit 1
}
