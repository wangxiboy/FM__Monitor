# =============================================================================
#  build.ps1 —— 一键编译脚本（Windows / PowerShell）
#
#  用法：
#     .\build.ps1                 编译
#     .\build.ps1 -Clean          先清理再编译
#     .\build.ps1 -GccPath "C:\xxx\bin"   指定工具链目录
#
#  做的事：
#     1. 找 arm-none-eabi-gcc（参数 > PATH > 常见安装位置）
#     2. 把工具链目录放到 PATH 前端
#     3. 调 make
# =============================================================================
param(
    [switch]$Clean,
    [string]$GccPath = ""
)

$ErrorActionPreference = "Stop"
Set-Location -Path $PSScriptRoot

function Find-Gcc {
    param([string]$hint)
    if ($hint -and (Test-Path (Join-Path $hint "arm-none-eabi-gcc.exe"))) {
        return $hint
    }
    $onPath = Get-Command arm-none-eabi-gcc -ErrorAction SilentlyContinue
    if ($onPath) {
        return (Split-Path $onPath.Source)
    }
    $cands = @(
        "C:\Program Files (x86)\GNU Arm Embedded Toolchain\bin",
        "C:\Program Files (x86)\Arm GNU Toolchain arm-none-eabi\bin",
        "C:\ProgramData\chocolatey\bin",
        "D:\Xilinx\SDK\2018.3\gnu\aarch32\nt\gcc-arm-none-eabi\bin",
        "C:\msys64\mingw64\bin"
    )
    foreach ($c in $cands) {
        if (Test-Path (Join-Path $c "arm-none-eabi-gcc.exe")) {
            return $c
        }
    }
    return ""
}

$gccDir = Find-Gcc -hint $GccPath
if (-not $gccDir) {
    Write-Host "找不到 arm-none-eabi-gcc。" -ForegroundColor Red
    Write-Host "请安装 'GNU Arm Embedded Toolchain'，或用 -GccPath 指定 bin 目录。"
    Write-Host "Keil 自带的 ARMCLANG 无法直接用（需要 license），建议装 GCC 版工具链。"
    exit 1
}
Write-Host "工具链: $gccDir" -ForegroundColor Cyan
$env:PATH = "$gccDir;" + $env:PATH

if (-not (Get-Command make -ErrorAction SilentlyContinue)) {
    Write-Host "找不到 make。Windows 上装 Git for Windows 后把 C:\Program Files\Git\usr\bin 加到 PATH，" -ForegroundColor Yellow
    Write-Host "或者直接用 Keil 打开 MDK-ARM\FM_Monitor.uvprojx 编译。" -ForegroundColor Yellow
    exit 1
}

if ($Clean) {
    make clean
}
make
if ($LASTEXITCODE -ne 0) {
    Write-Host "编译失败，见上面的错误信息。" -ForegroundColor Red
    exit $LASTEXITCODE
}

$hex = "Build\FM_Monitor.hex"
if (Test-Path $hex) {
    $size = (Get-Item $hex).Length
    Write-Host ""
    Write-Host "编译成功 -> $hex  ($([math]::Round($size/1024,1)) KB)" -ForegroundColor Green
    Write-Host "烧录：STM32CubeProgrammer / ST-Link Utility 选择这个 .hex，或 Build\FM_Monitor.bin"
}
