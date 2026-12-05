param([int]$DiskNumber = 1)
$ErrorActionPreference = 'Stop'
$Root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$Image = Join-Path $Root 'uefi\build\minios-uefi.img'
& "$PSScriptRoot\scripts\write-usb.ps1" -DiskNumber $DiskNumber -Image $Image
