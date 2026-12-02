[CmdletBinding()]
param(
    [string]$ArduinoCli = "$env:ProgramFiles\Arduino IDE\resources\app\lib\backend\resources\arduino-cli.exe",
    [string]$BuildDirectory,
    [switch]$SkipDependencyInstall,
    [switch]$BuildOutputEnabledTiny
)

$ErrorActionPreference = 'Stop'

$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
if (-not $BuildDirectory) {
    $BuildDirectory = Join-Path $repoRoot 'build\esp01s-actuator'
}
if (-not [System.IO.Path]::IsPathRooted($BuildDirectory)) {
    $BuildDirectory = Join-Path $repoRoot $BuildDirectory
}
New-Item -ItemType Directory -Force -Path $BuildDirectory | Out-Null
$BuildDirectory = (Resolve-Path -LiteralPath $BuildDirectory).Path

$cliCommand = Get-Command $ArduinoCli -ErrorAction SilentlyContinue
if (-not $cliCommand) {
    throw "Arduino CLI was not found: $ArduinoCli. Pass its path with -ArduinoCli."
}
$arduinoCliPath = $cliCommand.Source
if (-not $arduinoCliPath) {
    $arduinoCliPath = $cliCommand.Definition
}

$tinyIndex = 'https://drazzy.com/package_drazzy.com_index.json'
$tinyFqbn = 'ATTinyCore:avr:attinyx5:chip=85,clock=8internal,millis=enabled,TimerClockSource=default,LTO=enable,eesave=aenable,bod=2v7'
$espFqbn = 'esp8266:esp8266:generic:eesz=1M'
$tinySketch = Join-Path $repoRoot 'andruino\attiny85\ActuatorNode1'
$espSketch = Join-Path $repoRoot 'andruino\esp8266\ActuatorGateway'
$secretsFile = Join-Path $espSketch 'secrets.h'

if (-not (Test-Path -LiteralPath $secretsFile -PathType Leaf)) {
    throw "Missing $secretsFile. Copy secrets.example.h to secrets.h and configure your own broker credentials and trusted CA."
}
$secretsText = Get-Content -LiteralPath $secretsFile -Raw
if ($secretsText -match 'broker\.example\.net|replace-with-|Replace this line') {
    throw 'secrets.h still contains example values. Configure the broker host, credentials, and trusted CA before building.'
}
foreach ($setting in @(
    'MQTT_DEVICE_ID',
    'MQTT_CLIENT_ID',
    'MQTT_BROKER_HOST',
    'MQTT_BROKER_PORT',
    'MQTT_USERNAME',
    'MQTT_PASSWORD',
    'MQTT_ROOT_CA_PEM'
)) {
    if ($secretsText -notmatch "(?m)^\s*#define\s+$setting\b") {
        throw "secrets.h is missing required setting: $setting"
    }
}
if ($secretsText -notmatch '-----BEGIN CERTIFICATE-----' -or
    $secretsText -notmatch '-----END CERTIFICATE-----') {
    throw 'secrets.h must contain the broker trusted CA certificate.'
}

function Invoke-ArduinoCli {
    param([Parameter(Mandatory = $true)][string[]]$Arguments)

    & $arduinoCliPath @Arguments
    if ($LASTEXITCODE -ne 0) {
        throw "Arduino CLI failed with exit code ${LASTEXITCODE}: arduino-cli $($Arguments -join ' ')"
    }
}

$cliVersion = (& $arduinoCliPath version | Out-String).Trim()
if ($LASTEXITCODE -ne 0) {
    throw 'Could not read the Arduino CLI version.'
}
if ($cliVersion -notmatch '\bVersion:\s*1\.6\.0\b') {
    throw "Arduino CLI 1.6.0 is required for this recorded build profile; found: $cliVersion"
}
Write-Host "Using $cliVersion"

if (-not $SkipDependencyInstall) {
    $configOutput = & $arduinoCliPath config dump
    if ($LASTEXITCODE -ne 0) {
        throw 'Could not read the Arduino CLI configuration.'
    }
    if (($configOutput -join "`n") -notmatch [regex]::Escape($tinyIndex)) {
        Invoke-ArduinoCli @('config', 'add', 'board_manager.additional_urls', $tinyIndex)
    }

    Invoke-ArduinoCli @('core', 'update-index')
    Invoke-ArduinoCli @('core', 'install', 'ATTinyCore:avr@1.5.2')
    Invoke-ArduinoCli @('core', 'install', 'esp8266:esp8266@3.1.2')
    Invoke-ArduinoCli @('lib', 'install', 'WiFiManager@2.0.17')
    Invoke-ArduinoCli @('lib', 'install', 'PubSubClient@2.8.0')
}

$coreList = & $arduinoCliPath core list
if ($LASTEXITCODE -ne 0) {
    throw 'Could not verify installed Arduino cores.'
}
$libraryList = & $arduinoCliPath lib list
if ($LASTEXITCODE -ne 0) {
    throw 'Could not verify installed Arduino libraries.'
}
if (-not ($coreList -match '^\s*ATTinyCore:avr\s+1\.5\.2(?:\s|$)')) {
    throw 'ATTinyCore:avr 1.5.2 is not installed; rerun without -SkipDependencyInstall.'
}
if (-not ($coreList -match '^\s*esp8266:esp8266\s+3\.1\.2(?:\s|$)')) {
    throw 'esp8266:esp8266 3.1.2 is not installed; rerun without -SkipDependencyInstall.'
}
if (-not ($libraryList -match '^\s*WiFiManager\s+2\.0\.17(?:\s|$)')) {
    throw 'WiFiManager 2.0.17 is not installed; rerun without -SkipDependencyInstall.'
}
if (-not ($libraryList -match '^\s*PubSubClient\s+2\.8(?:\.0)?(?:\s|$)')) {
    throw 'PubSubClient 2.8.0 is not installed; rerun without -SkipDependencyInstall.'
}

$safeTinyOutput = Join-Path $BuildDirectory 'attiny85-safe'
$espOutput = Join-Path $BuildDirectory 'esp8266'
New-Item -ItemType Directory -Force -Path $safeTinyOutput, $espOutput | Out-Null

Invoke-ArduinoCli @(
    'compile',
    '--fqbn', $tinyFqbn,
    '--output-dir', $safeTinyOutput,
    $tinySketch
)

Invoke-ArduinoCli @(
    'compile',
    '--fqbn', $espFqbn,
    '--output-dir', $espOutput,
    $espSketch
)

$artifacts = @(
    (Join-Path $safeTinyOutput 'ActuatorNode1.ino.hex'),
    (Join-Path $espOutput 'ActuatorGateway.ino.bin')
)

if ($BuildOutputEnabledTiny) {
    $enabledTinyOutput = Join-Path $BuildDirectory 'attiny85-outputs-enabled'
    New-Item -ItemType Directory -Force -Path $enabledTinyOutput | Out-Null
    Invoke-ArduinoCli @(
        'compile',
        '--fqbn', $tinyFqbn,
        '--build-property', 'compiler.cpp.extra_flags=-DACTUATOR_OUTPUTS_ENABLED=1',
        '--output-dir', $enabledTinyOutput,
        $tinySketch
    )
    $artifacts += Join-Path $enabledTinyOutput 'ActuatorNode1.ino.hex'
}

$missingArtifacts = @($artifacts | Where-Object { -not (Test-Path -LiteralPath $_ -PathType Leaf) })
if ($missingArtifacts.Count -gt 0) {
    throw "Expected build artifact was not produced: $($missingArtifacts -join ', ')"
}

$gitCommand = Get-Command git.exe -ErrorAction SilentlyContinue
$sourceRevision = 'unavailable'
if ($gitCommand) {
    $revisionOutput = & $gitCommand.Source -C $repoRoot rev-parse HEAD 2>$null
    if ($LASTEXITCODE -eq 0) {
        $sourceRevision = ($revisionOutput | Out-String).Trim()
    }
}

$hashLines = foreach ($artifact in $artifacts) {
    $hash = (Get-FileHash -LiteralPath $artifact -Algorithm SHA256).Hash.ToLowerInvariant()
    $relativePath = $artifact.Substring($BuildDirectory.Length).TrimStart('\')
    "$hash  $relativePath"
}
$manifestPath = Join-Path $BuildDirectory 'SHA256SUMS.txt'
$hashLines | Set-Content -LiteralPath $manifestPath -Encoding ascii

$manifest = @(
    "Source revision: $sourceRevision",
    "Arduino CLI: $cliVersion",
    "ATtiny85 FQBN: $tinyFqbn",
    'ATTinyCore:avr 1.5.2',
    "ESP8266 FQBN: $espFqbn",
    'esp8266:esp8266 3.1.2',
    'WiFiManager 2.0.17',
    'PubSubClient 2.8.0',
    '',
    'Installed cores:',
    ($coreList -join "`n"),
    '',
    'Installed libraries:',
    ($libraryList -join "`n"),
    '',
    'SHA-256:',
    ($hashLines -join "`n")
)
Set-Content -LiteralPath (Join-Path $BuildDirectory 'BUILD-INFO.txt') -Value $manifest -Encoding utf8

Write-Host ''
Write-Host 'Safe ATtiny85 and ESP-01S firmware builds completed.'
Write-Host "Build information: $(Join-Path $BuildDirectory 'BUILD-INFO.txt')"
Write-Host "SHA-256 checksums: $manifestPath"
if ($BuildOutputEnabledTiny) {
    Write-Warning 'An output-enabled ATtiny85 image was also built. Keep actuator power disconnected until the hardware safety checks in the commissioning guide are complete.'
}
Write-Host 'This script only builds firmware; it does not flash devices, change fuses, or enable actuator power.'
