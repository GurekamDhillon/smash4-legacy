# SPDX-License-Identifier: GPL-3.0-or-later
# Resolve a real interpreter for both setup and the local build. No installs.
function Find-Python312 {
    $candidates = @()
    if ($env:LOCALAPPDATA) {
        $candidates += Join-Path $env:LOCALAPPDATA 'Programs\Python\Python312\python.exe'
    }
    foreach ($name in 'python.exe', 'py.exe') {
        $candidates += @(Get-Command $name -All -CommandType Application -ErrorAction SilentlyContinue |
            Select-Object -ExpandProperty Source)
    }
    Select-Python312 $candidates
}

function Select-Python312($Candidates, [scriptblock]$Probe = {
    param($File, $Options)
    $path = & $File @Options -I -c 'import sys; print(sys.executable) if sys.version_info[:2] == (3, 12) else sys.exit(1)' 2>$null
    if ($LASTEXITCODE -eq 0 -and $path -and (Test-Path -LiteralPath $path -PathType Leaf)) { $path }
}) {
    foreach ($file in $Candidates) {
        if (-not $file -or $file -like '*\WindowsApps\*') { continue }
        $options = @()
        if ([IO.Path]::GetFileName($file) -eq 'py.exe') { $options = @('-3.12') }
        try {
            $exe = & $Probe $file $options
            if ($exe -and $exe -notlike '*\WindowsApps\*') {
                return @{ Exe = $exe; Options = @() }
            }
        } catch { continue }
    }
}

if ($MyInvocation.InvocationName -ne '.') {
    $python = Find-Python312
    if ($python) { $python.Exe }
}
