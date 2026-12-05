$ErrorActionPreference = 'Stop'
$sig = @'
using System;
using System.Runtime.InteropServices;
public static class FwLog {
    [DllImport("kernel32.dll", SetLastError=true, CharSet=CharSet.Unicode)]
    public static extern bool GetFirmwareEnvironmentVariableW(string name, string guid, byte[] buffer, int size);
    [DllImport("kernel32.dll")]
    public static extern IntPtr GetCurrentProcess();
    [DllImport("advapi32.dll", SetLastError=true)]
    public static extern bool OpenProcessToken(IntPtr process, uint access, out IntPtr token);
    [DllImport("advapi32.dll", SetLastError=true, CharSet=CharSet.Unicode)]
    public static extern bool LookupPrivilegeValueW(string system, string name, out long luid);
    [DllImport("advapi32.dll", SetLastError=true)]
    public static extern bool AdjustTokenPrivileges(IntPtr token, bool disable, ref TokPriv1Luid state, int len, IntPtr prev, IntPtr prevLen);
    [StructLayout(LayoutKind.Sequential, Pack=1)]
    public struct TokPriv1Luid { public int Count; public long Luid; public int Attr; }
}
'@
Add-Type -TypeDefinition $sig
$token = [IntPtr]::Zero
if (-not [FwLog]::OpenProcessToken([FwLog]::GetCurrentProcess(), 0x28, [ref]$token)) { throw "OpenProcessToken failed $([Runtime.InteropServices.Marshal]::GetLastWin32Error())" }
$luid = 0L
if (-not [FwLog]::LookupPrivilegeValueW($null, 'SeSystemEnvironmentPrivilege', [ref]$luid)) { throw "LookupPrivilegeValue failed $([Runtime.InteropServices.Marshal]::GetLastWin32Error())" }
$tp = New-Object FwLog+TokPriv1Luid
$tp.Count = 1; $tp.Luid = $luid; $tp.Attr = 2
if (-not [FwLog]::AdjustTokenPrivileges($token, $false, [ref]$tp, 0, [IntPtr]::Zero, [IntPtr]::Zero)) { throw "AdjustTokenPrivileges failed $([Runtime.InteropServices.Marshal]::GetLastWin32Error())" }
$guid = '{4d304f53-0001-4d30-9a4b-4d304c4f4731}'
$size = 65536
$buf = New-Object byte[] $size
$ok = [FwLog]::GetFirmwareEnvironmentVariableW('MiniOSLog', $guid, $buf, $size)
if (-not $ok) {
    $err = [Runtime.InteropServices.Marshal]::GetLastWin32Error()
    throw "GetFirmwareEnvironmentVariableW failed $err"
}
$len = [BitConverter]::ToInt32($buf, 0)
if ($len -le 0 -or $len -gt $size) { $len = $size }
[IO.File]::WriteAllBytes('C:\Users\hemin\Desktop\MiniOSLog-current.bin', $buf[0..($len-1)])
Write-Output "len=$len"
