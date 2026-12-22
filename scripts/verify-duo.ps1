[CmdletBinding()]
param(
    [string]$Bin = (Join-Path $PSScriptRoot '..\bin'),
    [ValidateRange(0,2)][int]$Profile = 2,
    [switch]$Graphics,
    [string]$Output = (Join-Path $PWD ('duo-' + [guid]::NewGuid().ToString('N')))
)
$ErrorActionPreference = 'Stop'
$exe = (Resolve-Path -LiteralPath (Join-Path $Bin 'SentinelServer.exe')).Path
if (Test-Path -LiteralPath $Output) { throw 'Choose an unused output directory' }
$folder = (New-Item -ItemType Directory -Path $Output).FullName
$probe = [Net.Sockets.UdpClient]::new([Net.IPEndPoint]::new([Net.IPAddress]::Loopback,0))
try { $port = $probe.Client.LocalEndPoint.Port } finally { $probe.Dispose() }

function Start-DuoProcess([string]$Name, [string[]]$Options) {
    Start-Process -FilePath $exe -ArgumentList $Options -WindowStyle Hidden -PassThru -RedirectStandardOutput (Join-Path $folder "$Name.txt") -RedirectStandardError (Join-Path $folder "$Name.err")
}
$jobs = @()
try {
    $jobs += Start-DuoProcess 'host' @('--host','127.0.0.1',$port)
    for ($i=0;$i -lt 100;$i++) {
        if ($jobs[0].HasExited) { throw 'Server unavailable' }
        if (Select-String -LiteralPath (Join-Path $folder 'host.txt') -Pattern 'listening' -Quiet) {break}
        Start-Sleep -Milliseconds 50
    }
    foreach ($name in 'pilot1','pilot2') {
        if ($Graphics) {
            $app = (Resolve-Path -LiteralPath (Join-Path $Bin 'SentinelFront.exe')).Path
            $report = Join-Path $folder "$name.txt"
            $jobs += Start-Process -FilePath $app -WindowStyle Hidden -PassThru -ArgumentList @('--join-test','127.0.0.1',$port,$Profile,('"' + $report + '"'))
        } else {
            $jobs += Start-DuoProcess $name @('--bot','127.0.0.1',$port,$Profile)
        }
    }
    foreach ($job in $jobs[1,2,0]) {
        if (!$job.WaitForExit(110000) -or $job.ExitCode -ne 0) {throw "Process failed, check $folder"}
    }
    $states = foreach ($name in 'host','pilot1','pilot2') {
        $log = Get-Content -LiteralPath (Join-Path $folder "$name.txt")
        $log | ForEach-Object { Write-Host $name $_ }
        $log | Where-Object {$_ -match '^result=(won|lost) '}
    }
    if ($states.Count -ne 3 -or ($states | Sort-Object -Unique | Measure-Object).Count -ne 1) {throw 'Final results differ'}
    $players = Get-Content -LiteralPath (Join-Path $folder 'pilot1.txt'),(Join-Path $folder 'pilot2.txt')
    if (!($players -match '^slot=1 ') -or !($players -match '^slot=2 ')) {throw 'Incorrect slot assignment'}
    Write-Host "[PASS] UDP loopback, three processes, profile $Profile, matching results."
} finally {
    foreach ($job in $jobs) {
        if (!$job.HasExited) {$job.Kill()}
        $job.Dispose()
    }
}
