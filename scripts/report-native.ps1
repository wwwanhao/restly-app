#requires -Version 7.3
# 只读复算。不会启动小憩或修改样本，遇到提前结束的运行时拒绝输出成绩。
[CmdletBinding()]
param(
    [string]$Directory=(Join-Path $PSScriptRoot '../work/native/bench'),
    [switch]$AsJson
)
$ErrorActionPreference='Stop'
Set-StrictMode -Version Latest

function Read-RestlyLog {
    param([string]$Name, [int]$Count)
    $file=Join-Path $Directory ($Name+'.csv')
    $rows=@(Import-Csv -LiteralPath $file)
    if ($rows.Count -ne $Count) {
        throw "$Name 需要 $Count 条完整记录，当前只有 $($rows.Count) 条。"
    }
    if ($Name -eq 'startup') { return $rows }
    $prior=-1.0
    $cpu=-1.0
    foreach ($row in $rows) {
        if ([double]$row.elapsed_ms -le $prior -or [double]$row.cpu_ms -lt $cpu -or
            [int]$row.logical_cpu_count -le 0 -or
            [int]$row.logical_cpu_count -ne [int]$rows[0].logical_cpu_count -or
            [double]$row.private_working_set_MiB -le 0 -or
            [double]$row.working_set_MiB -le 0 -or [double]$row.private_bytes_MiB -le 0) {
            throw "$Name 的时钟、CPU 时间、处理器数或内存数据异常。"
        }
        $prior=[double]$row.elapsed_ms
        $cpu=[double]$row.cpu_ms
    }
    return $rows
}

function Get-RestlyPhase {
    param([object[]]$Rows,[string]$Phase,[int]$First,[int]$Count)
    $part=@($Rows | Where-Object phase -eq $Phase)
    if ($part.Count -ne $Count) { throw "阶段 $Phase 记录数不符。" }
    for ($i=0; $i -lt $Count; $i++) {
        if ([int]$part[$i].index -ne ($First+$i)) { throw "阶段 $Phase 缺少有效采样或顺序异常。" }
    }
    return $part
}

function Measure-RestlyInterval {
    param([string]$Name, $Start, $End)
    $ms=[double]$End.elapsed_ms-[double]$Start.elapsed_ms
    $cpu=[double]$End.cpu_ms-[double]$Start.cpu_ms
    $cores=[int]$Start.logical_cpu_count
    if ($ms -le 0 -or $cores -le 0) { throw "$Name 计时或逻辑处理器数无效。" }
    [pscustomobject]@{
        Phase=$Name
        Seconds=[math]::Round($ms/1000,3)
        CpuMs=[math]::Round($cpu,4)
        CpuPercent=[math]::Round(100*$cpu/$ms/$cores,6)
        EndPrivateMiB=[double]$End.private_working_set_MiB
        EndWorkingMiB=[double]$End.working_set_MiB
        EndCommitMiB=[double]$End.private_bytes_MiB
    }
}

function Get-RestlyStatistics {
    param([object[]]$Rows,[string]$Field)
    $n=@($Rows | ForEach-Object { [double]$_.$Field } | Sort-Object)
    $size=$n.Count
    $left=[math]::Floor(($size-1)/2)
    $right=[math]::Floor($size/2)
    [pscustomobject]@{
        Metric=$Field
        Min=$n[0]
        Mean=[math]::Round(($n|Measure-Object -Average).Average,5)
        Median=[math]::Round(($n[$left]+$n[$right])/2,5)
        P95=$n[[math]::Ceiling($size*0.95)-1]
        Max=$n[-1]
    }
}

function Get-RestlyLargestGap {
    param([object[]]$Rows, [int]$First)
    $gap=0.0
    for ($i=0; $i -lt $Rows.Count; $i++) {
        if ([int]$Rows[$i].index -ne $i) { throw "第 $i 秒样本缺失或次序异常。" }
        if ($i) { $gap=[math]::Max($gap,[double]$Rows[$i].elapsed_ms-[double]$Rows[$i-1].elapsed_ms) }
    }
    if ([math]::Abs([double]$Rows[$First].elapsed_ms-$First*1000) -gt 2000 -or
        [math]::Abs([double]$Rows[-1].elapsed_ms-[double]$Rows[$First].elapsed_ms-600000) -gt 2000 -or
        $gap -gt 2000) { throw '采样存在长空档或未覆盖完整的预热和观察期，请检查原始时间戳。' }
    [math]::Round($gap,3)
}

$tray=@(Read-RestlyLog idle 721)
$null=Get-RestlyPhase $tray warm 0 120
$idle=@(Get-RestlyPhase $tray idle 120 601)
$maxGap=Get-RestlyLargestGap $tray 120

$launch=@(Read-RestlyLog startup 21)
for ($i=0; $i -lt $launch.Count; $i++) {
    if ([int]$launch[$i].trial -ne $i -or [double]$launch[$i].milliseconds -le 0 -or
        $launch[$i].icon_rectangle -notin '0','1') { throw '启动记录无效。' }
}
$window=@(Read-RestlyLog windows 106)
$null=Get-RestlyPhase $window reopen 1 50
$closed=@(Get-RestlyPhase $window reclose 1 50)
$card=@(Read-RestlyLog notification 17)
$frames=@(Get-RestlyPhase $card card 1 13)
$pause=@(Read-RestlyLog pause 89)
$active=@(Get-RestlyPhase $pause active 0 16)
$paused=@(Get-RestlyPhase $pause paused 0 31)
$resumed=@(Get-RestlyPhase $pause resumed 0 41)
$arrival=Get-RestlyPhase $pause arrived 0 1
$routine=@(Read-RestlyLog routine 656)
$routineGap=Get-RestlyLargestGap $routine 55
$null=Get-RestlyPhase $routine settings 0 5
$null=Get-RestlyPhase $routine settling 5 50
$samples=$routine[55..655]
$recovered=@(for ($i=1; $i -le 10; $i++) {
    # 每段从预计到期前 5 秒开始，下一分钟的相同时刻复查资源。
    $begin=$i*60-5
    $batch=$routine[$begin..($begin+60)]
    $phases=($batch.phase -join ' ')
    if ($phases -notmatch '^(tray ){3,8}(alert ){10,15}(tray )+tray$') {
        throw "第 $i 轮没有记录到一次完整的弹出和自动收起。"
    }
    $batch[-1]
})
foreach ($set in $window,$card,$pause,$routine) {
    if ([int]$set[0].logical_cpu_count -ne [int]$idle[0].logical_cpu_count) { throw '不同场景的处理器数不一致。' }
}
$intervals=@(
    Measure-RestlyInterval '托盘静置' $idle[0] $idle[-1]
    Measure-RestlyInterval '设置页待机动画' ($window|Where-Object phase -eq window) ($window|Where-Object phase -eq animated)
    Measure-RestlyInterval '首次关窗后' ($window|Where-Object phase -eq closed) ($window|Where-Object phase -eq after)
    Measure-RestlyInterval '第 50 次关窗后' $closed[-1] ($window|Where-Object phase -eq settled)
    Measure-RestlyInterval '提醒卡前 6 秒' ($card|Where-Object phase -eq open) $frames[5]
    Measure-RestlyInterval '整轮提醒' $card[0] ($card|Where-Object phase -eq dismissed)
    Measure-RestlyInterval '手动暂停前' $active[0] $active[-1]
    Measure-RestlyInterval '手动暂停期间' $paused[0] $paused[-1]
    Measure-RestlyInterval '手动恢复后' $resumed[0] $resumed[-1]
    Measure-RestlyInterval '连续 10 轮提醒' $samples[0] $samples[-1]
)
$result=[pscustomobject]@{
    LogicalCPUs=[int]$idle[0].logical_cpu_count
    IdleIntervals=$idle.Count-1
    MaxGapMs=$maxGap
    RoutineMaxGapMs=$routineGap
    FirstTrialMs=[double]$launch[0].milliseconds
    ConfirmedTrayIcons=@($launch | Where-Object icon_rectangle -eq '1').Count
    WarmStarts=Get-RestlyStatistics $launch[1..20] milliseconds
    Intervals=$intervals
    IdleMemory=@(foreach ($field in 'private_working_set_MiB','working_set_MiB','private_bytes_MiB') {
        Get-RestlyStatistics $idle $field
    })
    AfterFiftyCloses=@(foreach ($field in 'private_working_set_MiB','handles','gdi','user') {
        Get-RestlyStatistics $closed $field
    })
    RoutineMemory=Get-RestlyStatistics $samples private_working_set_MiB
    AfterEachRound=@(foreach ($field in 'private_working_set_MiB','handles','gdi','user') {
        Get-RestlyStatistics $recovered $field
    })
    ArrivalMs=[double]$arrival.elapsed_ms
    ApproxActiveMs=[math]::Round([double]$arrival.elapsed_ms-[double]$resumed[0].elapsed_ms+[double]$paused[0].elapsed_ms,2)
}
if ($AsJson) {
    $result | ConvertTo-Json -Depth 4
} else {
    "托盘采样 $($result.IdleIntervals) 个区间，最长间隔 $($result.MaxGapMs) ms，$($result.LogicalCPUs) 个逻辑处理器。"
    "本轮首次托盘启动 $($result.FirstTrialMs) ms，20 次暖启动中位数 $($result.WarmStarts.Median) ms，P95 为 $($result.WarmStarts.P95) ms。"
    "暂停测试约 $($result.ApproxActiveMs) ms 有效计时后出现提醒。"
    '内存为区间终点读数，单位 MiB。未检出增量表示系统 CPU 时间计数没有变化。'
    $intervals | Format-Table -AutoSize -Property @(
        @{Label='场景';Expression={$_.Phase}},
        @{Label='秒';Expression={$_.Seconds};FormatString='F3'},
        @{Label='CPU 毫秒';Expression={$_.CpuMs};FormatString='F3'},
        @{Label='整机 CPU';Expression={
            if ($_.CpuMs -eq 0) { '未检出增量' } else { '{0:0.00000}%' -f $_.CpuPercent }
        };Alignment='Right'},
        @{Label='私有工作集';Expression={$_.EndPrivateMiB};FormatString='F2'},
        @{Label='总工作集';Expression={$_.EndWorkingMiB};FormatString='F2'},
        @{Label='私有字节';Expression={$_.EndCommitMiB};FormatString='F2'}
    )
    '托盘静置期间的内存，单位 MiB'
    $result.IdleMemory | Format-Table -AutoSize
    '连续 50 次关窗后的资源'
    $result.AfterFiftyCloses | Format-Table -AutoSize
    '连续 10 轮提醒，每次计划到期后第 55 秒的资源'
    $result.AfterEachRound | Format-Table -AutoSize
}
