# devshell.ps1 - turns the current PowerShell into a VS 2026 x64 developer shell,
# so cl, cmake and ninja work. Dot-source it:  . .\tools\devshell.ps1

# already a developer shell (a build machine that set one up, e.g. GitHub Actions): nothing to do
if ($env:VCToolsInstallDir) { return }
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
if (-not (Test-Path $vswhere)) { throw 'vswhere.exe not found: install Visual Studio 2026 with the C++ workload (run tools/check-env.ps1).' }

$vsPath = & $vswhere -products * -version '[18.0,19.0)' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath | Select-Object -First 1
if (-not $vsPath) { throw 'No Visual Studio 2026 with C++ tools found (run tools/check-env.ps1).' }

# VsDevCmd calls vswhere by name, so put its folder on PATH first.
$installerDir = Split-Path -Parent $vswhere
if (($env:Path -split ';') -notcontains $installerDir) { $env:Path = "$installerDir;$env:Path" }

Import-Module (Join-Path $vsPath 'Common7\Tools\Microsoft.VisualStudio.DevShell.dll')
Enter-VsDevShell -VsInstallPath $vsPath -SkipAutomaticLocation -DevCmdArguments '-arch=x64 -host_arch=x64' | Out-Null
Write-Host "VS developer shell ready: $vsPath"
