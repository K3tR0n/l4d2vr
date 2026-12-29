# Copies the mod into the game and builds the hands out of the game's own files.
# Nothing of the game is changed: d3d9.dll is only put next to it while it runs in VR.
param([string]$Game, [string]$Gloves, [switch]$NoShortcut)
. (Join-Path $PSScriptRoot 'Common.ps1')

try {
    $steam = Get-SteamPath
    $libraries = @(Get-SteamLibraries $steam)
    if (-not $Game) { $Game = Find-InLibraries $libraries 'Left 4 Dead 2' }
    while (-not $Game -or -not (Test-Path -LiteralPath (Join-Path $Game 'left4dead2.exe'))) {
        Say 'Left 4 Dead 2 was not found.' 'Left 4 Dead 2 bulunamadi.' 'Yellow'
        $question = if ($IsTurkish) { 'Oyunun klasorunu yapistir (bos birakirsan cikar)' } else { 'Paste the folder of the game (empty to quit)' }
        $Game = (Read-Host $question).Trim().Trim('"')
        if (-not $Game) { exit 1 }
    }
    Say "Game: $Game" "Oyun: $Game"
    if (Test-Running 'left4dead2') {
        Say 'The game is running. Close it and start this again.' 'Oyun acik. Kapatip yeniden dene.' 'Red'
        exit 1
    }

    if (-not $Gloves) {
        $Gloves = Find-InLibraries $libraries 'SteamVR/resources/rendermodels/vr_glove'
    }
    if (-not $Gloves -or -not (Test-Path -LiteralPath (Join-Path $Gloves 'vr_glove_left_model.glb'))) {
        Say 'SteamVR was not found. Install it from Steam first, then start this again.' 'SteamVR bulunamadi. Once Steam''den kur, sonra yeniden dene.' 'Red'
        exit 1
    }

    $vr = Join-Path $Game 'VR'
    $scripts = Join-Path $Game 'left4dead2/scripts/vscripts'
    New-Item -ItemType Directory -Force -Path $vr, $scripts, (Join-Path $vr 'music') | Out-Null

    # An older VR mod that was unpacked into the game would start with every normal game
    $root = Join-Path $Game 'd3d9.dll'
    if (Test-Path -LiteralPath $root) {
        $isOurs = (Test-SameFile $root (Join-Path $vr 'd3d9.dll')) -or (Test-SameFile $root (Join-Path $vr 'installed.dll'))
        if ($isOurs) { Remove-Item -LiteralPath $root -Force }
        else {
            Move-Item -LiteralPath $root -Destination (Join-Path $Game 'd3d9.dll.before-l4d2vr') -Force
            Say 'Another d3d9.dll was in the game. It is now called d3d9.dll.before-l4d2vr.' 'Oyunda baska bir d3d9.dll vardi. Adi d3d9.dll.before-l4d2vr oldu.' 'Yellow'
        }
    }

    Say 'Copying...' 'Kopyalaniyor...'
    $hadConfig = Test-Path -LiteralPath (Join-Path $vr 'config.txt')
    foreach ($item in Get-ChildItem -LiteralPath (Join-Path $PSScriptRoot 'VR')) {
        if ($item.Name -eq 'config.txt' -and $hadConfig) { continue }
        Copy-Item -LiteralPath $item.FullName -Destination $vr -Recurse -Force
    }
    if ($hadConfig) { Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'VR/config.txt') -Destination (Join-Path $vr 'config.default.txt') -Force }
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'l4d2vr.nut') -Destination $scripts -Force
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'openvr_api.dll') -Destination $Game -Force
    foreach ($name in 'Common.ps1', 'Launch.ps1') { Copy-Item -LiteralPath (Join-Path $PSScriptRoot $name) -Destination $vr -Force }
    if ($env:OS -eq 'Windows_NT') {
        Get-ChildItem -LiteralPath $vr -Recurse -File | Unblock-File -ErrorAction SilentlyContinue
        Unblock-File -LiteralPath (Join-Path $Game 'openvr_api.dll') -ErrorAction SilentlyContinue
    }

    Say 'Building the hands and arms from your own game files...' 'Eller ve kollar kendi oyun dosyalarindan hazirlaniyor...'
    $source = Join-Path $PSScriptRoot 'AssetBuilder.cs'
    if ($PSVersionTable.PSVersion.Major -le 5) {
        Add-Type -Path $source -ReferencedAssemblies 'System', 'System.Drawing' -IgnoreWarnings
        $problems = [L4D2VR.AssetBuilder]::Build((Resolve-Path -LiteralPath $Game).ProviderPath, (Resolve-Path -LiteralPath $Gloves).ProviderPath)
        foreach ($problem in $problems) { Say "Could not build $problem" "Hazirlanamadi: $problem" 'Yellow' }
    }
    else { Say 'Skipped: this needs Windows PowerShell 5.1. Use Install.bat.' 'Atlandi: Windows PowerShell 5.1 gerekiyor. Install.bat ile calistir.' 'Yellow' }

    if (-not $NoShortcut) {
        $shell = New-Object -ComObject WScript.Shell
        $shortcut = $shell.CreateShortcut((Join-Path ([Environment]::GetFolderPath('Desktop')) 'L4D2 VR.lnk'))
        $shortcut.TargetPath = Join-Path $env:SystemRoot 'System32\WindowsPowerShell\v1.0\powershell.exe'
        $shortcut.Arguments = '-NoProfile -ExecutionPolicy Bypass -File "' + (Join-Path $vr 'Launch.ps1') + '"'
        $shortcut.WorkingDirectory = $Game
        $shortcut.IconLocation = Join-Path $Game 'left4dead2.ico'
        $shortcut.Save()
    }
    Write-Host ''
    Say 'Done. Start the game with "L4D2 VR" on your desktop.' 'Tamam. Oyunu masaustundeki "L4D2 VR" ile ac.' 'Green'
}
catch [UnauthorizedAccessException] {
    Say 'Windows does not allow writing to the game folder. Right-click Install.bat, "Run as administrator".' 'Oyun klasorune yazilamadi. Install.bat dosyasina sag tikla, "Yonetici olarak calistir" de.' 'Red'
    exit 1
}
catch {
    Say "It did not work: $_" "Olmadi: $_" 'Red'
    Write-Host $_.ScriptStackTrace
    exit 1
}
