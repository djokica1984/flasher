[CmdletBinding(SupportsShouldProcess = $true, ConfirmImpact = 'High')]
param(
    [Parameter(Mandatory = $true)]
    [ValidateSet('compile', 'burn-bootloader', 'upload-uart', 'upload-updi', 'full')]
    [string]$Action,

    [Parameter(Mandatory = $true)]
    [ValidatePattern('^COM[0-9]+$')]
    [string]$Port,

    [string]$Sketch,
    [string]$BootloaderHex,
    [string]$ApplicationHex,
    [string]$OutputDirectory,

    [switch]$ConfirmErase
)

$ErrorActionPreference = 'Stop'

$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
if ([string]::IsNullOrWhiteSpace($Sketch)) {
    $Sketch = Join-Path $repoRoot 'andruino\attiny1614\Blink300\Blink300.ino'
}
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

$megaRoot = Join-Path $env:LOCALAPPDATA 'Arduino15\packages\megaTinyCore'
$megaPlatform = Join-Path $megaRoot 'hardware\megaavr\2.6.11'
$serialUpdiPython = Join-Path $megaRoot 'tools\python3\3.7.2-post1\python3.exe'
$serialUpdiHelper = Join-Path $megaPlatform 'tools\prog.py'
$defaultBootloader = Join-Path $megaPlatform 'bootloaders\hex\optiboot_txyz_all8sec.hex'

foreach ($required in @($megaPlatform, $serialUpdiPython, $serialUpdiHelper, $defaultBootloader)) {
    if (-not (Test-Path -LiteralPath $required)) {
        throw "Required megaTinyCore file or directory was not found: $required"
    }
}

$avrAvrdude = Get-ChildItem -Path (Join-Path $env:LOCALAPPDATA 'Arduino15\packages\arduino\tools\avrdude') `
    -Filter 'avrdude.exe' -Recurse -File -ErrorAction SilentlyContinue |
    Where-Object { $_.FullName -match '\\6\.3\.0-arduino18\\bin\\avrdude\.exe$' } |
    Select-Object -First 1
if (-not $avrAvrdude) {
    throw 'Arduino AVR AVRDUDE was not found. Install Arduino AVR Boards.'
}
$avrdudeConfig = Join-Path $megaPlatform 'avrdude.conf'
if (-not (Test-Path -LiteralPath $avrdudeConfig -PathType Leaf)) {
    throw "AVRDUDE configuration was not found: $avrdudeConfig"
}

if ([string]::IsNullOrWhiteSpace($OutputDirectory)) {
    $OutputDirectory = Join-Path $env:TEMP ('attiny1614_windows_' + [Guid]::NewGuid().ToString('N'))
}
New-Item -ItemType Directory -Path $OutputDirectory -Force | Out-Null

$sketch = (Resolve-Path $Sketch -ErrorAction Stop).Path
$fqbn = 'megaTinyCore:megaavr:atxy4o:chip=1614,clocko=20internal,startuptimeopti=8,bodvoltage=1v8,bodmode=disabled,bootloaderuart=default,resetpinopti=UPDI,entrycond=all'

function Invoke-Checked {
    param([scriptblock]$Command, [string]$Failure)

    & $Command | Out-Host
    if ($LASTEXITCODE -ne 0) {
        throw "$Failure (exit code $LASTEXITCODE)."
    }
}

function Compile-Application {
    param([string]$BuildDirectory)

    if (Test-Path -LiteralPath $BuildDirectory) {
        [System.IO.Directory]::Delete($BuildDirectory, $true)
    }
    Write-Host "Compiling $sketch"
    Invoke-Checked -Command {
        & $arduinoCli compile --fqbn $fqbn --build-path $BuildDirectory $sketch
    } -Failure 'Arduino CLI compilation failed'

    $hex = Join-Path $BuildDirectory ([System.IO.Path]::GetFileName($sketch) -replace '\.ino$', '.ino.hex')
    if (-not (Test-Path -LiteralPath $hex -PathType Leaf)) {
        throw "Compiled application HEX was not found: $hex"
    }
    return (Resolve-Path $hex).Path
}

if ($Action -ne 'burn-bootloader') {
    $buildDirectory = Join-Path $OutputDirectory 'application'
    $compiledHex = Compile-Application $buildDirectory

    if ([string]::IsNullOrWhiteSpace($ApplicationHex)) {
        $ApplicationHex = $compiledHex
    }
}

if ($Action -eq 'compile') {
    Write-Host "Application HEX: $ApplicationHex"
    return
}

if ($Action -eq 'burn-bootloader' -or $Action -eq 'full') {
    if ([string]::IsNullOrWhiteSpace($BootloaderHex)) {
        $BootloaderHex = $defaultBootloader
    }
    $BootloaderHex = (Resolve-Path $BootloaderHex -ErrorAction Stop).Path
    $bootHash = (Get-FileHash -LiteralPath $BootloaderHex -Algorithm SHA256).Hash.ToLowerInvariant()
    Write-Host "Bootloader HEX: $BootloaderHex"
    Write-Host "Bootloader SHA-256: $bootHash"

    Write-Host ''
    Write-Host 'UPDI rewiring required:'
    Write-Host '  FT232 TXD -> 4.7 kOhm resistor -> ATtiny PA0/UPDI, physical pin 10'
    Write-Host '  FT232 RXD -> ATtiny PA0/UPDI, physical pin 10'
    Write-Host '  FT232 VCC -> ATtiny VDD, physical pin 1'
    Write-Host '  FT232 GND -> ATtiny GND, physical pin 14'

    if (-not $ConfirmErase) {
        throw 'Burning a bootloader erases flash and lock bits. Re-run with -ConfirmErase.'
    }

    if ($PSCmdlet.ShouldProcess("ATtiny1614 on $Port", 'chip-erase and install Optiboot')) {
        Invoke-Checked -Command {
            & $serialUpdiPython '-u' $serialUpdiHelper `
                '-t' 'uart' '-u' $Port '-b' '230400' '-d' 'attiny1614' `
                '--fuses' '0:0x00' '1:0x00' '2:0x02' '5:0b11000101' '6:0x04' '7:0x00' '8:0x02' '4:0x00' `
                '-f' $BootloaderHex '-a' 'write' '-v'
        } -Failure 'SerialUPDI bootloader write failed'

        Write-Host 'Bootloader write and read-back verification completed.'
    }

    Write-Host ''
    Write-Host 'UART rewiring required:'
    Write-Host '  FT232 TXD -> ATtiny PB3/RX, physical pin 6'
    Write-Host '  FT232 RXD -> ATtiny PB2/TX, physical pin 7'
    Write-Host '  FT232 VCC -> ATtiny VDD, physical pin 1'
    Write-Host '  FT232 GND -> ATtiny GND, physical pin 14'
    Write-Host 'Disconnect UPDI before UART upload.'
}

if ($Action -eq 'upload-uart' -or $Action -eq 'full') {
    $ApplicationHex = (Resolve-Path $ApplicationHex -ErrorAction Stop).Path
    Write-Host "UART application HEX: $ApplicationHex"
    Write-Host 'Confirm FT232 TXD/RXD are rewired to PB3/PB2 and UPDI is disconnected.'
    Write-Host 'Power-cycle the ATtiny within the Optiboot 8-second entry window.'
    if ($Action -eq 'full') {
        Read-Host 'Change the wiring to UART, then press Enter to start the application upload'
    }

    if ($PSCmdlet.ShouldProcess("ATtiny1614 on $Port", 'upload application through Optiboot UART')) {
        Invoke-Checked -Command {
            & $avrAvrdude.FullName '-C' $avrdudeConfig '-v' '-p' 't1614' '-c' 'arduino' `
                '-P' $Port '-b' '115200' '-D' `
                '-U' "flash:w:${ApplicationHex}:i" `
                '-U' "flash:v:${ApplicationHex}:i"
        } -Failure 'Optiboot UART application upload failed'
        Write-Host 'UART application write and verification completed.'
    }
}

if ($Action -eq 'upload-updi') {
    $ApplicationHex = (Resolve-Path $ApplicationHex -ErrorAction Stop).Path
    Write-Host "UPDI application HEX: $ApplicationHex"
    Write-Host 'UPDI rewiring required: TXD through 4.7 kOhm to PA0/pin 10; RXD to PA0/pin 10.'

    if ($PSCmdlet.ShouldProcess("ATtiny1614 on $Port", 'upload application through SerialUPDI')) {
        Invoke-Checked -Command {
            & $serialUpdiPython '-u' $serialUpdiHelper `
                '-t' 'uart' '-u' $Port '-b' '230400' '-d' 'attiny1614' `
                '-f' $ApplicationHex '-a' 'write' '-v'
        } -Failure 'SerialUPDI application write failed'
        Write-Host 'UPDI application write completed.'
    }
}
