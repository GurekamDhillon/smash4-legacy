# Task 4 on Windows: installs what is missing and downloads the reference source.
# Everything it installs is written to private\installed-by-setup.txt, so cleanup removes only that.
# Use -CheckOnly to see what is missing without installing anything.
param([switch]$CheckOnly)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$private = Join-Path $root 'private'
$log = Join-Path $private 'installed-by-setup.txt'
foreach ($d in 'dumps', 'generated', 'stats', 'refs') { New-Item -ItemType Directory -Force -Path (Join-Path $private $d) | Out-Null }

function Update-Path {
    $env:Path = [Environment]::GetEnvironmentVariable('Path', 'Machine') + ';' + [Environment]::GetEnvironmentVariable('Path', 'User') + ';' + "$env:ProgramFiles\LLVM\bin"
}
function Has-Command($name) { [bool](Get-Command $name -ErrorAction SilentlyContinue) }
function Has-Python { try { (& py -3.12 --version 2>$null) -match '3\.12' } catch { $false } }
function Has-VsTools {
    $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    if (-not (Test-Path $vswhere)) { return $false }
    [bool](& $vswhere -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath)
}

Update-Path
$items = @(
    @{ Name = 'Git';          Id = 'Git.Git';            Test = { Has-Command git } },
    @{ Name = 'Python 3.12';  Id = 'Python.Python.3.12'; Test = { Has-Python } },
    @{ Name = 'CMake';        Id = 'Kitware.CMake';      Test = { Has-Command cmake } },
    @{ Name = 'Ninja';        Id = 'Ninja-build.Ninja';  Test = { Has-Command ninja } },
    @{ Name = 'LLVM / Clang'; Id = 'LLVM.LLVM';          Test = { Has-Command clang } },
    @{ Name = 'Visual Studio 2022 Build Tools (C++)'; Id = 'Microsoft.VisualStudio.2022.BuildTools'; Test = { Has-VsTools }
       Override = '--quiet --wait --norestart --add Microsoft.VisualStudio.Workload.VCTools --includeRecommended' }
)

$free = [math]::Round((Get-PSDrive -Name $root.Substring(0, 1)).Free / 1GB, 1)
Write-Host "Free disk space: $free GB"
$missing = @($items | Where-Object { -not (& $_.Test) })
foreach ($i in $items) { Write-Host ("{0,-40} {1}" -f $i.Name, $(if ($missing -contains $i) { 'missing' } else { 'already installed' })) }
if ($CheckOnly) { return }

if ($missing.Count -and -not (Has-Command winget)) { throw 'winget was not found. Install "App Installer" from the Microsoft Store and run this again.' }
foreach ($i in $missing) {
    Write-Host "`nInstalling $($i.Name)..."
    $a = @('install', '--id', $i.Id, '--exact', '--source', 'winget', '--accept-package-agreements', '--accept-source-agreements', '--silent')
    if ($i.Override) { $a = @($a | Where-Object { $_ -ne '--silent' }) + @('--override', $i.Override) }
    & winget @a
    Update-Path
    if (& $i.Test) { Add-Content -Path $log -Value $i.Id } else { Write-Warning "$($i.Name) did not install correctly." }
}

$refs = @{ 'melee-unlocked' = 'https://github.com/Hero88go/melee-unlocked.git'; 'melee-decomp' = 'https://github.com/doldecomp/melee.git' }
foreach ($name in $refs.Keys) {
    $to = Join-Path $private "refs\$name"
    if (Test-Path (Join-Path $to '.git')) { Write-Host "$name is already here"; continue }
    if (Has-Command git) { & git clone --depth 1 $refs[$name] $to }
}

Write-Host "`nResult:"
$bad = 0
foreach ($i in $items) { $ok = [bool](& $i.Test); if (-not $ok) { $bad++ }; Write-Host ("{0,-40} {1}" -f $i.Name, $(if ($ok) { 'OK' } else { 'MISSING' })) }
foreach ($name in $refs.Keys) { $ok = Test-Path (Join-Path $private "refs\$name\.git"); if (-not $ok) { $bad++ }; Write-Host ("{0,-40} {1}" -f $name, $(if ($ok) { 'OK' } else { 'MISSING' })) }
if (Has-Command clang) { Write-Host (& clang --version | Select-Object -First 1) }
if (Has-Python) { & py -3.12 (Join-Path $root 'tests\test_no_game_files.py') }
Write-Host $(if ($bad) { "Not ready: $bad missing. Send this text to Claude." } else { 'Ready for Task 5.' })
