[CmdletBinding(SupportsShouldProcess = $true, ConfirmImpact = 'High')]
param(
    [Parameter(Mandatory = $true)]
    [ValidatePattern('^COM[0-9]+$')]
    [string]$Port,

    [ValidateSet('atmega328old', 'atmega328')]
    [string]$Processor = 'atmega328old',

    [string]$SketchPath,

    [switch]$ReplaceSketch
)

$ErrorActionPreference = 'Stop'

if (-not $ReplaceSketch) {
    throw 'Uploading ArduinoISP replaces the Nano sketch. Re-run with -ReplaceSketch to proceed.'
}

$arduinoCliCommand = Get-Command 'arduino-cli.exe' -ErrorAction SilentlyContinue
if ($arduinoCliCommand) {
    $arduinoCli = $arduinoCliCommand.Source
}
else {
    $arduinoCli = Join-Path $env:ProgramFiles 'Arduino IDE\resources\app\lib\backend\resources\arduino-cli.exe'
}
if (-not (Test-Path -LiteralPath $arduinoCli -PathType Leaf)) {
    throw "arduino-cli.exe was not found. Install Arduino IDE 2 or add arduino-cli.exe to PATH."
}

if (-not $SketchPath) {
    $programFilesX86 = [Environment]::GetEnvironmentVariable('ProgramFiles(x86)')
    if ($programFilesX86) {
        $SketchPath = Join-Path $programFilesX86 'Arduino\examples\11.ArduinoISP\ArduinoISP'
    }
}
if (-not $SketchPath -or -not (Test-Path -LiteralPath (Join-Path $SketchPath 'ArduinoISP.ino') -PathType Leaf)) {
    throw 'ArduinoISP.ino was not found. Supply -SketchPath with its containing directory.'
}

$fqbn = "arduino:avr:nano:cpu=$Processor"
if ($PSCmdlet.ShouldProcess("Nano on $Port", 'replace its sketch with ArduinoISP')) {
    & $arduinoCli compile --upload --fqbn $fqbn --port $Port $SketchPath
    if ($LASTEXITCODE -ne 0) {
        throw "ArduinoISP upload failed with exit code $LASTEXITCODE."
    }
    Write-Host "ArduinoISP uploaded to Nano on $Port."
}
