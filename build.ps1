#requires -Version 5.1
[CmdletBinding()]
param(
    [switch]$Test, [switch]$DevBuild,
    [switch]$DesktopTest, [switch]$ClockTest, [switch]$ReliabilityTest, [switch]$Preview,
    [ValidateSet('quick','windows','startup','idle','notification','pause','routine')][string]$Measure
)
if ($DevBuild -and ($DesktopTest -or $ClockTest -or $ReliabilityTest -or $Measure -or $Preview)) { throw '桌面测试和体验版需要优化构建' }
$ErrorActionPreference='Stop'
# PowerShell 5.1 不会把原生程序退出码自动转换成异常。
function Invoke-RestlyStep {
    param([string]$Program, [string[]]$Arguments)
    & $Program @Arguments
    if ($LASTEXITCODE -ne 0) { throw "$Program 失败，退出码 $LASTEXITCODE" }
}
Push-Location $PSScriptRoot
$oldTemp=$env:TEMP
$oldTmp=$env:TMP
$oldTmpDir=$env:TMPDIR
$oldPath=$env:Path
try {
    $null=New-Item -ItemType Directory -Force -Path work/native,release
    $env:TEMP=(Resolve-Path -LiteralPath work/native).Path
    $env:TMP=$env:TEMP
    $env:TMPDIR=$env:TEMP
    # cc1plus 在子目录中启动，先让它找到与所选 g++ 配套的动态库。
    $compilerDirectory=Split-Path -Parent (Get-Command g++.exe -CommandType Application -ErrorAction Stop).Source
    $env:Path=$compilerDirectory+[System.IO.Path]::PathSeparator+$oldPath
    $flags='-std=c++17','-O2','-DNOMINMAX','-DUNICODE','-D_UNICODE','-D_WIN32_WINNT=0x0A00','-DWINVER=0x0A00','-Wall','-Wextra','-Wno-unknown-pragmas','-Isrc','-static','-finput-charset=UTF-8','-ffunction-sections','-fdata-sections','-Wl,--gc-sections,--no-insert-timestamp'
    $media='-lmfuuid','-lstrmiids','-luuid','-lole32','-lruntimeobject'
    $desktop='-lversion','-lgdiplus','-lshlwapi','-lcomctl32','-ldwmapi','-lwtsapi32','-lwinmm','-lmsimg32','-lshell32','-luser32','-lgdi32','-ladvapi32'
    # 显式使用相对路径的中间文件，避免部分 MinGW 汇编器误读中文临时目录。
    function New-RestlyExecutable {
        param([string]$Source, [string]$Output, [string[]]$Libraries=@())
        $object=[System.IO.Path]::ChangeExtension($Output,'.o')
        Invoke-RestlyStep 'g++.exe' ($flags+@('-pipe','-c',$Source,'-o',$object))
        Invoke-RestlyStep 'g++.exe' ($flags+@($object,'-o',$Output)+$Libraries)
    }
    Invoke-RestlyStep 'windres.exe' @('-I','src','-c','65001','--input','src/app.rc','--output','work/native/app.o','-O','coff')
    if ($Test) {
        New-RestlyExecutable tests/native/quotes.cpp work/native/quotes.exe
        Invoke-RestlyStep './work/native/quotes.exe'
        New-RestlyExecutable tests/native/core.cpp work/native/core.exe
        Invoke-RestlyStep './work/native/core.exe'
        New-RestlyExecutable tests/native/platform.cpp work/native/platform.exe @('work/native/app.o','-municode','-lversion','-lshell32','-luuid','-lole32')
        Invoke-RestlyStep './work/native/platform.exe'
        New-RestlyExecutable tests/native/pixels.cpp work/native/pixels.exe
        Invoke-RestlyStep './work/native/pixels.exe'
        New-RestlyExecutable tests/native/media.cpp work/native/media.exe $media
        Invoke-RestlyStep './work/native/media.exe'
    }
    if ($Test) {
        New-RestlyExecutable tests/native/appearance.cpp work/native/appearance.exe (@('work/native/app.o')+$desktop+$media)
        Invoke-RestlyStep './work/native/appearance.exe'
    }
    $target='work/native/Restly.exe'
    if($DevBuild){ $flags+='-g' }else{ $flags+='-s' }
    if($Preview){ $flags+='-DRESTLY_TRIAL' }
    New-RestlyExecutable src/main.cpp $target (@('-municode','-mwindows','work/native/app.o')+$desktop+$media)
    $testArgs=@()
    if(-not $DevBuild) {
        $dest='release/Restly.exe'
        if($Preview){
            $null=New-Item -ItemType Directory -Force -Path work/native/preview
            $dest='work/native/preview/Restly.exe'
            $testArgs=@('--preview')
        }
        Copy-Item -LiteralPath $target -Destination $dest -Force
        Write-Output ("$dest   {0:N2} MiB" -f ((Get-Item -LiteralPath $dest).Length / 1MB))
    }
    if ($DesktopTest -or $ClockTest -or $ReliabilityTest) {
        New-RestlyExecutable tests/native/desktop.cpp work/native/check-ui.exe (@('-municode','-lole32')+$desktop)
        if ($ReliabilityTest) { Invoke-RestlyStep './work/native/check-ui.exe' (@('--reliability')+$testArgs) }
        if ($DesktopTest) {
            Invoke-RestlyStep './work/native/check-ui.exe' ($testArgs)
            Invoke-RestlyStep './work/native/check-ui.exe' (@('--r5')+$testArgs)
            Invoke-RestlyStep './work/native/check-ui.exe' (@('--navigation')+$testArgs)
            Invoke-RestlyStep './work/native/check-ui.exe' (@('--card-timing')+$testArgs)
            Invoke-RestlyStep './work/native/check-ui.exe' (@('--reading')+$testArgs)
        }
        if ($ClockTest) {
            Invoke-RestlyStep './work/native/check-ui.exe' (@('--clock')+$testArgs)
            Invoke-RestlyStep './work/native/check-ui.exe' (@('--early-clock')+$testArgs)
            Invoke-RestlyStep './work/native/check-ui.exe' (@('--quiet-clock')+$testArgs)
            Invoke-RestlyStep './work/native/check-ui.exe' (@('--daily-clock')+$testArgs)
            Invoke-RestlyStep './work/native/check-ui.exe' (@('--reading-clock')+$testArgs)
        }
    }
    if ($Measure) {
        New-RestlyExecutable tests/native/measure.cpp work/native/measure.exe @('-municode','-lpsapi','-lshell32','-luser32')
        Invoke-RestlyStep './work/native/measure.exe' (@($Measure)+$testArgs)
    }
} finally {
    $env:TEMP=$oldTemp
    $env:TMP=$oldTmp
    $env:TMPDIR=$oldTmpDir
    $env:Path=$oldPath
    Pop-Location
}
