[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)]
    [ValidateRange(1, 7)]
    [int]$Node,

    [string]$Sketch,
    [string]$OutputDirectory,

    [ValidateRange(50, 60000)]
    [int]$BlinkIntervalMs = $(if ($Node -eq 1) { 500 } else { 333 })
)

$ErrorActionPreference = 'Stop'

$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
if ([string]::IsNullOrWhiteSpace($Sketch)) {
    $Sketch = Join-Path $repoRoot "andruino\attiny1614\BlinkNode$Node\BlinkNode$Node.ino"
}
$sketch = (Resolve-Path $Sketch -ErrorAction Stop).Path

$arduinoCli = Get-Command 'arduino-cli.exe' -ErrorAction SilentlyContinue
if ($arduinoCli) {
    $arduinoCli = $arduinoCli.Source
}
else {
    $candidate = 'C:\Program Files\Arduino IDE\resources\app\lib\backend\resources\arduino-cli.exe'
    if (Test-Path -LiteralPath $candidate -PathType Leaf) {
        $arduinoCli = $candidate
    }
}
if (-not $arduinoCli -or -not (Test-Path -LiteralPath $arduinoCli -PathType Leaf)) {
    throw 'arduino-cli.exe was not found.'
}

if ([string]::IsNullOrWhiteSpace($OutputDirectory)) {
    $OutputDirectory = Join-Path $env:TEMP ("attiny1614-addressed-node-$Node-" + [Guid]::NewGuid().ToString('N'))
}
$OutputDirectory = (New-Item -ItemType Directory -Path $OutputDirectory -Force).FullName

$fqbn = (
    'megaTinyCore:megaavr:atxy4o:' +
    'chip=1614,clocko=20internal,startuptimeopti=8,bodvoltage=1v8,' +
    'bodmode=disabled,bootloaderuart=default,resetpinopti=UPDI,entrycond=all'
)

& $arduinoCli compile `
    --fqbn $fqbn `
    --libraries (Join-Path $repoRoot 'andruino\attiny1614\libraries') `
    --build-property "compiler.cpp.extra_flags=-DANDRUINO_UART_BOOT=1 -DANDRUINO_UART_NODE_ADDRESS=$Node -DNODE_BLINK_INTERVAL_MS=$BlinkIntervalMs" `
    --output-dir $OutputDirectory `
    $sketch

if ($LASTEXITCODE -ne 0) {
    throw "Node $Node application compilation failed with exit code $LASTEXITCODE."
}

$hexes = @(Get-ChildItem -LiteralPath $OutputDirectory -Filter '*.ino.hex' -File)
if ($hexes.Count -ne 1) {
    throw "Expected one compiled node $Node HEX, found $($hexes.Count)."
}
$hex = $hexes[0].FullName

Write-Host "Node $Node application HEX: $hex"
Write-Host "SHA-256: $((Get-FileHash -LiteralPath $hex -Algorithm SHA256).Hash)"
