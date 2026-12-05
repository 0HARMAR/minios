$ErrorActionPreference = 'Stop'
& "$PSScriptRoot\scripts\read-minios-log.ps1"
$f = Get-Item "$env:USERPROFILE\Desktop\MiniOSLog-current.bin" -ErrorAction SilentlyContinue
if ($f) { Write-Output ("bin_time=" + $f.LastWriteTime.ToString('yyyy-MM-dd HH:mm:ss') + " size=" + $f.Length) }
