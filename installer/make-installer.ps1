# Builds the ReelCut downloads into installer\Output:
#   ReelCut-Setup-<version>.exe   Inno Setup installer (also runs the Visual C++ runtime setup)
#   ReelCut-windows-x64.zip       the same program files, unzip and run bin\reelcut.exe
#
# Before running it:
#   1. Build and deploy ReelCut: build-windows.bat (makes dist\ReelCut).
#   2. winget install JRSoftware.InnoSetup
#
# ffmpeg.exe / ffprobe.exe are not bundled; see THIRD-PARTY-NOTICES.txt.
#
# Example:
#   .\installer\make-installer.ps1 -Version 0.2.0

param(
    [string] $DistDir = (Join-Path $PSScriptRoot "..\dist\ReelCut"),
    [string] $VcRedist = "${env:ProgramFiles}\Microsoft Visual Studio\2022\Professional\VC\Redist\MSVC\v143\vc_redist.x64.exe",
    [string] $Version = "0.2.0"
)
$ErrorActionPreference = "Stop"
$here = $PSScriptRoot
$stage = Join-Path $here "stage"
$output = Join-Path $here "Output"

function Assert-Path($p, $what) { if (-not (Test-Path $p)) { throw "$what not found: $p" } }
Assert-Path "$DistDir\bin\reelcut.exe" "ReelCut (run build-windows.bat first)"
if (-not (Test-Path $VcRedist)) {
    # Other Visual Studio editions keep it in the same place under their own folder.
    $VcRedist = Get-ChildItem "${env:ProgramFiles}\Microsoft Visual Studio\2022\*\VC\Redist\MSVC\v143\vc_redist.x64.exe" -ErrorAction SilentlyContinue |
                Select-Object -First 1 -ExpandProperty FullName
}
Assert-Path $VcRedist "Visual C++ runtime installer (vc_redist.x64.exe)"

if (Test-Path $stage) { Remove-Item $stage -Recurse -Force }
$null = New-Item -ItemType Directory "$stage\app", "$stage\licenses"
$null = New-Item -ItemType Directory -Force $output

Copy-Item "$DistDir\*" "$stage\app" -Recurse
Copy-Item $VcRedist $stage
Copy-Item "$here\..\LICENSE" "$stage\licenses\LICENSE.txt"
Copy-Item "$here\THIRD-PARTY-NOTICES.txt" "$stage\licenses"
Get-ChildItem $stage -Recurse -File | Unblock-File

# Installer
$iscc = @("$env:LOCALAPPDATA\Programs\Inno Setup 6\ISCC.exe", "${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe") |
        Where-Object { Test-Path $_ } | Select-Object -First 1
if (-not $iscc) { throw "Inno Setup not found: winget install JRSoftware.InnoSetup" }
& $iscc /Q "/DAppVersion=$Version" (Join-Path $here "ReelCut.iss")
if ($LASTEXITCODE -ne 0) { throw "Inno Setup failed ($LASTEXITCODE)" }

# Zip: a ReelCut folder with bin\, plugins\, translations\ and licenses\
$zipRoot = Join-Path $stage "zip\ReelCut"
$null = New-Item -ItemType Directory $zipRoot
Copy-Item "$stage\app\*" $zipRoot -Recurse
Copy-Item "$stage\licenses" $zipRoot -Recurse
$zip = Join-Path $output "ReelCut-windows-x64.zip"
if (Test-Path $zip) { Remove-Item $zip }
Compress-Archive -Path $zipRoot -DestinationPath $zip -CompressionLevel Optimal

Get-Item (Join-Path $output "ReelCut-Setup-$Version.exe"), $zip
