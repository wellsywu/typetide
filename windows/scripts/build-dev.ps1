# Windows 构建：windows/build（Release 配置）增量构建 + --selftest。
# 用法：windows\scripts\build-dev.ps1 [-Clean] [-SkipTests] [-BuildDir <dir>]
# build-release.ps1 也通过它构建 exe。
#
# 为什么需要它：中文版 MSVC 的 /showIncludes 前缀（"注意: 包含文件:"）按控制台
# 代码页输出，CMake 首次配置时把当时的字节原样写进 rules.ninja，Ninja 按字节匹配。
# 之后换了代码页构建（或重新配置），前缀对不上，Ninja 记录不到头文件依赖，改头文件
# 只重编部分 .obj，exe 混用新旧类布局而闪退。
# 做法：构建期间固定 UTF-8（65001）；构建前用 cl 实测前缀并与 rules.ninja 比对，
# 不一致就清掉 CMake 缓存重新配置（全量重建）；已有 .obj 没有头文件依赖记录
# （在脚本外构建过）也全量重建。
param(
    [switch]$Clean,      # 全量重建（--clean-first）
    [switch]$SkipTests,  # 跳过 --selftest
    [string]$BuildDir    # 默认 windows/build
)
$ErrorActionPreference = "Stop"

$win = Split-Path -Parent (Split-Path -Parent $MyInvocation.MyCommand.Path)
$build = if ($BuildDir) { $BuildDir } else { Join-Path $win "build" }

$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vs) { throw "Visual Studio with C++ workload not found" }
$devcmd = Join-Path $vs "Common7\Tools\VsDevCmd.bat"

# 在 UTF-8 代码页 + VS 开发环境里执行一串 cmd 命令
function Invoke-DevCmd([string]$commands) {
    cmd /c "chcp 65001 >nul & `"$devcmd`" -arch=amd64 -no_logo >nul 2>&1 && $commands" 2>&1 | ForEach-Object { Write-Host "$_" }
    return $LASTEXITCODE
}

# cl 在 UTF-8 下实际输出的 /showIncludes 前缀
function Get-ClIncludePrefix {
    $probe = Join-Path $env:TEMP "typetide-showincludes"
    New-Item -ItemType Directory -Force $probe | Out-Null
    Set-Content -Path (Join-Path $probe "probe.h") -Value "int typetide_probe;" -Encoding ascii
    Set-Content -Path (Join-Path $probe "probe.cpp") -Value '#include "probe.h"' -Encoding ascii
    $out = Join-Path $probe "out.txt"
    Invoke-DevCmd "cd /d `"$probe`" && cl /nologo /c /showIncludes probe.cpp > `"$out`" 2>&1" | Out-Null
    $line = [IO.File]::ReadAllLines($out, [Text.Encoding]::UTF8) | Where-Object { $_ -match 'probe\.h' } | Select-Object -First 1
    if (-not $line) { return $null }
    return $line.Substring(0, $line.IndexOf((Join-Path $probe "probe.h"), [StringComparison]::OrdinalIgnoreCase)).TrimEnd()
}

$codePage = ""
try { $codePage = ((chcp) -replace '[^\d]', '') } catch { }
$outputEncoding = [Console]::OutputEncoding
$eap = $ErrorActionPreference
# VsDevCmd 会往 stderr 吐无害噪音；临时放宽，靠退出码判断成败
$ErrorActionPreference = "Continue"
try {
    [Console]::OutputEncoding = [Text.Encoding]::UTF8

    $rules = Join-Path $build "CMakeFiles\rules.ninja"
    if (Test-Path $rules) {
        $expected = Get-ClIncludePrefix
        $stored = [IO.File]::ReadAllLines($rules, [Text.Encoding]::UTF8) |
                  Where-Object { $_ -like "msvc_deps_prefix = *" } | Select-Object -First 1
        $stored = if ($stored) { $stored.Substring("msvc_deps_prefix = ".Length).TrimEnd() } else { "" }
        if ($expected -and $stored -ne $expected) {
            Write-Warning "windows\build was configured under another code page (header dependencies would be lost); reconfiguring from scratch."
            Remove-Item -Recurse -Force (Join-Path $build "CMakeFiles")
            Remove-Item -Force (Join-Path $build "CMakeCache.txt")
        }
    }

    # 前缀一致也可能早已丢了依赖：在脚本外（其他代码页的终端、IDE）构建出的 .obj 没有头文件记录，
    # 之后改头文件不会重编它们。抽查 App.cpp.obj，没有依赖记录就全量重建。
    $probeObj = "CMakeFiles/TypeTide.dir/src/App.cpp.obj"
    if (-not $Clean -and (Test-Path (Join-Path $build $probeObj))) {
        $ninja = "ninja"
        $cache = Join-Path $build "CMakeCache.txt"
        if (Test-Path $cache) {
            $entry = Get-Content $cache | Where-Object { $_ -like "CMAKE_MAKE_PROGRAM:*=*" } | Select-Object -First 1
            if ($entry) { $ninja = $entry.Substring($entry.IndexOf("=") + 1) }
        }
        $depsOut = Join-Path $env:TEMP "typetide-ninja-deps.txt"
        Invoke-DevCmd "cd /d `"$build`" && `"$ninja`" -t deps $probeObj > `"$depsOut`" 2>&1" | Out-Null
        $deps = if (Test-Path $depsOut) { Get-Content $depsOut -Raw } else { "" }
        if ($deps -notmatch '#deps [1-9]') {
            Write-Warning "Objects in $build have no header dependencies (built outside build-dev.ps1?); doing a full rebuild. Always build through this script."
            $Clean = $true
        }
    }

    $cleanFlag = if ($Clean) { "--clean-first" } else { "" }
    $buildExit = Invoke-DevCmd "cmake -S `"$win`" -B `"$build`" -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build `"$build`" $cleanFlag"
} finally {
    $ErrorActionPreference = $eap
    [Console]::OutputEncoding = $outputEncoding
    if ($codePage) { chcp $codePage > $null }
}
if ($buildExit -ne 0) { throw "cmake build failed" }

if (-not $SkipTests) {
    $exe = Join-Path $build "TypeTide.exe"
    $env:TYPETIDE_DATA_DIR = Join-Path $env:TEMP "typetide-dev-selftest"
    try {
        $st = Start-Process -FilePath $exe -ArgumentList "--selftest" -NoNewWindow -Wait -PassThru
    } finally {
        Remove-Item Env:\TYPETIDE_DATA_DIR
    }
    if ($st.ExitCode -ne 0) { throw "self-test failed (exit $($st.ExitCode))" }
}
Write-Output "built $build\TypeTide.exe"
