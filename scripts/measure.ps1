[CmdletBinding()]
param(
    [ValidateRange(1, 1000000)] [int] $Ticks = 600,
    [ValidateRange(1, 99)] [int] $Runs = 5,
    [int[]] $Bodies = @(1000, 5000, 100000),
    [string] $OutputPath
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$binary = Join-Path $root 'bin\SentinelCLI.exe'
if (-not (Test-Path -LiteralPath $binary)) { throw 'Run build.cmd Release first.' }
if (-not $OutputPath) { $OutputPath = Join-Path $root 'build\measurements.csv' }
$csv = [System.IO.Path]::GetFullPath($OutputPath)
[System.IO.Directory]::CreateDirectory([System.IO.Path]::GetDirectoryName($csv)) | Out-Null
$columns = 'serial_ms', 'parallel_ms', 'ecs_ms', 'staged_ms'
$rows = foreach ($n in $Bodies) {
    for ($i = 1; $i -le $Runs; $i++) {
        $line = & $binary --bench $n --ticks $Ticks
        if ($LASTEXITCODE -ne 0) { throw "Motion benchmark failed for $n bodies" }
        $values = [ordered]@{ run = $i }
        foreach ($pair in [regex]::Matches($line, '([a-z_]+)=([0-9a-z.]+)')) {
            $values[$pair.Groups[1].Value] = $pair.Groups[2].Value
        }
        if ($values['match'] -ne 'yes') { throw 'Final positions or velocities differ.' }
        [PSCustomObject]$values
    }
}
$csvOptions = @{ LiteralPath = $csv; Encoding = 'UTF8' }
if ($PSVersionTable.PSVersion.Major -lt 6) { $csvOptions.NoTypeInformation = $true }
$rows | Export-Csv @csvOptions
$summary = foreach ($group in ($rows | Group-Object -Property bodies)) {
    $entry = [ordered]@{ bodies = [int]$group.Name }
    foreach ($field in $columns) {
        $values = @($group.Group | ForEach-Object {
            [double]::Parse($_.$field, [Globalization.CultureInfo]::InvariantCulture)
        } | Sort-Object)
        $lower = [int][math]::Floor(($values.Count - 1) / 2)
        $upper = [int][math]::Floor($values.Count / 2)
        $median = ($values[$lower] + $values[$upper]) / 2
        $entry[$field] = $median.ToString('F3', [Globalization.CultureInfo]::InvariantCulture)
    }
    [PSCustomObject]$entry
}
$summary | Sort-Object -Property bodies | Format-Table -AutoSize
Write-Output "Median totals for $Ticks ticks. Raw CSV saved to $csv."
