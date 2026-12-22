[CmdletBinding()]
param(
    [string]$Python = 'python',
    [string]$Bin = (Join-Path $PSScriptRoot '..\bin'),
    [string]$Output = (Join-Path $PWD ('ppo-' + [guid]::NewGuid().ToString('N'))),
    [ValidateRange(2,5000)][int]$Updates = 180,
    [ValidateRange(0,2147483647)][int]$Seed = 20261222
)
$ErrorActionPreference='Stop'
$library=(Resolve-Path -LiteralPath (Join-Path $Bin 'sentinel_arena.dll')).Path
$runner=(Resolve-Path -LiteralPath (Join-Path $Bin 'SentinelArena.exe')).Path
if(Test-Path -LiteralPath $Output){throw 'Choose a new output directory'}
$train=Join-Path $PSScriptRoot 'train.py'
$verify=Join-Path $PSScriptRoot 'verify.py'
& $Python -B -c 'import numpy, torch, gymnasium'
if($LASTEXITCODE){throw 'Install training/requirements.txt in your Python environment first'}
& $Python -B -u $train --library $library --output $Output --updates $Updates --seed $Seed
if($LASTEXITCODE){throw 'Training failed'}
& $Python -B -u $verify --library $library --policies $Output | Tee-Object -FilePath (Join-Path $Output 'verification.txt')
if($LASTEXITCODE){throw 'Inference verification failed'}
$final=Join-Path $Output 'final.policy'
& $runner --league $Output | Set-Content -LiteralPath (Join-Path $Output 'league.csv') -Encoding ascii
if($LASTEXITCODE){throw 'Evaluation failed'}
& $runner --balance $final | Set-Content -LiteralPath (Join-Path $Output 'balance.csv') -Encoding ascii
if($LASTEXITCODE){throw 'Balance evaluation failed'}
$replay=Join-Path $Output 'example.duel'
& $runner --record $final 0 4000002 duelist | Set-Content -LiteralPath $replay -Encoding ascii
if($LASTEXITCODE){throw 'Recording failed'}
& $runner --replay $replay | Set-Content -LiteralPath (Join-Path $Output 'example.csv') -Encoding ascii
if($LASTEXITCODE){throw 'Replay validation failed'}
Write-Host "PASS. Training and evaluation artifacts in $Output"
