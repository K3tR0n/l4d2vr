# Makes L4D2VR.zip for a release out of the last build. Run it after build.bat.
param([string]$Dll = (Join-Path $PSScriptRoot '../Release/d3d9.dll'), [string]$Out = (Join-Path $PSScriptRoot '../Release/package'))
$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot
if (Test-Path -LiteralPath $Out) { Remove-Item -LiteralPath $Out -Recurse -Force }
$files = Join-Path $Out 'files'
$vr = Join-Path $files 'VR'
New-Item -ItemType Directory -Force -Path $vr, (Join-Path $vr 'music') | Out-Null
Copy-Item (Join-Path $PSScriptRoot 'Install.bat'), (Join-Path $PSScriptRoot 'Uninstall.bat') $Out
foreach ($name in 'Common.ps1', 'Install.ps1', 'Uninstall.ps1', 'Launch.ps1', 'AssetBuilder.cs') { Copy-Item (Join-Path $PSScriptRoot $name) $files }
Copy-Item (Join-Path $PSScriptRoot 'config.txt') $vr
Copy-Item (Join-Path $PSScriptRoot 'music.txt') (Join-Path $vr 'music/README.txt')
Copy-Item $Dll (Join-Path $vr 'd3d9.dll')
Copy-Item (Join-Path $repo 'L4D2VR/SteamVRActionManifest') $vr -Recurse
Copy-Item (Join-Path $repo 'L4D2VR/l4d2vr_capsule_main.png'), (Join-Path $repo 'L4D2VR/l4d2vr_portrait_main.png'), (Join-Path $PSScriptRoot 'manifest.vrmanifest') $vr
Copy-Item (Join-Path $repo 'L4D2VR/scripts/l4d2vr.nut') $files
Copy-Item (Join-Path $repo 'thirdparty/openvr/bin/win32/openvr_api.dll') $files
Copy-Item (Join-Path $repo 'README.md'), (Join-Path $repo 'README.tr.md') $Out
$licenses = Join-Path $files 'licenses'
New-Item -ItemType Directory -Force -Path $licenses | Out-Null
Copy-Item (Join-Path $repo 'dxvk/LICENSE') (Join-Path $licenses 'dxvk.txt')
Copy-Item (Join-Path $repo 'thirdparty/minhook/LICENSE.txt') (Join-Path $licenses 'minhook.txt')
Copy-Item (Join-Path $PSScriptRoot 'openvr-license.txt') (Join-Path $licenses 'openvr.txt')
$zip = Join-Path (Split-Path -Parent $Out) 'L4D2VR.zip'
if (Test-Path -LiteralPath $zip) { Remove-Item -LiteralPath $zip -Force }
Compress-Archive -Path (Join-Path $Out '*') -DestinationPath $zip
Write-Host $zip
