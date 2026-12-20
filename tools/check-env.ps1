# check-env.ps1 - checks every tool Beatbench Native needs on Windows.
# Prints one line per tool: FOUND (with version) or MISSING, then a summary.
# Read-only: it installs and changes nothing.
# Exit code: 0 when every required tool is found, 1 otherwise.
# (The ASIO SDK and the UR22mkII driver are reported but do not fail the check:
#  the build falls back to WASAPI without them.)

[CmdletBinding()]
param(
    [string]$RepoRoot = (Split-Path -Parent $PSScriptRoot)
)

$ErrorActionPreference = 'Continue'
$results = [System.Collections.Generic.List[object]]::new()

function Add-Result([string]$Tool, [bool]$Found, [string]$Detail, [bool]$Required = $true) {
    $results.Add([pscustomobject]@{ Tool = $Tool; Found = $Found; Detail = $Detail; Required = $Required })
    $state = if ($Found) { 'FOUND  ' } elseif ($Required) { 'MISSING' } else { 'MISSING (optional)' }
    $colour = if ($Found) { 'Green' } elseif ($Required) { 'Red' } else { 'Yellow' }
    Write-Host ("{0,-34} {1} {2}" -f $Tool, $state, $Detail) -ForegroundColor $colour
}

function Get-FirstLine([scriptblock]$Block) {
    try { (& $Block 2>&1 | Select-Object -First 1 | Out-String).Trim() } catch { '' }
}

Write-Host "Beatbench Native environment check ($(Get-Date -Format 'yyyy-MM-dd HH:mm'))"
Write-Host "Repository root: $RepoRoot"
Write-Host ''

# 1. Windows 10/11 x64 and 10 GB+ free disk
$os = [Environment]::OSVersion
$is64 = [Environment]::Is64BitOperatingSystem
$osOk = $is64 -and $os.Version.Major -ge 10
Add-Result 'Windows 10/11 x64' $osOk ("{0} {1}" -f $os.VersionString, $(if ($is64) { 'x64' } else { '32-bit' }))

$drive = Get-PSDrive -Name ((Split-Path -Qualifier $RepoRoot).TrimEnd(':')) -ErrorAction SilentlyContinue
if ($drive) {
    $freeGb = [math]::Round($drive.Free / 1GB, 1)
    Add-Result "Free disk on $($drive.Name): (10 GB+)" ($freeGb -ge 10) "$freeGb GB free"
} else {
    Add-Result 'Free disk (10 GB+)' $false 'could not read the drive'
}

# 2. winget
$winget = Get-Command winget -ErrorAction SilentlyContinue
Add-Result 'winget' ([bool]$winget) $(if ($winget) { Get-FirstLine { winget --version } } else { 'install "App Installer" from the Microsoft Store' })

# 3. Visual Studio 2026 with the C++ tools (and ASan)
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$vsPath = $null
if (Test-Path $vswhere) {
    $vsName = Get-FirstLine { & $vswhere -products * -version '[18.0,19.0)' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property displayName }
    $vsPath = Get-FirstLine { & $vswhere -products * -version '[18.0,19.0)' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath }
    if ($vsName) {
        $vsVer = Get-FirstLine { & $vswhere -products * -version '[18.0,19.0)' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationVersion }
        Add-Result 'Visual Studio 2026 + C++ tools' $true "$vsName ($vsVer) at $vsPath"
        $asan = Get-FirstLine { & $vswhere -products * -version '[18.0,19.0)' -requires Microsoft.VisualStudio.Component.VC.ASAN -property installationPath }
        Add-Result 'VS component: C++ AddressSanitizer' ([bool]$asan) $(if ($asan) { 'installed' } else { 'add Microsoft.VisualStudio.Component.VC.ASAN' })
    } else {
        $other = Get-FirstLine { & $vswhere -products * -property displayName }
        Add-Result 'Visual Studio 2026 + C++ tools' $false $(if ($other) { "only found: $other" } else { 'vswhere present, no VS 2026 with C++' })
        $vsPath = $null
    }
} else {
    Add-Result 'Visual Studio 2026 + C++ tools' $false 'vswhere.exe not found (no Visual Studio installed)'
}

# 4. MSVC, CMake, Ninja (bundled with VS; fall back to PATH)
if ($vsPath) {
    $cl = Get-ChildItem -Path (Join-Path $vsPath 'VC\Tools\MSVC') -Filter cl.exe -Recurse -ErrorAction SilentlyContinue |
          Where-Object { $_.FullName -match 'Hostx64\\x64\\cl\.exe$' } | Sort-Object FullName -Descending | Select-Object -First 1
    Add-Result 'MSVC cl.exe (x64)' ([bool]$cl) $(if ($cl) { $cl.Directory.Parent.Parent.Parent.Name + " ($($cl.FullName))" } else { 'not in the VS install' })
} else {
    $clCmd = Get-Command cl -ErrorAction SilentlyContinue
    Add-Result 'MSVC cl.exe (x64)' ([bool]$clCmd) $(if ($clCmd) { $clCmd.Source } else { 'comes with the VS C++ workload' })
}

$cmakeExe = $null
if ($vsPath) {
    $c = Join-Path $vsPath 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe'
    if (Test-Path $c) { $cmakeExe = $c }
}
if (-not $cmakeExe) { $cmd = Get-Command cmake -ErrorAction SilentlyContinue; if ($cmd) { $cmakeExe = $cmd.Source } }
Add-Result 'CMake' ([bool]$cmakeExe) $(if ($cmakeExe) { (Get-FirstLine { & $cmakeExe --version }) + " ($cmakeExe)" } else { 'bundled with VS, or winget install Kitware.CMake' })

$ninjaExe = $null
if ($vsPath) {
    $n = Join-Path $vsPath 'Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja\ninja.exe'
    if (Test-Path $n) { $ninjaExe = $n }
}
if (-not $ninjaExe) { $cmd = Get-Command ninja -ErrorAction SilentlyContinue; if ($cmd) { $ninjaExe = $cmd.Source } }
Add-Result 'Ninja' ([bool]$ninjaExe) $(if ($ninjaExe) { 'ninja ' + (Get-FirstLine { & $ninjaExe --version }) + " ($ninjaExe)" } else { 'bundled with VS, or winget install Ninja-build.Ninja' })

# 5. Git (and core.longpaths)
$git = Get-Command git -ErrorAction SilentlyContinue
if ($git) {
    # Effective value: the repository's own setting wins over the global one.
    $lp = Get-FirstLine { git -C $RepoRoot config --get core.longpaths }
    Add-Result 'Git' $true ((Get-FirstLine { git --version }) + "; core.longpaths=$(if ($lp) { $lp } else { 'unset' })")
} else {
    Add-Result 'Git' $false 'winget install Git.Git'
}

# 6. Node.js LTS (tooling only)
# Also look in the default install folder: a shell started before the install
# still has the old PATH.
$nodeExe = (Get-Command node -ErrorAction SilentlyContinue).Source
if (-not $nodeExe -and (Test-Path "$env:ProgramFiles\nodejs\node.exe")) { $nodeExe = "$env:ProgramFiles\nodejs\node.exe" }
Add-Result 'Node.js LTS' ([bool]$nodeExe) $(if ($nodeExe) { (Get-FirstLine { & $nodeExe --version }) + " ($nodeExe)" } else { 'winget install OpenJS.NodeJS.LTS' })

# 7. Edge or Chrome (reference renders)
$browsers = @(
    "${env:ProgramFiles(x86)}\Microsoft\Edge\Application\msedge.exe",
    "$env:ProgramFiles\Microsoft\Edge\Application\msedge.exe",
    "$env:ProgramFiles\Google\Chrome\Application\chrome.exe",
    "${env:ProgramFiles(x86)}\Google\Chrome\Application\chrome.exe",
    "$env:LOCALAPPDATA\Google\Chrome\Application\chrome.exe"
) | Where-Object { $_ -and (Test-Path $_) }
Add-Result 'Edge or Chrome' ($browsers.Count -gt 0) $(if ($browsers) { $browsers[0] } else { 'install Chrome' })

# 8. Steinberg ASIO SDK (user step)
$asioH = Join-Path $RepoRoot 'external\asiosdk\common\asio.h'
Add-Result 'Steinberg ASIO SDK' (Test-Path $asioH) $(if (Test-Path $asioH) { "$asioH (used by the build)" } else { 'optional: unpack to external\asiosdk; until then the build uses the ASIO headers bundled with JUCE' }) $false

# 9. UR22mkII driver (user step)
$asioDrivers = @(Get-ChildItem 'HKLM:\SOFTWARE\ASIO' -ErrorAction SilentlyContinue | ForEach-Object { $_.PSChildName })
$ur = @(Get-PnpDevice -FriendlyName '*UR22*' -ErrorAction SilentlyContinue)
$urPresent = @($ur | Where-Object { $_.Status -eq 'OK' })
$steinbergAsio = @($asioDrivers | Where-Object { $_ -match 'Yamaha|Steinberg' })
Add-Result 'ASIO drivers installed' ($asioDrivers.Count -gt 0) $(if ($asioDrivers) { $asioDrivers -join ', ' } else { 'none registered' }) $false
Add-Result 'UR22mkII (Yamaha Steinberg USB)' (($steinbergAsio.Count -gt 0) -and ($urPresent.Count -gt 0)) ("driver: $(if ($steinbergAsio) { $steinbergAsio -join ', ' } else { 'not installed' }); device: $(if ($urPresent) { 'connected' } elseif ($ur) { 'seen, status ' + $ur[0].Status } else { 'not seen' })") $false

# Summary
Write-Host ''
$missing = @($results | Where-Object { -not $_.Found -and $_.Required })
$optional = @($results | Where-Object { -not $_.Found -and -not $_.Required })
if ($missing.Count -eq 0) {
    Write-Host 'All required tools found.' -ForegroundColor Green
} else {
    Write-Host ("Missing required: " + (($missing | ForEach-Object Tool) -join '; ')) -ForegroundColor Red
}
if ($optional.Count -gt 0) {
    Write-Host ("Missing optional (user steps): " + (($optional | ForEach-Object Tool) -join '; ')) -ForegroundColor Yellow
}
exit $(if ($missing.Count -eq 0) { 0 } else { 1 })
