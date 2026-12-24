# Builds the Release app and then the installer (installer/Beatbench.iss) with Inno Setup 6.
#   .\tools\make-installer.ps1
# Output: build\installer\Beatbench-<version>-setup.exe
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
Set-Location $root

$iscc = @("${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe", "$env:ProgramFiles\Inno Setup 6\ISCC.exe", "$env:LOCALAPPDATA\Programs\Inno Setup 6\ISCC.exe") |
    Where-Object { Test-Path $_ } | Select-Object -First 1
if (-not $iscc) { throw 'Inno Setup 6 is not installed (winget install JRSoftware.InnoSetup)' }

. .\tools\devshell.ps1 *> $null
cmake --preset win-release | Out-Null
# (JUCE doesn't write the exe's version details again when only the version changed)
$rc = 'build\win-release\BeatbenchNative_artefacts\JuceLibraryCode\BeatbenchNative_resources.rc'
$now = (Select-String -Path CMakeLists.txt -Pattern 'project\(BeatbenchNative VERSION ([0-9.]+)').Matches[0].Groups[1].Value
if ((Test-Path $rc) -and -not (Select-String -Path $rc -SimpleMatch "$now\0" -Quiet)) { Remove-Item $rc }
cmake --build --preset win-release
if ($LASTEXITCODE -ne 0) { throw 'The build failed' }

$version = (Select-String -Path CMakeLists.txt -Pattern 'project\(BeatbenchNative VERSION ([0-9.]+)').Matches[0].Groups[1].Value
$src = Join-Path $root 'build\win-release\BeatbenchNative_artefacts\Release'
$out = Join-Path $root 'build\installer'
New-Item -ItemType Directory -Force $out | Out-Null
& $iscc /Q "/DAppVersion=$version" "/DSourceDir=$src" "/DOutDir=$out" (Join-Path $root 'installer\Beatbench.iss')
if ($LASTEXITCODE -ne 0) { throw 'Inno Setup failed' }
Get-ChildItem $out -Filter "Beatbench-$version-setup.exe" | Select-Object FullName, Length
