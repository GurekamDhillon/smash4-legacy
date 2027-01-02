# SPDX-License-Identifier: GPL-3.0-or-later
# The interpreter probe is mocked. No setup or external process.
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tools\python312.ps1')
$local = 'C:\Users\Test User\AppData\Local\Programs\Python\Python312\python.exe'
$alias = 'C:\Microsoft\WindowsApps\python.exe'
$old = 'C:\Python38\python.exe'
$launcher = 'C:\Windows\py.exe'
$seen = [Collections.Generic.List[string]]::new()
$probe = {
    param($File, $Options)
    $seen.Add($File)
    if ($file -eq $launcher -and $Options.Count -eq 1 -and $Options[0] -eq '-3.12') { $local }
    if ($file -eq $local -and $Options.Count -eq 0) { $file }
}
if (Select-Python312 @($old, $alias) $probe) { throw 'unsupported interpreter accepted' }
if ($seen.Contains($alias)) { throw 'Windows Store alias was probed' }
if ((Select-Python312 @($old, $alias, $local) $probe).Exe -ne $local) { throw 'local interpreter missed' }
if ((Select-Python312 @($old, $launcher) $probe).Exe -ne $local) { throw 'launcher option missing' }
if (Select-Python312 @($launcher) { throw 'no runtime' }) { throw 'missing runtime accepted' }
if (Select-Python312 @($old) { $alias }) { throw 'alias accepted as output' }
Write-Output 'PASS interpreter selection'
