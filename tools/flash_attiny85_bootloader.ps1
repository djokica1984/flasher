[CmdletBinding(SupportsShouldProcess = $true, ConfirmImpact = 'High')]
param(
    [Parameter(Mandatory = $true)]
    [ValidatePattern('^COM[0-9]+$')]
    [string]$Port
)

$ErrorActionPreference = 'Stop'

$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$avrdudeRoot = Join-Path $env:LOCALAPPDATA 'Arduino15\packages\arduino\tools\avrdude'
$avrdude = Get-ChildItem -Path $avrdudeRoot -Filter 'avrdude.exe' -Recurse -File -ErrorAction SilentlyContinue |
    Where-Object { $_.FullName -match '\\6\.3\.0-arduino18\\bin\\avrdude\.exe$' } |
    Select-Object -First 1
if (-not $avrdude) {
    throw 'AVRDUDE 6.3.0-arduino18 was not found. Install Arduino AVR Boards in Arduino IDE.'
}

$avrdudeConfig = Join-Path (Split-Path (Split-Path $avrdude.FullName -Parent) -Parent) 'etc\avrdude.conf'
if (-not (Test-Path -LiteralPath $avrdudeConfig -PathType Leaf)) {
    throw "AVRDUDE configuration was not found: $avrdudeConfig"
}

$gitCommand = Get-Command 'git.exe' -ErrorAction SilentlyContinue
if (-not $gitCommand) {
    throw 'git.exe is required to verify the downloaded bootloader image.'
}

$imageUrl = 'https://raw.githubusercontent.com/ArminJo/micronucleus-firmware/bf7b91af215ff090fc8752c4aa6ca03b5ec4631b/firmware/releases/t85_default.hex'
$expectedGitBlob = 'b59d46c92ae27d8082ef4c8f70dec2aaed5a1393'
$imagePath = Join-Path $env:TEMP ('micronucleus_t85_default_' + [Guid]::NewGuid().ToString('N') + '.hex')

try {
    Invoke-WebRequest -UseBasicParsing -Uri $imageUrl -OutFile $imagePath
    $imageGitBlob = (& $gitCommand.Source -C $repoRoot hash-object $imagePath).Trim()
    if ($LASTEXITCODE -ne 0) {
        throw 'Could not calculate the downloaded bootloader image hash.'
    }
    if ($imageGitBlob -ne $expectedGitBlob) {
        throw "Bootloader image hash mismatch: expected $expectedGitBlob, got $imageGitBlob."
    }

    $programmerArgs = @(
        '-C', $avrdudeConfig,
        '-p', 't85',
        '-c', 'stk500v1',
        '-P', $Port,
        '-b', '19200',
        '-U', 'signature:r:-:h'
    )
    $signatureOutput = & $avrdude.FullName @programmerArgs 2>&1
    $signatureExitCode = $LASTEXITCODE
    $signatureText = $signatureOutput | Out-String
    Write-Output $signatureText
    if ($signatureExitCode -ne 0) {
        throw "Could not read the ATtiny85 signature through $Port. Check the ISP sketch, wiring, and serial port."
    }
    if ($signatureText -notmatch '(?i)0x1e,\s*0x93,\s*0xb|Device signature\s*=\s*0x1e930b') {
        throw 'The target signature is not ATtiny85 (1E930B); refusing to erase or write flash.'
    }

    $flashArgs = @(
        '-C', $avrdudeConfig,
        '-v',
        '-p', 't85',
        '-c', 'stk500v1',
        '-P', $Port,
        '-b', '19200',
        '-U', "flash:w:${imagePath}:i",
        '-U', 'lfuse:w:0xe1:m',
        '-U', 'hfuse:w:0xdd:m',
        '-U', 'efuse:w:0xfe:m'
    )
    if ($PSCmdlet.ShouldProcess("ATtiny85 on $Port", 'erase flash, install Micronucleus, and set its 16.5 MHz fuses')) {
        & $avrdude.FullName @flashArgs
        if ($LASTEXITCODE -ne 0) {
            throw "AVRDUDE failed with exit code $LASTEXITCODE."
        }
        Write-Host 'Micronucleus bootloader and fuses were written and verified.'
    }
}
finally {
    if (Test-Path -LiteralPath $imagePath) {
        [System.IO.File]::Delete($imagePath)
    }
}
