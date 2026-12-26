# Task 4 on Windows: installs what is missing and downloads the reference source.
# Everything it installs is written to private\installed-by-setup.txt, so cleanup removes only that.
# Use -CheckOnly for tools and files. -CheckReferences also verifies local references.
param([switch]$CheckOnly, [switch]$CheckReferences)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$private = Join-Path $root 'private'
$log = Join-Path $private 'installed-by-setup.txt'
$sessionPath = $env:Path
$refs = @{ 'melee-unlocked' = 'https://github.com/Hero88go/melee-unlocked.git'; 'melee-decomp' = 'https://github.com/doldecomp/melee.git' }
$probes = @{
    'melee-unlocked' = @('port/recomp/gekko.py', 'port/runtime/mu_net/rollback_session.cpp')
    'melee-decomp' = @('configure.py', 'tools/project.py')
}

function Test-LocalReferences {
    if (-not (Has-Command git)) { return $false }
    $ok = $true
    foreach ($name in $refs.Keys) {
        $dir = Join-Path $private "refs\$name"
        if (-not (Test-Path -LiteralPath (Join-Path $dir '.git'))) {
            Write-Host "$name missing"
            $ok = $false
            continue
        }
        $origin = & git -C $dir config --get remote.origin.url
        $expected = $refs[$name] -replace '\.git$', ''
        if ($LASTEXITCODE -ne 0 -or ($origin -replace '\.git$', '' -replace '^git@github.com:', 'https://github.com/') -ne $expected) {
            Write-Host "$name has an unexpected or unreadable origin"
            $ok = $false
            continue
        }
        $revision = & git -C $dir rev-parse --verify 'HEAD^{commit}'
        if ($LASTEXITCODE -ne 0) {
            Write-Host "$name has no readable commit"
            $ok = $false
            continue
        }
        foreach ($file in $probes[$name]) {
            & git -C $root check-ignore -q -- "private/refs/$name/$file"
            if ($LASTEXITCODE -ne 0 -or -not (Test-Path -LiteralPath (Join-Path $dir $file) -PathType Leaf)) {
                Write-Host "$name missing or unprotected file $file"
                $ok = $false
                continue
            }
            & git -C $dir ls-files --error-unmatch -- $file | Out-Null
            if ($LASTEXITCODE -ne 0) {
                Write-Host "$name untracked file $file"
                $ok = $false
            }
        }
        Write-Host "$name @ $revision"
    }
    return $ok
}

function Update-Path {
    # Keep tools provided by the calling shell, including portable installations.
    $env:Path = $sessionPath + ';' + [Environment]::GetEnvironmentVariable('Path', 'Machine') + ';' + [Environment]::GetEnvironmentVariable('Path', 'User') + ';' + "$env:ProgramFiles\LLVM\bin"
}
function Has-Command($name) { [bool](Get-Command $name -ErrorAction SilentlyContinue) }
function Find-Python312 {
    foreach ($exe in 'python.exe', 'py.exe') {
        $app = Get-Command $exe -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1
        if (-not $app) { continue }
        if ($exe -eq 'python.exe' -and $app.Source -like '*\Microsoft\WindowsApps\python.exe') { continue }
        $options = @()
        if ($exe -eq 'py.exe') { $options = @('-3.12') }
        try {
            $version = & $app.Source @options --version 2>$null
            if ($LASTEXITCODE -eq 0 -and $version -match '^Python 3\.12\.') {
                return @{ Exe = $app.Source; Options = $options }
            }
        } catch { continue }
    }
}
function Test-FileAudit {
    $python = Find-Python312
    if (-not $python -or -not (Has-Command git)) {
        Write-Host 'File audit unavailable. Git and Python 3.12 are required.'
        return $false
    }
    $options = $python.Options
    & $python.Exe @options (Join-Path $root 'tests\test_no_game_files.py') | Out-Host
    return ($LASTEXITCODE -eq 0)
}
function Test-Clang23 {
    if (-not (Has-Command clang)) { return $false }
    $version = & clang --version
    return ($LASTEXITCODE -eq 0 -and ($version -join ' ') -match 'clang version 23\.')
}
function Has-VsTools {
    $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    if (-not (Test-Path $vswhere)) { return $false }
    [bool](& $vswhere -products * -version '[17.0,18.0)' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath)
}

Update-Path
$items = @(
    @{ Name = 'Git';          Id = 'Git.Git';            Test = { Has-Command git } },
    @{ Name = 'Python 3.12';  Id = 'Python.Python.3.12'; Test = { [bool](Find-Python312) } },
    @{ Name = 'CMake';        Id = 'Kitware.CMake';      Test = { Has-Command cmake } },
    @{ Name = 'Ninja';        Id = 'Ninja-build.Ninja';  Test = { Has-Command ninja } },
    @{ Name = 'LLVM / Clang 23'; Id = 'LLVM.LLVM';       Test = { Test-Clang23 } },
    @{ Name = 'Visual Studio 2022 Build Tools (C++)'; Id = 'Microsoft.VisualStudio.2022.BuildTools'; Test = { Has-VsTools }
       Override = '--quiet --wait --norestart --add Microsoft.VisualStudio.Workload.VCTools --includeRecommended' }
)

$free = [math]::Round([IO.DriveInfo]::new([IO.Path]::GetPathRoot($root)).AvailableFreeSpace / 1GB, 1)
Write-Host "Free disk space: $free GB"
$missing = @($items | Where-Object { -not (& $_.Test) })
foreach ($i in $items) { Write-Host ("{0,-40} {1}" -f $i.Name, $(if ($missing -contains $i) { 'missing' } else { 'already installed' })) }
if ($CheckOnly -or $CheckReferences) {
    $clean = Test-FileAudit
    if (-not $clean) { exit 2 }
    if ($missing.Count) { exit 1 }
    if ($CheckReferences -and -not (Test-LocalReferences)) { exit 3 }
    return
}
if ((Has-Command clang) -and -not (Test-Clang23)) {
    throw 'Another Clang version is first on PATH. Select Clang 23 before running setup.'
}
foreach ($d in 'dumps', 'generated', 'stats', 'refs') { New-Item -ItemType Directory -Force -Path (Join-Path $private $d) | Out-Null }

if ($missing.Count -and -not (Has-Command winget)) { throw 'winget was not found. Install "App Installer" from the Microsoft Store and run this again.' }
foreach ($i in $missing) {
    Write-Host "`nInstalling $($i.Name)..."
    $a = @('install', '--id', $i.Id, '--exact', '--source', 'winget', '--accept-package-agreements', '--accept-source-agreements', '--silent')
    if ($i.Override) { $a = @($a | Where-Object { $_ -ne '--silent' }) + @('--override', $i.Override) }
    & winget @a
    Update-Path
    if (& $i.Test) { Add-Content -Path $log -Value $i.Id } else { Write-Warning "$($i.Name) did not install correctly." }
}

foreach ($name in $refs.Keys) {
    $to = Join-Path $private "refs\$name"
    if (Test-Path (Join-Path $to '.git')) { Write-Host "$name is already here"; continue }
    if (Has-Command git) { & git clone --depth 1 $refs[$name] $to }
}

Write-Host "`nResult:"
$bad = 0
foreach ($i in $items) { $ok = [bool](& $i.Test); if (-not $ok) { $bad++ }; Write-Host ("{0,-40} {1}" -f $i.Name, $(if ($ok) { 'OK' } else { 'MISSING' })) }
if (-not (Test-LocalReferences)) { throw 'Reference check failed. Inspect the local checkouts.' }
if (Has-Command clang) { Write-Host (& clang --version | Select-Object -First 1) }
if ($bad) { throw "Not ready: $bad required items missing." }
if (-not (Test-FileAudit)) { throw 'File audit failed or incomplete. Stop before sharing.' }
Write-Host 'Local tools and file checks passed. Keep private data out of this public repository.'
