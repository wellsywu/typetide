<#
.SYNOPSIS
  Turn Windows Error Reporting full crash dumps on (or off) for TypeTide.exe.

.DESCRIPTION
  Heap corruption (0xc0000374) and other fail-fast crashes skip TypeTide's own
  unhandled-exception filter, so %APPDATA%\TypeTide\crashes stays empty. WER
  LocalDumps still catches them. This writes
  HKLM\SOFTWARE\Microsoft\Windows\Windows Error Reporting\LocalDumps\TypeTide.exe
  (needs an elevated PowerShell). Dumps land in %LOCALAPPDATA%\CrashDumps.

.EXAMPLE
  windows\scripts\enable-crash-dumps.ps1            # full dumps, keep 5
  windows\scripts\enable-crash-dumps.ps1 -Disable   # remove the setting
#>
param(
    [switch]$Disable,
    [int]$DumpCount = 5
)

$ErrorActionPreference = 'Stop'

$principal = New-Object Security.Principal.WindowsPrincipal([Security.Principal.WindowsIdentity]::GetCurrent())
if (-not $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
    throw 'Run this script from an elevated PowerShell (Run as administrator).'
}

$key = 'HKLM:\SOFTWARE\Microsoft\Windows\Windows Error Reporting\LocalDumps\TypeTide.exe'

if ($Disable) {
    if (Test-Path $key) { Remove-Item $key -Recurse -Force }
    Write-Host 'WER LocalDumps for TypeTide.exe removed.'
    return
}

New-Item -Path $key -Force | Out-Null
# REG_EXPAND_SZ: expanded in the crashing user's context
New-ItemProperty -Path $key -Name DumpFolder -PropertyType ExpandString -Value '%LOCALAPPDATA%\CrashDumps' -Force | Out-Null
New-ItemProperty -Path $key -Name DumpType -PropertyType DWord -Value 2 -Force | Out-Null   # 2 = full dump
New-ItemProperty -Path $key -Name DumpCount -PropertyType DWord -Value $DumpCount -Force | Out-Null

Write-Host "WER full dumps enabled for TypeTide.exe -> %LOCALAPPDATA%\CrashDumps (keep $DumpCount)."
Write-Host 'Open a dump with WinDbg: !analyze -v, then !heap -s / !heap -p -a <address> for heap corruption.'
