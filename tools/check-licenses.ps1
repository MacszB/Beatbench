# check-licenses.ps1 - fails when a third-party component has no entry in
# THIRD_PARTY.json, or an entry has no licence file in licenses/.
# Runs as the CMake test "check-licenses" (plan: Licence compliance).
#
# Checks:
#   1. every entry names at least one licence file, and each exists in licenses/
#   2. every git submodule (.gitmodules) has an entry with a matching "submodule"
#   3. every FetchContent dependency in <BuildDir>/_deps has an entry with a
#      matching "fetchContent" name
#   4. every DLL in the build output (outside _deps and CMakeFiles) is listed in
#      some entry's "dlls"

[CmdletBinding()]
param(
    [string]$RepoRoot = (Split-Path -Parent $PSScriptRoot),
    [string]$BuildDir = ''
)

$ErrorActionPreference = 'Stop'
$problems = [System.Collections.Generic.List[string]]::new()

$manifestPath = Join-Path $RepoRoot 'THIRD_PARTY.json'
if (-not (Test-Path $manifestPath)) { Write-Host "FAIL: $manifestPath is missing"; exit 1 }
$components = @((Get-Content $manifestPath -Raw | ConvertFrom-Json).components)
$licenseDir = Join-Path $RepoRoot 'licenses'

# 1. licence files
foreach ($c in $components) {
    foreach ($key in 'name', 'version', 'license', 'source', 'usedIn') {
        if (-not $c.$key) { $problems.Add("'$($c.name)': no '$key'") }
    }
    $files = @($c.licenseFiles)
    if ($files.Count -eq 0) { $problems.Add("'$($c.name)': no licence file listed") }
    foreach ($f in $files) {
        if (-not (Test-Path (Join-Path $licenseDir $f))) { $problems.Add("'$($c.name)': licenses/$f is missing") }
    }
}

# 2. submodules
$gitmodules = Join-Path $RepoRoot '.gitmodules'
if (Test-Path $gitmodules) {
    $paths = Select-String -Path $gitmodules -Pattern '^\s*path\s*=\s*(.+)$' | ForEach-Object { $_.Matches[0].Groups[1].Value.Trim() }
    foreach ($p in $paths) {
        if (-not ($components | Where-Object { $_.submodule -eq $p })) { $problems.Add("submodule '$p' has no THIRD_PARTY.json entry") }
    }
}

if ($BuildDir -and (Test-Path $BuildDir)) {
    # 3. FetchContent dependencies (folders named <name>-src)
    $deps = Join-Path $BuildDir '_deps'
    if (Test-Path $deps) {
        foreach ($d in Get-ChildItem $deps -Directory -Filter '*-src') {
            $name = $d.Name -replace '-src$', ''
            if (-not ($components | Where-Object { $_.fetchContent -eq $name })) { $problems.Add("FetchContent dependency '$name' has no THIRD_PARTY.json entry") }
        }
    }

    # 4. DLLs in the build output
    $known = @($components | ForEach-Object { @($_.dlls) } | Where-Object { $_ })
    $dlls = Get-ChildItem $BuildDir -Recurse -File -Filter '*.dll' -ErrorAction SilentlyContinue |
            Where-Object { $_.FullName -notmatch '[\\/](_deps|CMakeFiles)[\\/]' }
    foreach ($dll in $dlls) {
        if ($known -notcontains $dll.Name) { $problems.Add("DLL '$($dll.Name)' in the build output has no THIRD_PARTY.json entry") }
    }
}

if ($problems.Count -gt 0) {
    Write-Host "Licence check FAILED ($($problems.Count) problem(s)):"
    $problems | ForEach-Object { Write-Host "  - $_" }
    exit 1
}
Write-Host "Licence check passed: $($components.Count) components, every licence file present."
exit 0
