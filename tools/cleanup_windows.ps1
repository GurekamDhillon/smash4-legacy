# Removes what setup_windows.ps1 added, and nothing else. Asks before each part.
# Never touches your game dumps, your Melee disc, private\dumps or private\stats.
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$private = Join-Path $root 'private'
$log = Join-Path $private 'installed-by-setup.txt'

foreach ($name in 'refs', 'generated') {
    $dir = Join-Path $private $name
    if ((Test-Path $dir) -and (Read-Host "Delete $dir ? (y/n)") -eq 'y') { Remove-Item -LiteralPath $dir -Recurse -Force }
}
if (-not (Test-Path $log)) { Write-Host 'Setup installed no programs on this PC.'; return }
$left = @()
foreach ($id in @(Get-Content $log | Where-Object { $_ } | Select-Object -Unique)) {
    if ((Read-Host "Uninstall $id ? Other projects may use it too. (y/n)") -eq 'y') {
        & winget uninstall --id $id --exact
        if ($LASTEXITCODE -ne 0) { $left += $id }
    } else { $left += $id }
}
if ($left.Count) { Set-Content -Path $log -Value $left } else { Remove-Item -LiteralPath $log }
