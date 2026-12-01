# Windows 发布构建：Release exe + Inno Setup 安装包 + 便携 zip。
# 版本号读根目录 VERSION 文件（用 scripts/bump-version.sh 递增）。
# 产物：
#   windows/build/TypeTide.exe
#   windows/build/TypeTide-Setup-{v}.exe     （安装包）
#   windows/build/TypeTide-Windows-{v}.zip   （便携版）
$ErrorActionPreference = "Stop"

$root = Split-Path -Parent (Split-Path -Parent (Split-Path -Parent $MyInvocation.MyCommand.Path))
$win = Join-Path $root "windows"
$version = (Get-Content (Join-Path $root "VERSION") -Raw).Trim()
Write-Output "building TypeTide for Windows v$version"

# --- 定位工具链（Visual Studio 由 build-dev.ps1 定位）---
$innoRegistryKeys = @(
    "HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\Inno Setup 6_is1",
    "HKLM:\SOFTWARE\WOW6432Node\Microsoft\Windows\CurrentVersion\Uninstall\Inno Setup 6_is1",
    "HKCU:\SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\Inno Setup 6_is1"
)
$registeredIscc = $innoRegistryKeys | ForEach-Object {
    if (Test-Path $_) {
        $installLocation = (Get-ItemProperty $_ -Name InstallLocation -ErrorAction SilentlyContinue).InstallLocation
        if ($installLocation) { Join-Path $installLocation "ISCC.exe" }
    }
}
$iscc = @("${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe",
          "$env:ProgramFiles\Inno Setup 6\ISCC.exe",
          "$env:LOCALAPPDATA\Programs\Inno Setup 6\ISCC.exe") + $registeredIscc |
        Where-Object { Test-Path $_ } | Select-Object -First 1
if (-not $iscc) { throw "Inno Setup 6 not found (winget install JRSoftware.InnoSetup)" }

# --- 构建 exe（版本号已由 bump-version.sh 写进 CMakeLists/rc/manifest）---
# 经 build-dev.ps1 构建：固定 UTF-8 代码页并校验 Ninja 头文件依赖前缀，
# 避免增量构建产出新旧类布局混用的 exe。自检在下面单独跑。
& (Join-Path $win "scripts\build-dev.ps1") -SkipTests
$exe = Join-Path $win "build\TypeTide.exe"
if (-not (Test-Path $exe)) { throw "TypeTide.exe not produced" }

# 构建后快速自检（Start-Process：exe 起不来（如 SxS 配置损坏）也会抛错，
# 直接用 & 调用时 $LASTEXITCODE 不会更新，坏包会溜进安装器）
$env:TYPETIDE_DATA_DIR = Join-Path $env:TEMP "typetide-release-selftest"
$st = Start-Process -FilePath $exe -ArgumentList "--selftest" -NoNewWindow -Wait -PassThru
if ($st.ExitCode -ne 0) { throw "self-test failed (exit $($st.ExitCode))" }
Remove-Item Env:\TYPETIDE_DATA_DIR

# The built-in offline backend ships its CPU inference runtime with the app.
& (Join-Path $win "scripts\prepare-llama-runtime.ps1")

# --- 安装包 ---
& $iscc "/DAppVersion=$version" (Join-Path $win "installer\TypeTide.iss") | Select-Object -Last 3
if ($LASTEXITCODE -ne 0) { throw "ISCC failed" }
$setup = Join-Path $win "build\TypeTide-Setup-$version.exe"

# --- 便携 zip ---
$zip = Join-Path $win "build\TypeTide-Windows-$version.zip"
if (Test-Path $zip) { Remove-Item $zip }
# CMUdict（离线音标）BSD 许可声明随包附带
$cmudictLicense = Join-Path $win "..\data\phonetics\CMUDICT-LICENSE"
Compress-Archive -Path $exe, (Join-Path $win "build\llama"), $cmudictLicense -DestinationPath $zip

Write-Output ""
Write-Output "artifacts:"
Get-Item $setup, $zip | ForEach-Object { "  $($_.FullName)  ($([math]::Round($_.Length/1MB,2)) MB)" }
