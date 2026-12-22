[CmdletBinding()]
param([Parameter(Mandatory)][string] $File)
$ErrorActionPreference = 'Stop'
$expected = '74a4da8c9fdbcd15bd1f6d01d621410d31c6fc00986f5eb687824e7b93d7a9db'
$source = (Get-Item -LiteralPath $File).FullName
$directory = Join-Path (Split-Path -Parent $PSScriptRoot) 'bin\model'
$target = Join-Path $directory 'qwen.gguf'
if ((Get-FileHash -LiteralPath $source -Algorithm SHA256).Hash -ne $expected) { throw 'Incorrect GGUF. Expected Qwen2.5-0.5B-Instruct Q4_K_M.' }
if (!(Test-Path -LiteralPath (Join-Path $directory 'SentinelModel.dll'))) { throw 'Build the module with build-model.cmd first.' }
if (Test-Path -LiteralPath $target) {
    if ((Get-FileHash -LiteralPath $target -Algorithm SHA256).Hash -ne $expected) { throw 'A different file exists at the destination. Back it up manually.' }
} else {
    [IO.File]::Copy($source,$target,$false)
}
Write-Output 'Qwen model verified. Run bin\SentinelAI.exe --local.'
