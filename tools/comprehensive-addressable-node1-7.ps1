[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)]
    [ValidatePattern('^COM[0-9]+$')]
    [string]$Port,

    [ValidateSet('BlinkNodes', 'AS5600', 'DRV8871')]
    [string]$Scenario = 'DRV8871',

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
        throw "Required comprehensive-test file was not found: $required"
    }
}

if (-not $SkipFlash -and -not $ConfirmSharedBus) {
    throw 'Shared-bus flashing requires -ConfirmSharedBus.'
}

$scenarioSketch = switch ($Scenario) {
    'BlinkNodes' { $null }
    'AS5600' { Join-Path $repoRoot 'andruino\attiny1614\AS5600Node1\AS5600Node1.ino' }
    'DRV8871' { Join-Path $repoRoot 'andruino\attiny1614\DRV8871AS5600Node1\DRV8871AS5600Node1.ino' }
}

$buildRoot = Join-Path $env:TEMP ("attiny1614-comprehensive-$Scenario-" + [Guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $buildRoot -Force | Out-Null

function Invoke-Utility {
    param([string[]]$Arguments)

    & $python $utility --port $Port --unsafe-experimental @Arguments
    if ($LASTEXITCODE -ne 0) {
        throw "Addressable utility failed with exit code $LASTEXITCODE."
    }
}

Write-Host "Scenario: $Scenario"
Write-Host 'Checking PING and STATUS 1-7 before reflashing.'
for ($node = 1; $node -le 7; $node++) {
    Invoke-Utility @('ping', "$node")
    Invoke-Utility @('status', "$node")
}

if ($SkipFlash) {
    Write-Host 'Shared-bus preflight completed; flashing skipped.'
    return
}

for ($node = 1; $node -le 7; $node++) {
    $nodeBuild = Join-Path $buildRoot ("node-$node")
    New-Item -ItemType Directory -Path $nodeBuild -Force | Out-Null

    $buildArgs = @{
        Node = $node
        BlinkIntervalMs = $(if ($node -eq 1) { 500 } elseif ($node -eq 2) { 333 } else { 1000 })
        OutputDirectory = $nodeBuild
    }
    if ($Scenario -ne 'BlinkNodes') {
        $buildArgs.Sketch = $scenarioSketch
    }

    & $builder @buildArgs
    if ($LASTEXITCODE -ne 0) {
        throw "Node $node application build failed."
    }

    $hexes = @(Get-ChildItem -LiteralPath $nodeBuild -Filter '*.ino.hex' -File)
    if ($hexes.Count -ne 1) {
        throw "Expected one Node $node HEX, found $($hexes.Count)."
    }

    Write-Host "Reflashing Node $node."
    Invoke-Utility @('upload', "$node", $hexes[0].FullName)
    Start-Sleep -Seconds 9
    Invoke-Utility @('ping', "$node")
    if ($Scenario -eq 'BlinkNodes') {
        Invoke-Utility @('blink', "$node", '200')
    }
    Invoke-Utility @('status', "$node")
}

Write-Host 'Final PING and STATUS 1-7 verification.'
for ($node = 1; $node -le 7; $node++) {
    Invoke-Utility @('ping', "$node")
    Invoke-Utility @('status', "$node")
}

Write-Host "Seven-node $Scenario comprehensive test passed."
