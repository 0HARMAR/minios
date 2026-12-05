$ErrorActionPreference = 'Stop'
bcdedit /set '{fwbootmgr}' bootsequence '{c0467918-59e1-11f0-b177-c0a7ee72f1ac}'
if ($LASTEXITCODE -ne 0) { throw "bcdedit failed: $LASTEXITCODE" }
Write-Output "bootsequence set"
shutdown /r /t 2 /f
