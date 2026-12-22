[CmdletBinding()]
param(
    [ValidateRange(1, 31)] [int] $Runs = 5,
    [ValidateRange(1, 2000)] [int] $Steps = 120,
    [int[]] $Sizes = @(128,512,1024,2048,4096),
    [string] $OutputPath
)
$ErrorActionPreference = 'Stop'
$project = Split-Path -Parent $PSScriptRoot
$binary = Join-Path $project 'bin\SentinelAI.exe'
if (!(Test-Path -LiteralPath $binary)) { throw 'Build Release before running this benchmark.' }
if (!$OutputPath) { $OutputPath = Join-Path $project 'build\crowd.csv' }
$file = [IO.Path]::GetFullPath($OutputPath)
if ([IO.Path]::GetExtension($file) -ne '.csv') { throw 'Choose a CSV output file.' }
[IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($file)) | Out-Null
$items = foreach ($n in $Sizes) {
    if ($n -lt 1 -or $n -gt 4096) { throw "Invalid population $n" }
    $checksum = $null
    for ($k=1; $k -le $Runs; ++$k) {
        $native = & $binary --crowd-bench $n $Steps
        if ($LASTEXITCODE) { throw "Simulation mismatch or invalid input for $n movers" }
        $rows = @($native | ConvertFrom-Csv)
        if ($rows.Count -ne 3) { throw 'Expected three solvers.' }
        foreach ($row in $rows) {
            if ($null -eq $checksum) { $checksum = $row.checksum }
            if ($row.match -ne 'yes' -or $row.checksum -ne $checksum) {
                throw "Non-deterministic output at population $n"
            }
            $row | Select-Object @{Name='run';Expression={$k}},*
        }
    }
}
$options = @{ LiteralPath=$file; Encoding='ASCII' }
if ($PSVersionTable.PSVersion.Major -lt 6) { $options.NoTypeInformation=$true }
$items | Export-Csv @options
function Get-SentinelMedian([double[]]$Values) {
    $sorted = @($Values | Sort-Object)
    $center = [int][Math]::Floor($sorted.Count / 2)
    if ($sorted.Count % 2) {return $sorted[$center]}
    return 0.5 * ($sorted[$center] + $sorted[$center - 1])
}
foreach ($n in $Sizes) {
    $subset = @($items | Where-Object { [int]$_.agents -eq $n })
    $direct = @($subset | Where-Object { $_.solver -eq 'all-pairs' })
    $indexed = @($subset | Where-Object { $_.solver -eq 'grid' })
    $multi = @($subset | Where-Object { $_.solver -eq 'grid-parallel' })
    $a = Get-SentinelMedian $direct.median_ms
    $b = Get-SentinelMedian $indexed.median_ms
    $c = Get-SentinelMedian $multi.median_ms
    $p95 = Get-SentinelMedian $multi.p95_ms
    $checks = [double]$multi[0].mean_candidates
    [PSCustomObject]@{
        agents=$n; brute_ms=$a; grid_ms=$b; parallel_ms=$c; parallel_p95_ms=$p95
        speedup=[Math]::Round($a/[Math]::Max(0.000001,$c),2)
        reduction_pct=if ($n -gt 1) { [Math]::Round(100*(1-$checks/($n*($n-1))),2) } else { 0 }
        candidates=$checks; checksum=$multi[0].checksum
    }
}
