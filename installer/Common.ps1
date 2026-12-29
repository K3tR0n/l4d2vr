# Shared by the other scripts. Only plain ASCII, Windows PowerShell 5.1 reads files without a mark as ANSI.
$ErrorActionPreference = 'Stop'
$IsTurkish = (Get-UICulture).TwoLetterISOLanguageName -eq 'tr'

function Say([string]$english, [string]$turkish, [string]$color = 'Gray') {
    if ($IsTurkish) { Write-Host $turkish -ForegroundColor $color } else { Write-Host $english -ForegroundColor $color }
}

function Get-SteamPath {
    foreach ($place in @(@('HKCU:\Software\Valve\Steam', 'SteamPath'), @('HKLM:\SOFTWARE\WOW6432Node\Valve\Steam', 'InstallPath'))) {
        $key = Get-ItemProperty -Path $place[0] -ErrorAction SilentlyContinue
        if ($key -and $key.($place[1]) -and (Test-Path -LiteralPath $key.($place[1]))) { return $key.($place[1]).Replace('/', '\') }
    }
    return $null
}

# Every folder that Steam installs games to
function Get-SteamLibraries([string]$steam) {
    if (-not $steam) { return @() }
    $libraries = @($steam)
    $list = Join-Path $steam 'steamapps/libraryfolders.vdf'
    if (Test-Path -LiteralPath $list) {
        foreach ($match in [regex]::Matches([IO.File]::ReadAllText($list), '"path"\s+"([^"]+)"')) {
            $libraries += $match.Groups[1].Value.Replace('\\', '\')
        }
    }
    return @($libraries | Select-Object -Unique)
}

function Find-InLibraries([string[]]$libraries, [string]$path) {
    foreach ($library in $libraries) {
        $full = Join-Path $library (Join-Path 'steamapps/common' $path)
        if (Test-Path -LiteralPath $full) { return $full }
    }
    return $null
}

function Test-SameFile([string]$a, [string]$b) {
    if (-not (Test-Path -LiteralPath $a) -or -not (Test-Path -LiteralPath $b)) { return $false }
    return (Get-FileHash -LiteralPath $a).Hash -eq (Get-FileHash -LiteralPath $b).Hash
}

function Test-Running([string]$name) { return [bool](Get-Process -Name $name -ErrorAction SilentlyContinue) }
