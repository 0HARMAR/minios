$ErrorActionPreference='Continue'
Start-Transcript -Path C:\Users\hemin\rl.log -Force | Out-Null
Write-Output ("now=" + (Get-Date).ToString('yyyy-MM-dd HH:mm:ss'))
Write-Output ("boot=" + (Get-CimInstance Win32_OperatingSystem).LastBootUpTime)
try { & "$env:USERPROFILE\read-minios-log.ps1" } catch { Write-Output ("read_error: " + $_.Exception.Message) }
$f = Get-Item "$env:USERPROFILE\Desktop\MiniOSLog-current.bin" -ErrorAction SilentlyContinue
if ($f) { Write-Output ("bin_time=" + $f.LastWriteTime.ToString('yyyy-MM-dd HH:mm:ss') + " size=" + $f.Length) }
Stop-Transcript | Out-Null
