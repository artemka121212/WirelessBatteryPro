<#
.SYNOPSIS
    Install, configure autostart, and launch Wireless Battery Pro (user-scope, no Admin required).
#>
[CmdletBinding()]
param(
    [switch]$NoAutostart,
    [switch]$WaitForExit
)

$ErrorActionPreference = 'Stop'
$exePath = Join-Path $PSScriptRoot "WirelessBattery.exe"
$backupDir = Join-Path $env:LOCALAPPDATA "WirelessBatteryPro\backups"

if (-not (Test-Path $exePath)) {
    throw "WirelessBattery.exe not found at $exePath. Build it first via build-msvc.bat, build.bat, or make."
}

# 1. Gracefully stop any running instance before modifying settings or relaunching
Write-Host "[-] Stopping any running WirelessBattery instance..." -ForegroundColor Cyan
& $exePath --quit
Start-Sleep -Milliseconds 400
Get-Process -Name "WirelessBattery" -ErrorAction SilentlyContinue | Stop-Process -Force -ErrorAction SilentlyContinue
Start-Sleep -Milliseconds 200

# 2. Save a local registry backup before applying settings
if (-not (Test-Path $backupDir)) { New-Item -ItemType Directory -Path $backupDir -Force | Out-Null }
$ts = Get-Date -Format "yyyyMMdd_HHmmss"
$runBackup = Join-Path $backupDir "WirelessBattery_HKCU_Run_$ts.reg"
reg export "HKCU\Software\Microsoft\Windows\CurrentVersion\Run" $runBackup /y | Out-Null
if (Test-Path "HKCU:\Software\WirelessBattery") {
    $cfgBackup = Join-Path $backupDir "WirelessBattery_HKCU_Settings_$ts.reg"
    reg export "HKCU\Software\WirelessBattery" $cfgBackup /y | Out-Null
}
Write-Host "    Registry backup saved to: $backupDir" -ForegroundColor Green

# 3. Ensure default Wireless Battery Pro settings exist (preserving existing user choices)
$regPath = "HKCU:\Software\WirelessBattery"
if (-not (Test-Path $regPath)) { New-Item -Path $regPath -Force | Out-Null }
$defaults = [ordered]@{
    TaskbarWidget       = 1
    WidgetBars          = 1
    FullChargeNotify    = 1
    ShowUsbKeyboards    = 1
    LowBatteryThreshold = 20
    PollIntervalSec     = 60
}
foreach ($k in $defaults.Keys) {
    if ($null -eq (Get-ItemProperty -Path $regPath -Name $k -ErrorAction SilentlyContinue)) {
        New-ItemProperty -Path $regPath -Name $k -Value $defaults[$k] -PropertyType DWord -Force | Out-Null
    }
}

# 4. Register HKCU Run autostart unless -NoAutostart was requested
$runRegPath = "HKCU:\Software\Microsoft\Windows\CurrentVersion\Run"
if (-not $NoAutostart) {
    Set-ItemProperty -Path $runRegPath -Name "WirelessBattery" -Value "`"$exePath`"" -Type String
    Write-Host "    Autostart registered under HKCU Run\WirelessBattery" -ForegroundColor Green
}

# 5. Launch Wireless Battery Pro on interactive WinSta0\Default desktop
Add-Type -TypeDefinition @"
using System;
using System.Runtime.InteropServices;
using System.Text;

public class WbDesktopLauncher {
    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
    public struct STARTUPINFOW {
        public int cb;
        public string lpReserved, lpDesktop, lpTitle;
        public int dwX, dwY, dwXSize, dwYSize, dwXCountChars, dwYCountChars, dwFillAttribute, dwFlags;
        public short wShowWindow, cbReserved2;
        public IntPtr lpReserved2, hStdInput, hStdOutput, hStdError;
    }
    [StructLayout(LayoutKind.Sequential)]
    public struct PROCESS_INFORMATION {
        public IntPtr hProcess, hThread;
        public int dwProcessId, dwThreadId;
    }
    [DllImport("kernel32.dll")] public static extern uint GetCurrentThreadId();
    [DllImport("user32.dll")] public static extern IntPtr GetThreadDesktop(uint tid);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    public static extern bool GetUserObjectInformationW(IntPtr hObj, int idx, StringBuilder buf, int len, out int need);
    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    public static extern bool CreateProcessW(string app, string cmd, IntPtr pa, IntPtr ta, bool inherit, uint flags, IntPtr env, string cwd, ref STARTUPINFOW si, out PROCESS_INFORMATION pi);
    [DllImport("kernel32.dll")] public static extern bool CloseHandle(IntPtr h);

    public static int LaunchOnDefault(string exePath, string workDir) {
        var sb = new StringBuilder(128);
        int need = 0;
        GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()), 2, sb, 128, out need);
        if (string.Equals(sb.ToString(), "Default", StringComparison.OrdinalIgnoreCase)) {
            return 0;
        }
        var si = new STARTUPINFOW();
        si.cb = Marshal.SizeOf(si);
        si.lpDesktop = "WinSta0\\Default";
        PROCESS_INFORMATION pi;
        if (!CreateProcessW(exePath, "\"" + exePath + "\"", IntPtr.Zero, IntPtr.Zero, false, 0x10, IntPtr.Zero, workDir, ref si, out pi)) {
            throw new Exception("CreateProcessW failed: " + Marshal.GetLastWin32Error());
        }
        int pid = pi.dwProcessId;
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        return pid;
    }
}
"@

$launchedPid = [WbDesktopLauncher]::LaunchOnDefault($exePath, $PSScriptRoot)
if ($launchedPid -eq 0) {
    $sp = Start-Process -FilePath $exePath -WorkingDirectory $PSScriptRoot -PassThru
    $launchedPid = $sp.Id
}
Start-Sleep -Milliseconds 1500

$proc = Get-Process -Id $launchedPid -ErrorAction SilentlyContinue
if ($proc) {
    $memMB = [math]::Round($proc.WorkingSet64 / 1MB, 2)
    Write-Host "[+] Wireless Battery Pro is running (PID=$($proc.Id), RAM=${memMB} MB)." -ForegroundColor Green
    if ($WaitForExit) {
        $proc.WaitForExit()
    }
} else {
    Write-Warning "Process did not stay active; verify manually."
}
