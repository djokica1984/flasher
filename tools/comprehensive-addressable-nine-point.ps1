[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)]
    [ValidatePattern('^COM[0-9]+$')]
    [string]$Port,

    [switch]$SkipFlash,
    [switch]$ConfirmSharedBus,
    [ValidateRange(1, 1000)]
    [int]$ValvePulseMs = 100,
    [ValidateRange(1, 512)]
    [int]$PositionToleranceCounts = 32,
    [ValidateRange(1, 128)]
    [int]$EncoderCalibrationCounts = 64
)

$ErrorActionPreference = 'Stop'

$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$python = Join-Path $repoRoot '.venv\Scripts\python.exe'
$builder = Join-Path $PSScriptRoot 'build-attiny1614-addressed-optiboot.ps1'
$utility = Join-Path $PSScriptRoot 'attiny1614-addressed-optiboot.py'
$sketch = Join-Path $repoRoot 'andruino\attiny1614\DRV8871AS5600Node1\DRV8871AS5600Node1.ino'

foreach ($required in @($python, $builder, $utility, $sketch)) {
    if (-not (Test-Path -LiteralPath $required -PathType Leaf)) {
        throw "Required comprehensive-test file was not found: $required"
    }
}
if (-not $SkipFlash -and -not $ConfirmSharedBus) {
    throw 'Shared-bus flashing requires -ConfirmSharedBus.'
}

function Invoke-Utility {
    param([string[]]$Arguments)
    $output = & $python $utility --port $Port --unsafe-experimental @Arguments
    if ($LASTEXITCODE -ne 0) {
        throw "Addressable utility failed: $($Arguments -join ' ')"
    }
    return "$output"
}

function Invoke-NodeCommand {
    param(
        [Parameter(Mandatory = $true)][int]$Node,
        [Parameter(Mandatory = $true)][string[]]$Command
    )
    return (Invoke-Utility (@('command', "$Node") + $Command)).Trim()
}

function Assert-NodeResponse {
    param(
        [Parameter(Mandatory = $true)][int]$Node,
        [Parameter(Mandatory = $true)][string]$Response,
        [Parameter(Mandatory = $true)][string]$Pattern,
        [Parameter(Mandatory = $true)][string]$Description
    )
    if ($Response -notmatch $Pattern) {
        throw "Node $Node ${Description}: unexpected response '$Response'"
    }
}

function Read-Status {
    param([Parameter(Mandatory = $true)][int]$Node)
    $response = Invoke-NodeCommand -Node $Node -Command @('STATUS')
    $pattern = "^NODE $Node STATUS MOTOR (OFF|FORWARD|REVERSE) VALVE (OFF|ON) ENCODER (-?[0-9]+) UPDI (ENABLED|DISABLED) MOTION (IDLE|MOVING|FAULT) TARGET (-?[0-9]+) ANGLE ([0-9]+)$"
    Assert-NodeResponse -Node $Node -Response $response -Pattern $pattern -Description 'STATUS'
    $match = [regex]::Match($response, $pattern)
    return [pscustomobject]@{
        Response = $response
        Motor = $match.Groups[1].Value
        Valve = $match.Groups[2].Value
        Encoder = [int]$match.Groups[3].Value
        Motion = $match.Groups[5].Value
        Target = [int]$match.Groups[6].Value
        Angle = [int]$match.Groups[7].Value
    }
}

function Read-MotionStatus {
    param([Parameter(Mandatory = $true)][int]$Node)
    $response = Invoke-NodeCommand -Node $Node -Command @('MOTION_STATUS')
    $pattern = "^NODE $Node MOTION_STATUS (IDLE|MOVING|FAULT) ENCODER (-?[0-9]+) TARGET (-?[0-9]+) ANGLE ([0-9]+)$"
    Assert-NodeResponse -Node $Node -Response $response -Pattern $pattern -Description 'MOTION_STATUS'
    $match = [regex]::Match($response, $pattern)
    return [pscustomobject]@{
        Response = $response
        Motion = $match.Groups[1].Value
        Encoder = [int]$match.Groups[2].Value
        Target = [int]$match.Groups[3].Value
        Angle = [int]$match.Groups[4].Value
    }
}

function Stop-Node {
    param([Parameter(Mandatory = $true)][int]$Node)
    $response = Invoke-NodeCommand -Node $Node -Command @('STOP')
    Assert-NodeResponse -Node $Node -Response $response -Pattern "^NODE $Node STOPPED VALVE OFF MOTOR OFF$" -Description 'STOP'
}

function Wait-MotionIdle {
    param(
        [Parameter(Mandatory = $true)][int]$Node,
        [int]$TimeoutSeconds = 75
    )
    $deadline = (Get-Date).AddSeconds($TimeoutSeconds)
    while ((Get-Date) -lt $deadline) {
        $motion = Read-MotionStatus -Node $Node
        if ($motion.Motion -eq 'FAULT') {
            throw "Node $Node entered motion FAULT: $($motion.Response)"
        }
        if ($motion.Motion -eq 'IDLE') {
            return $motion
        }
        Start-Sleep -Milliseconds 100
    }
    throw "Node $Node motion exceeded $TimeoutSeconds-second host timeout."
}

function Invoke-PositionMove {
    param(
        [Parameter(Mandatory = $true)][int]$Node,
        [Parameter(Mandatory = $true)][ValidateSet('FORWARD', 'REVERSE')][string]$Direction,
        [Parameter(Mandatory = $true)][int]$Distance
    )
    $status = Read-Status -Node $Node
    if ($status.Motor -ne 'OFF' -or $status.Valve -ne 'OFF' -or $status.Motion -ne 'IDLE') {
        throw "Node $Node is not idle before MOVE: $($status.Response)"
    }
    $start = $status.Encoder
    $response = Invoke-NodeCommand -Node $Node -Command @('MOVE', $Direction, "$Distance")
    Assert-NodeResponse -Node $Node -Response $response -Pattern "^NODE $Node MOVE STARTED $Direction COUNTS $Distance$" -Description 'MOVE'
    $motion = Wait-MotionIdle -Node $Node
    $status = Read-Status -Node $Node
    if ($status.Motor -ne 'OFF' -or $status.Valve -ne 'OFF') {
        throw "Node $Node reported IDLE with an output active: $($status.Response)"
    }
    $delta = $status.Encoder - $start
    if ($delta -eq 0) {
        throw "Node $Node encoder did not change during $Direction MOVE $Distance."
    }
    return [pscustomobject]@{ Status = $status; Delta = $delta }
}

function Pulse-Valve {
    param([Parameter(Mandatory = $true)][int]$Node)
    $status = Read-Status -Node $Node
    if ($status.Motor -ne 'OFF' -or $status.Valve -ne 'OFF' -or $status.Motion -ne 'IDLE') {
        throw "Node $Node is not idle before valve pulse: $($status.Response)"
    }
    $before = $status.Encoder
    $response = Invoke-NodeCommand -Node $Node -Command @('VALVE', 'PULSE', "$ValvePulseMs")
    Assert-NodeResponse -Node $Node -Response $response -Pattern "^NODE $Node VALVE PULSE DONE MS $ValvePulseMs$" -Description 'VALVE PULSE'
    $after = Read-Status -Node $Node
    if ($after.Motor -ne 'OFF' -or $after.Valve -ne 'OFF' -or $after.Motion -ne 'IDLE') {
        throw "Node $Node did not return to idle after valve pulse: $($after.Response)"
    }
    if ([math]::Abs($after.Encoder - $before) -gt 8) {
        throw "Node $Node encoder moved during valve pulse."
    }
    Write-Host "PASS: Node $Node valve pulse ${ValvePulseMs} ms at encoder=$($after.Encoder) angle=$($after.Angle)"
}

function Calibrate-EncoderDirection {
    param([Parameter(Mandatory = $true)][int]$Node)
    $reset = Invoke-NodeCommand -Node $Node -Command @('RESET_ENCODER')
    Assert-NodeResponse -Node $Node -Response $reset -Pattern "^NODE $Node ENCODER 0$" -Description 'RESET_ENCODER'
    $forward = Invoke-PositionMove -Node $Node -Direction FORWARD -Distance $EncoderCalibrationCounts
    $forwardSign = if ($forward.Delta -gt 0) { 1 } else { -1 }
    $reverseDistance = [math]::Min([math]::Abs($forward.Delta), $EncoderCalibrationCounts)
    Invoke-PositionMove -Node $Node -Direction REVERSE -Distance $reverseDistance | Out-Null
    $status = Read-Status -Node $Node
    if ([math]::Abs($status.Encoder) -gt $PositionToleranceCounts) {
        throw "Node $Node did not return close to encoder zero after calibration."
    }
    return $forwardSign
}

function Move-ToEncoderTarget {
    param(
        [Parameter(Mandatory = $true)][int]$Node,
        [Parameter(Mandatory = $true)][int]$Target,
        [Parameter(Mandatory = $true)][int]$ForwardSign
    )
    $status = Read-Status -Node $Node
    $difference = $Target - $status.Encoder
    if ([math]::Abs($difference) -le $PositionToleranceCounts) {
        return
    }
    if (($difference * $ForwardSign) -gt 0) {
        $direction = 'FORWARD'
        $sign = $ForwardSign
    } else {
        $direction = 'REVERSE'
        $sign = -$ForwardSign
    }
    $distance = [math]::Min([math]::Abs($difference), 2048)
    $move = Invoke-PositionMove -Node $Node -Direction $direction -Distance $distance
    $progress = $move.Delta * $sign
    if ($progress -lt 0) {
        throw "Node $Node encoder direction did not match $direction."
    }
}

function Run-NinePointNode {
    param([Parameter(Mandatory = $true)][int]$Node)
    Write-Host "Testing Node $Node 9-point cycle."
    $status = Read-Status -Node $Node
    if ($status.Motor -ne 'OFF' -or $status.Valve -ne 'OFF' -or $status.Motion -ne 'IDLE') {
        throw "Node $Node is not idle: $($status.Response)"
    }
    if ($status.Encoder -eq -999999 -or $status.Angle -lt 0 -or $status.Angle -gt 4095) {
        throw "Node $Node AS5600 is unavailable: $($status.Response)"
    }

    $forwardSign = Calibrate-EncoderDirection -Node $Node
    $zero = Read-Status -Node $Node
    Pulse-Valve -Node $Node

    for ($point = 1; $point -le 9; $point++) {
        $target = $forwardSign * [math]::Floor((($point * 4096) + 4) / 9)
        Move-ToEncoderTarget -Node $Node -Target $target -ForwardSign $forwardSign
        $status = Read-Status -Node $Node
        $error = [math]::Abs($status.Encoder - $target)
        if ($error -gt $PositionToleranceCounts) {
            throw "Node $Node point $point target=$target actual=$($status.Encoder) error=$error"
        }
        Write-Host "PASS: Node $Node point $point/9 encoder=$($status.Encoder) angle=$($status.Angle)"
        Pulse-Valve -Node $Node
    }

    for ($point = 8; $point -ge 0; $point--) {
        $target = $forwardSign * [math]::Floor((($point * 4096) + 4) / 9)
        Move-ToEncoderTarget -Node $Node -Target $target -ForwardSign $forwardSign
        $status = Read-Status -Node $Node
        $error = [math]::Abs($status.Encoder - $target)
        if ($error -gt $PositionToleranceCounts) {
            throw "Node $Node return point $point target=$target actual=$($status.Encoder) error=$error"
        }
        Pulse-Valve -Node $Node
    }
    Stop-Node -Node $Node
    Write-Host "PASS: Node $Node completed 9-point forward/reverse cycle."
}

Write-Host 'Checking PING, STATUS and encoder availability for nodes 1-7.'
for ($node = 1; $node -le 7; $node++) {
    Invoke-Utility @('ping', "$node") | Write-Host
    Invoke-Utility @('status', "$node") | Write-Host
}

if ($SkipFlash) {
    Write-Host 'Shared-bus preflight completed; flashing and actuation skipped.'
    exit 0
}

$buildRoot = Join-Path $env:TEMP ("attiny1614-nine-point-" + [Guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $buildRoot -Force | Out-Null

for ($node = 1; $node -le 7; $node++) {
    $nodeBuild = Join-Path $buildRoot ("node-$node")
    New-Item -ItemType Directory -Path $nodeBuild -Force | Out-Null
    & $builder -Node $node -Sketch $sketch -OutputDirectory $nodeBuild
    if ($LASTEXITCODE -ne 0) {
        throw "Node $node DRV8871 build failed."
    }
    $hexes = @(Get-ChildItem -LiteralPath $nodeBuild -Filter '*.ino.hex' -File)
    if ($hexes.Count -ne 1) {
        throw "Expected one Node $node HEX, found $($hexes.Count)."
    }
    Write-Host "Reflashing Node $node."
    Invoke-Utility @('upload', "$node", $hexes[0].FullName) | Write-Host
    Start-Sleep -Seconds 9
    Invoke-Utility @('ping', "$node") | Write-Host
    Read-Status -Node $node | Out-Null
}

for ($node = 1; $node -le 6; $node++) {
    Run-NinePointNode -Node $node
}

Write-Host 'Testing Node 7 main-valve support.'
Stop-Node -Node 7
Pulse-Valve -Node 7
$node7Status = Read-Status -Node 7
if ($node7Status.Motor -ne 'OFF' -or $node7Status.Valve -ne 'OFF' -or $node7Status.Motion -ne 'IDLE') {
    throw "Node 7 did not finish main-valve test idle: $($node7Status.Response)"
}
Stop-Node -Node 7

Write-Host 'Final PING and STOP verification 1-7.'
for ($node = 1; $node -le 7; $node++) {
    Invoke-Utility @('ping', "$node") | Write-Host
    Stop-Node -Node $node
}

Write-Host 'CYCLE_COMPLETE: Nodes 1-6 completed 9-point cycles; Node 7 main valve passed; all outputs OFF.'
