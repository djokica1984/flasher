[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)]
    [ValidatePattern('^COM[0-9]+$')]
    [string]$Port,

    [Parameter(Mandatory = $true)]
    [ValidateSet(1, 2)]
    [int]$Node,

    [Parameter(Mandatory = $true)]
    [string]$BuildDirectory,

    [switch]$ConfirmErase,
    [switch]$ConfirmOneNode
)

$ErrorActionPreference = 'Stop'

$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$mergePython = Join-Path $repoRoot '.venv\Scripts\python.exe'
$mergeHelper = Join-Path $repoRoot 'tools\merge-attiny1614-hex.py'
$compareHelper = Join-Path $repoRoot 'tools\compare-attiny1614-hex.py'
if (-not (Test-Path -LiteralPath $mergePython -PathType Leaf)) {
    throw "POC merge Python was not found: $mergePython"
}
if (-not (Test-Path -LiteralPath $mergeHelper -PathType Leaf)) {
    throw "POC HEX merge helper was not found: $mergeHelper"
}
if (-not (Test-Path -LiteralPath $compareHelper -PathType Leaf)) {
    throw "POC HEX compare helper was not found: $compareHelper"
}

if (-not $ConfirmErase -or -not $ConfirmOneNode) {
    throw 'Use -ConfirmErase and -ConfirmOneNode. This operation chip-erases and rewrites the selected ATtiny1614.'
}

$megaRoot = Join-Path $env:LOCALAPPDATA 'Arduino15\packages\megaTinyCore'
$megaPlatform = Join-Path $megaRoot 'hardware\megaavr\2.6.11'
$serialUpdiPython = Join-Path $megaRoot 'tools\python3\3.7.2-post1\python3.exe'
$serialUpdiHelper = Join-Path $megaPlatform 'tools\prog.py'

foreach ($required in @($serialUpdiPython, $serialUpdiHelper)) {
    if (-not (Test-Path -LiteralPath $required -PathType Leaf)) {
        throw "Required SerialUPDI file was not found: $required"
    }
}

$target = Join-Path $BuildDirectory ("node-" + $Node)
$boot = Join-Path $target 'bootloader.hex'
$app = Join-Path $target 'application.hex'
$manifestPath = Join-Path $target 'manifest.json'
foreach ($required in @($boot, $app, $manifestPath)) {
    if (-not (Test-Path -LiteralPath $required -PathType Leaf)) {
        throw "Required POC image or manifest was not found: $required"
    }
}

$manifest = Get-Content -LiteralPath $manifestPath -Raw | ConvertFrom-Json
if ($manifest.node -ne $Node -or $manifest.mcu -ne 'attiny1614') {
    throw 'The manifest does not match the selected node and MCU.'
}
$bootHash = (Get-FileHash -LiteralPath $boot -Algorithm SHA256).Hash.ToLowerInvariant()
$appHash = (Get-FileHash -LiteralPath $app -Algorithm SHA256).Hash.ToLowerInvariant()
if ($bootHash -ne $manifest.bootloader_sha256) {
    throw "Bootloader SHA-256 mismatch: expected $($manifest.bootloader_sha256), got $bootHash."
}
if ($appHash -ne $manifest.application_sha256) {
    throw "Application SHA-256 mismatch: expected $($manifest.application_sha256), got $appHash."
}

Write-Host "Node address: $Node"
Write-Host "Bootloader: $boot"
Write-Host "Bootloader SHA-256: $bootHash"
Write-Host "Application: $app"
Write-Host "Application SHA-256: $appHash"

Write-Host ''
Write-Host 'UPDI wiring required:'
Write-Host '  FT232 TXD -> 4.7 kOhm resistor -> ATtiny PA0/UPDI, physical pin 10'
Write-Host '  FT232 RXD -> ATtiny PA0/UPDI, physical pin 10'
Write-Host '  FT232 VCC -> ATtiny VDD, physical pin 1'
Write-Host '  FT232 GND -> ATtiny GND, physical pin 14'
Write-Host 'Only the node address 1 target should be connected for this operation.'

function Invoke-Updi {
    param([string[]]$Arguments)

    & $serialUpdiPython '-u' $serialUpdiHelper @Arguments
    if ($LASTEXITCODE -ne 0) {
        throw "SerialUPDI failed with exit code $LASTEXITCODE."
    }
}

$combined = Join-Path $target ("combined-$([Guid]::NewGuid().ToString('N')).hex")
$readback = Join-Path $target ("readback-$([Guid]::NewGuid().ToString('N')).hex")
try {
    & $mergePython $mergeHelper $boot $app $combined
    if ($LASTEXITCODE -ne 0) {
        throw "Combined HEX merge failed with exit code $LASTEXITCODE."
    }
    Invoke-Updi @(
        '-t', 'uart', '-u', $Port, '-b', '230400', '-d', 'attiny1614',
        '-a', 'erase', '-v'
    )
    Invoke-Updi @(
        '-t', 'uart', '-u', $Port, '-b', '230400', '-d', 'attiny1614',
        '--fuses',
        '0:0x00', '1:0xE5', '2:0x02', '5:0xC6', '6:0x04', '7:0x00', '8:0x10',
        '-f', $combined, '-a', 'write', '-v'
    )
    if (Test-Path -LiteralPath $readback -PathType Leaf) {
        Remove-Item -LiteralPath $readback -Force
    }
    Invoke-Updi @(
        '-t', 'uart', '-u', $Port, '-b', '230400', '-d', 'attiny1614',
        '-f', $readback, '-a', 'read', '-v'
    )
    & $mergePython $compareHelper $combined $readback
    if ($LASTEXITCODE -ne 0) {
        throw 'Independent full-Flash read-back does not match the combined POC image.'
    }
}
finally {
    if (Test-Path -LiteralPath $combined -PathType Leaf) {
        Remove-Item -LiteralPath $combined -Force
    }
    if (Test-Path -LiteralPath $readback -PathType Leaf) {
        Remove-Item -LiteralPath $readback -Force
    }
}

Write-Host "Node $Node POC bootloader and application writes completed."
