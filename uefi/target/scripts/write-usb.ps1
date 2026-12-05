<#
.SYNOPSIS
    Write uefi/build/minios-uefi.img to a USB stick (DD style) and verify it.

.DESCRIPTION
    minios-uefi.img is a complete GPT disk image, so it must land at offset 0
    of the stick, not on a partition.  Windows refuses raw writes to
    \\.\PhysicalDriveN while any volume on that disk is mounted, and it refuses
    to take removable media offline ("Removable media cannot be set to
    offline"), so the write path is:

        1. lock and dismount every volume on the target disk,
        2. write the image to \\.\PhysicalDriveN,
        3. read it back and compare SHA256,
        4. close the volume handles (they remount by themselves).

    Step 1 and 4 are what dd-for-windows does; without them the write fails
    with "access denied" or blocks forever.

.EXAMPLE
    powershell -NoProfile -ExecutionPolicy Bypass -File uefi\tools\write-usb.ps1 -DiskNumber 1

.EXAMPLE
    powershell -NoProfile -ExecutionPolicy Bypass -File uefi\tools\write-usb.ps1 -DiskNumber 1 -Image D:\minios-uefi.img
#>
param(
    [Parameter(Mandatory = $true)][int]$DiskNumber,
    [string]$Image
)

$ErrorActionPreference = 'Stop'

# $PSScriptRoot is not populated yet while parameter defaults are evaluated.
if (-not $Image) {
    $Image = Join-Path (Split-Path -Parent $PSScriptRoot) 'build\minios-uefi.img'
}

Add-Type -TypeDefinition @"
using System;
using System.Runtime.InteropServices;
public static class MiniOsRawIo {
    [DllImport("kernel32.dll", SetLastError = true, CharSet = CharSet.Unicode)]
    public static extern IntPtr CreateFileW(string name, uint access, uint share,
                                            IntPtr sa, uint disp, uint flags, IntPtr templ);
    [DllImport("kernel32.dll", SetLastError = true)]
    public static extern bool DeviceIoControl(IntPtr h, uint code, IntPtr inBuf, uint inSize,
                                              IntPtr outBuf, uint outSize, out uint ret, IntPtr ov);
    [DllImport("kernel32.dll", SetLastError = true)]
    public static extern bool CloseHandle(IntPtr h);
}
"@

$ACCESS_RW    = [uint32]3221225472       # GENERIC_READ | GENERIC_WRITE
$SHARE_RW     = [uint32]3                # FILE_SHARE_READ | FILE_SHARE_WRITE
$OPEN_EXISTING = 3
$FSCTL_LOCK_VOLUME     = [uint32]0x00090018
$FSCTL_DISMOUNT_VOLUME = [uint32]0x00090020

$path = '\\.\PhysicalDrive' + $DiskNumber
if (-not (Test-Path $Image)) { throw "image not found: $Image" }

$bytes = [System.IO.File]::ReadAllBytes($Image)
if ($bytes.Length -eq 0) { throw "image is empty: $Image" }
if ($bytes.Length % 512 -ne 0) { throw "image size $($bytes.Length) is not a multiple of 512" }
$sha  = [System.Security.Cryptography.SHA256]::Create()
$want = [BitConverter]::ToString($sha.ComputeHash($bytes)).Replace('-', '')

$disk = Get-Disk -Number $DiskNumber
if ($disk.BusType -ne 'USB') { throw "disk $DiskNumber ($($disk.FriendlyName)) is $($disk.BusType), not USB; refusing to write" }
if ($disk.Size -lt $bytes.Length) { throw "disk $DiskNumber is smaller than the image" }

Write-Output ("target      : disk {0} {1} ({2} bytes, {3})" -f $disk.Number, $disk.FriendlyName, $disk.Size, $disk.PartitionStyle)
Write-Output ("image       : {0} ({1} bytes)" -f $Image, $bytes.Length)
Write-Output ("image sha256: {0}" -f $want)

# Lock + dismount every volume on the target so the raw device is writable.
$volumes = @()
foreach ($part in (Get-CimInstance -Namespace root\Microsoft\Windows\Storage -ClassName MSFT_Partition |
                   Where-Object { $_.DiskNumber -eq $DiskNumber })) {
    foreach ($ap in $part.AccessPaths) { $volumes += $ap.TrimEnd('\') }
}

$handles = @()
foreach ($vol in $volumes) {
    $h = [MiniOsRawIo]::CreateFileW($vol, $ACCESS_RW, $SHARE_RW, [IntPtr]::Zero, $OPEN_EXISTING, 0, [IntPtr]::Zero)
    if ($h -eq [IntPtr]::Zero -or $h.ToInt64() -eq -1) {
        throw ("cannot open volume {0} (error {1})" -f $vol, [Runtime.InteropServices.Marshal]::GetLastWin32Error())
    }
    $handles += $h
    $r = [uint32]0
    if (-not [MiniOsRawIo]::DeviceIoControl($h, $FSCTL_LOCK_VOLUME, [IntPtr]::Zero, 0, [IntPtr]::Zero, 0, [ref]$r, [IntPtr]::Zero)) {
        throw ("cannot lock volume {0} (error {1})" -f $vol, [Runtime.InteropServices.Marshal]::GetLastWin32Error())
    }
    [MiniOsRawIo]::DeviceIoControl($h, $FSCTL_DISMOUNT_VOLUME, [IntPtr]::Zero, 0, [IntPtr]::Zero, 0, [ref]$r, [IntPtr]::Zero) | Out-Null
    Write-Output ("locked      : {0}" -f $vol)
}

try {
    $fs = New-Object System.IO.FileStream($path, 'Open', 'ReadWrite', 'ReadWrite')
    try {
        $chunk = 4MB
        $off = 0
        while ($off -lt $bytes.Length) {
            $len = [Math]::Min($chunk, $bytes.Length - $off)
            $fs.Write($bytes, $off, $len)
            $off += $len
        }
        $fs.Flush($true)
    } finally { $fs.Dispose() }
    Write-Output ("written     : {0} bytes" -f $off)

    Start-Sleep -Milliseconds 500
    $fs2 = New-Object System.IO.FileStream($path, 'Open', 'Read', 'ReadWrite')
    try {
        $buf = New-Object byte[] $bytes.Length
        $got = 0
        while ($got -lt $buf.Length) {
            $x = $fs2.Read($buf, $got, $buf.Length - $got)
            if ($x -le 0) { break }
            $got += $x
        }
    } finally { $fs2.Dispose() }
    $readback = [BitConverter]::ToString($sha.ComputeHash($buf)).Replace('-', '')
    Write-Output ("readback    : {0} bytes sha256={1}" -f $got, $readback)
    if ($got -ne $bytes.Length -or $readback -ne $want) {
        throw "read-back mismatch: the stick does not hold the image"
    }
    Write-Output "verify      : OK"
} finally {
    foreach ($h in $handles) { [MiniOsRawIo]::CloseHandle($h) | Out-Null }
    Start-Sleep -Seconds 2
    $disk = Get-Disk -Number $DiskNumber
    Write-Output ("disk state  : {0}, offline={1}" -f $disk.OperationalStatus, $disk.IsOffline)
}
