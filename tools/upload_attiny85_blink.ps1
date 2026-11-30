[CmdletBinding(SupportsShouldProcess = $true, ConfirmImpact = 'High')]
param()

$ErrorActionPreference = 'Stop'

$arduinoCliCommand = Get-Command 'arduino-cli.exe' -ErrorAction SilentlyContinue
if ($arduinoCliCommand) {
    $arduinoCli = $arduinoCliCommand.Source
}
else {
    $arduinoCli = Join-Path $env:ProgramFiles 'Arduino IDE\resources\app\lib\backend\resources\arduino-cli.exe'
}
if (-not (Test-Path -LiteralPath $arduinoCli -PathType Leaf)) {
    throw 'arduino-cli.exe was not found. Install Arduino IDE 2 or add arduino-cli.exe to PATH.'
}

$sketchDirectory = (Resolve-Path (Join-Path $PSScriptRoot '..\andruino\attiny85\DigisparkBlink')).Path
$micronucleusRoot = Join-Path $env:LOCALAPPDATA 'Arduino15\packages\digistump\tools\micronucleus'
$micronucleus = Get-ChildItem -Path $micronucleusRoot -Filter 'micronucleus.exe' -Recurse -File -ErrorAction SilentlyContinue |
    Select-Object -First 1
if (-not $micronucleus) {
    throw 'micronucleus.exe was not found. Install the Digistump AVR board package.'
}

$buildDirectory = Join-Path $env:TEMP ('attiny85_blink_' + [Guid]::NewGuid().ToString('N'))
$hexPath = Join-Path $buildDirectory 'DigisparkBlink.ino.hex'
try {
    & $arduinoCli compile --fqbn 'digistump:avr:digispark-tiny' --build-path $buildDirectory $sketchDirectory
    if ($LASTEXITCODE -ne 0) {
        throw "Blink compilation failed with exit code $LASTEXITCODE."
    }
    if (-not (Test-Path -LiteralPath $hexPath -PathType Leaf)) {
        throw "Compiled HEX file was not created: $hexPath"
    }

    if ($PSCmdlet.ShouldProcess('Digispark ATtiny85 connected over USB', 'upload the P1 blink sketch through Micronucleus')) {
        & $micronucleus.FullName --timeout 60 --run $hexPath
        if ($LASTEXITCODE -ne 0) {
            throw "Micronucleus upload failed with exit code $LASTEXITCODE."
        }
        Write-Host 'Blink sketch uploaded and started.'
    }
}
finally {
    if (Test-Path -LiteralPath $buildDirectory) {
        [System.IO.Directory]::Delete($buildDirectory, $true)
    }
}
