[CmdletBinding(SupportsShouldProcess = $true, ConfirmImpact = 'High')]
param(
    [Parameter(Mandatory = $true)]
    [ValidatePattern('^COM[0-9]+$')]
    [string]$Port
)

$ErrorActionPreference = 'Stop'

function Invoke-NativeCommand {
    param(
        [Parameter(Mandatory = $true)]
        [string]$FilePath,

        [Parameter(Mandatory = $true)]
        [string[]]$Arguments,

        [Parameter(Mandatory = $true)]
        [string]$Description
    )

    $previousErrorActionPreference = $ErrorActionPreference
    try {
        $ErrorActionPreference = 'Continue'
        $commandOutput = & $FilePath @Arguments 2>&1
        $exitCode = $LASTEXITCODE
    }
    finally {
        $ErrorActionPreference = $previousErrorActionPreference
    }

    $outputText = $commandOutput | Out-String
    if ($outputText) {
        Write-Host $outputText.TrimEnd()
    }
    if ($exitCode -ne 0) {
        throw "$Description failed with exit code $exitCode."
    }

    return $outputText
}

function Read-AtTiny85Signature {
    param(
        [Parameter(Mandatory = $true)]
        [string]$AvrdudePath,

        [Parameter(Mandatory = $true)]
        [string[]]$ProgrammerArguments
    )

    for ($attempt = 1; $attempt -le 2; $attempt++) {
        try {
            $signatureOutput = Invoke-NativeCommand -FilePath $AvrdudePath -Arguments ($ProgrammerArguments + @(
                '-U', 'signature:r:-:h'
            )) -Description 'ATtiny85 signature read'
        }
        catch {
            if ($attempt -eq 2) {
                throw
            }

            Write-Warning 'The ISP signature read failed; retrying once after a short delay.'
            Start-Sleep -Seconds 2
            continue
        }

        if ($signatureOutput -notmatch '(?i)0x1e,\s*0x93,\s*0xb|Device signature\s*=\s*0x1e930b') {
            throw 'The target signature is not ATtiny85 (1E930B); refusing to erase or write flash.'
        }

        return $signatureOutput
    }

    throw 'Could not read the ATtiny85 signature.'
}

$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path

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
$sketchDirectory = (Resolve-Path (Join-Path $PSScriptRoot '..\andruino\attiny85\DigisparkBlink')).Path
$workDirectory = Join-Path $env:TEMP ('attiny85_provision_' + [Guid]::NewGuid().ToString('N'))
$buildDirectory = Join-Path $workDirectory 'build'
$imagePath = Join-Path $workDirectory 't85_default.hex'
$hexPath = Join-Path $buildDirectory 'DigisparkBlink.ino.hex'

[System.IO.Directory]::CreateDirectory($workDirectory) | Out-Null
try {
    Invoke-WebRequest -UseBasicParsing -Uri $imageUrl -OutFile $imagePath -ErrorAction Stop
    $imageGitBlob = (Invoke-NativeCommand -FilePath $gitCommand.Source -Arguments @('-C', $repoRoot, 'hash-object', $imagePath) -Description 'Bootloader image hash').Trim()
    if ($imageGitBlob -ne $expectedGitBlob) {
        throw "Bootloader image hash mismatch: expected $expectedGitBlob, got $imageGitBlob."
    }

    Invoke-NativeCommand -FilePath $arduinoCli -Arguments @(
        'compile',
        '--fqbn', 'digistump:avr:digispark-tiny',
        '--build-path', $buildDirectory,
        $sketchDirectory
    ) -Description 'Blink sketch compilation' | Out-Null
    if (-not (Test-Path -LiteralPath $hexPath -PathType Leaf)) {
        throw "Compiled HEX file was not created: $hexPath"
    }

    $baseAddress = [long]0
    $highestApplicationByte = [long]-1
    foreach ($line in Get-Content -LiteralPath $hexPath) {
        if ($line.Length -lt 11 -or $line[0] -ne ':') {
            continue
        }

        $byteCount = [Convert]::ToInt32($line.Substring(1, 2), 16)
        $address = [Convert]::ToInt32($line.Substring(3, 4), 16)
        $recordType = [Convert]::ToInt32($line.Substring(7, 2), 16)
        if ($recordType -eq 4) {
            $baseAddress = [long][Convert]::ToInt32($line.Substring(9, 4), 16) * 65536
        }
        elseif ($recordType -eq 2) {
            $baseAddress = [long][Convert]::ToInt32($line.Substring(9, 4), 16) * 16
        }
        elseif ($recordType -eq 0 -and $byteCount -gt 0) {
            $lastAddress = $baseAddress + $address + $byteCount - 1
            if ($lastAddress -gt $highestApplicationByte) {
                $highestApplicationByte = $lastAddress
            }
        }
    }
    if ($highestApplicationByte -lt 0 -or $highestApplicationByte -ge 0x1800) {
        throw 'Compiled HEX is empty or overlaps the Micronucleus bootloader region; refusing to write.'
    }

    $programmerArguments = @(
        '-C', $avrdudeConfig,
        '-p', 't85',
        '-c', 'stk500v1',
        '-P', $Port,
        '-b', '19200'
    )
    Read-AtTiny85Signature -AvrdudePath $avrdude.FullName -ProgrammerArguments $programmerArguments | Out-Null

    if ($PSCmdlet.ShouldProcess("ATtiny85 on $Port", 'erase flash, install Micronucleus, set fuses, and write the 1-second blink sketch')) {
        Invoke-NativeCommand -FilePath $avrdude.FullName -Arguments ($programmerArguments + @(
            '-v',
            '-U', "flash:w:${imagePath}:i",
            '-U', 'lfuse:w:0xe1:m',
            '-U', 'hfuse:w:0xdd:m',
            '-U', 'efuse:w:0xfe:m'
        )) -Description 'Micronucleus bootloader installation' | Out-Null

        Read-AtTiny85Signature -AvrdudePath $avrdude.FullName -ProgrammerArguments $programmerArguments | Out-Null

        $blinkOutput = Invoke-NativeCommand -FilePath $avrdude.FullName -Arguments ($programmerArguments + @(
            '-v',
            '-D',
            '-U', "flash:w:${hexPath}:i"
        )) -Description 'Blink sketch installation'
        if ($blinkOutput -notmatch '(?i)bytes of flash verified') {
            throw 'AVRDUDE did not report successful blink flash verification.'
        }

        Write-Host 'Micronucleus and the 1-second on/off blink sketch were installed and verified.'
    }
}
finally {
    if (Test-Path -LiteralPath $workDirectory) {
        [System.IO.Directory]::Delete($workDirectory, $true)
    }
}
