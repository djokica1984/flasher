[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)]
    [ValidatePattern('^COM[0-9]+$')]
    [string]$Port,

    [switch]$SkipFlash,

    [switch]$ConfirmSharedBus
)

$ErrorActionPreference = 'Stop'

$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$python = Join-Path $repoRoot '.venv\Scripts\python.exe'
$builder = Join-Path $PSScriptRoot 'build-attiny1614-addressed-optiboot.ps1'
$utility = Join-Path $PSScriptRoot 'attiny1614-addressed-optiboot.py'

foreach ($required in @($python, $builder, $utility)) {
    if (-not (Test-Path -LiteralPath $required -PathType Leaf)) {
        throw "Required addressable-test file was not found: $required"
    }
}

$buildRoot = Join-Path $env:TEMP ("attiny1614-addressable-node1-4-" + [Guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $buildRoot -Force | Out-Null

if (-not $SkipFlash -and -not $ConfirmSharedBus) {
    throw 'Shared-bus flashing requires -ConfirmSharedBus.'
}

function Invoke-Utility {
    param([string[]]$Arguments)

    & $python $utility --port $Port --unsafe-experimental @Arguments
    if ($LASTEXITCODE -ne 0) {
        throw "Addressable utility failed with exit code $LASTEXITCODE."
    }
}

if (-not $SkipFlash) {
    Write-Host 'Building address-specific Node 1-4 applications.'
    for ($node = 1; $node -le 4; $node++) {
        $nodeBuild = Join-Path $buildRoot ("node-$node")
        & $builder -Node $node -BlinkIntervalMs $(if ($node -eq 1) { 500 } elseif ($node -eq 2) { 333 } else { 1000 }) -OutputDirectory $nodeBuild
        if ($LASTEXITCODE -ne 0) {
            throw "Node $node application build failed."
        }
    }
}

Write-Host 'Checking Node 1-4 PING and STATUS before reflashing.'
for ($node = 1; $node -le 4; $node++) {
    Invoke-Utility @('ping', "$node")
    Invoke-Utility @('status', "$node")
}

if ($SkipFlash) {
    Write-Host 'Shared-bus preflight completed; flashing skipped.'
    return
}

for ($node = 1; $node -le 4; $node++) {
    $nodeBuild = Join-Path $buildRoot ("node-$node")
    $hex = Join-Path $nodeBuild ("BlinkNode$node.ino.hex")
    if (-not (Test-Path -LiteralPath $hex -PathType Leaf)) {
        throw "Missing Node $node HEX: $hex"
    }

    Write-Host "Reflashing Node $node."
    Invoke-Utility @('upload', "$node", $hex)
    Start-Sleep -Seconds 9
    Invoke-Utility @('ping', "$node")
    Invoke-Utility @('blink', "$node", '200')
    Invoke-Utility @('status', "$node")
}

Write-Host 'Final Node 1-4 PING and STATUS verification.'
for ($node = 1; $node -le 4; $node++) {
    Invoke-Utility @('ping', "$node")
    Invoke-Utility @('status', "$node")
}

Write-Host 'Four-node addressable shared-bus comprehensive test passed.'
