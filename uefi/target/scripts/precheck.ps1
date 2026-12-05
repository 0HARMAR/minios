Get-Disk | Format-Table Number,FriendlyName,BusType,Size,PartitionStyle,OperationalStatus -AutoSize
Write-Output "=== volumes ==="
Get-Volume | Format-Table DriveLetter,FileSystemLabel,DriveType,Size -AutoSize
Write-Output "=== fwbootmgr ==="
bcdedit /enum "{fwbootmgr}"
