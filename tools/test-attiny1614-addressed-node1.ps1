[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)]
    [ValidatePattern('^COM[0-9]+$')]
    [string]$Port,

    [ValidateSet('compile', 'burn-optiboot', 'install-node1', 'ping', 'upload')]
    [string]$Action = 'compile',

    [string]$BuildDirectory,

    [switch]$ConfirmErase
)

$ErrorActionPreference = 'Stop'

$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$python = Join-Path $repoRoot '.venv\Scripts\python.exe'
if (-not (Test-Path -LiteralPath $python -PathType Leaf)) {
    throw "Repository Python environment was not found: $python"
}

if ([string]::IsNullOrWhiteSpace($BuildDirectory)) {
    $BuildDirectory = Join-Path $env:TEMP ("attiny1614-node1-addressed-" + [Guid]::NewGuid().ToString('N'))
}

$windowsHelper = Join-Path $PSScriptRoot 'attiny1614_windows.ps1'
$buildHelper = Join-Path $PSScriptRoot 'build-attiny1614-addressed-optiboot.ps1'
$addressedHelper = Join-Path $PSScriptRoot 'attiny1614-addressed-optiboot.py'

if ($Action -ne 'ping') {
    & $buildHelper -Node 1 -OutputDirectory $BuildDirectory
    if ($LASTEXITCODE -ne 0) {
        throw "Node 1 build failed with exit code $LASTEXITCODE."
    }
}

$nodeHex = Join-Path $BuildDirectory 'BlinkNode1.ino.hex'
if ($Action -in @('install-node1', 'upload') -and
    -not (Test-Path -LiteralPath $nodeHex -PathType Leaf)) {
    throw "Node 1 application HEX was not found: $nodeHex"
}

switch ($Action) {
    'compile' {
        Write-Host "Node 1 addressed application HEX: $nodeHex"
    }
    'burn-optiboot' {
        if (-not $ConfirmErase) {
            throw 'Optiboot provisioning requires -ConfirmErase.'
        }
        & $windowsHelper -Action burn-bootloader -Port $Port -ConfirmErase
    }
    'install-node1' {
        & $windowsHelper -Action upload-uart -Port $Port -ApplicationHex $nodeHex
    }
    'ping' {
        & $python $addressedHelper `
            --port $Port --unsafe-experimental ping 1
    }
    'upload' {
        & $python $addressedHelper `
            --port $Port --unsafe-experimental upload 1 $nodeHex
    }
}
