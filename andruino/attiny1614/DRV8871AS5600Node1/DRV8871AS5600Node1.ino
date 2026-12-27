// ATtiny1614 node 1: addressed Nano/Uno bus, valve NMOS, DRV8871, and AS5600.
#include <Arduino.h>
#include <megaTinyCore.h>
#include <avr/io.h>
#include <stdlib.h>
#include <string.h>

#ifdef ANDRUINO_UART_BOOT
#include <EEPROM.h>
#if !defined(ANDRUINO_UART_NODE_ADDRESS) || ANDRUINO_UART_NODE_ADDRESS < 1 || ANDRUINO_UART_NODE_ADDRESS > 7
#error "ANDRUINO_UART_NODE_ADDRESS must be 1 through 7"
#endif
const uint8_t NODE_ADDRESS = ANDRUINO_UART_NODE_ADDRESS;
#else
const uint8_t NODE_ADDRESS = 1;
#endif
const uint8_t UPDI_GATE_PIN = PIN_PB0;
const uint8_t BUS_TX_PIN = PIN_PB2;
const uint8_t STATUS_LED_PIN = PIN_PA5;
const uint8_t VALVE_GATE_PIN = PIN_PA4;
const uint8_t DRV8871_IN1_PIN = PIN_PA6;
const uint8_t DRV8871_IN2_PIN = PIN_PA7;
const uint8_t DRV8871_SLEEP_PIN = PIN_PB1;
const uint8_t AS5600_SDA_PIN = PIN_PA1;
const uint8_t AS5600_SCL_PIN = PIN_PA2;
const uint16_t LINK_BAUD = 2400;
const uint16_t BUS_TURNAROUND_MS = 10;
const uint16_t MAX_MOTOR_MS = 2000;
const uint16_t MAX_VALVE_ON_MS = 1000;
const uint16_t MAX_POSITION_MOVE_COUNTS = 2048;
const uint32_t POSITION_MOVE_TIMEOUT_MS = 60000;
const uint32_t ENCODER_STALL_TIMEOUT_MS = 3000;
const uint16_t ENCODER_SAMPLE_INTERVAL_MS = 5;
const uint8_t AS5600_ADDRESS = 0x36;
const uint8_t AS5600_RAW_ANGLE_HIGH = 0x0C;
const uint16_t AS5600_HALF_RANGE = 2048;
const uint16_t DEFAULT_BLINK_MS = 1000;

enum MotorDirection { MOTOR_OFF, MOTOR_FORWARD, MOTOR_REVERSE };
enum MotionState { MOTION_IDLE, MOTION_MOVING, MOTION_FAULT };
enum NodeMode { NODE_COMM, NODE_FLASH };

MotorDirection motorDirection = MOTOR_OFF;
MotionState motionState = MOTION_IDLE;
NodeMode nodeMode = NODE_COMM;
uint8_t selectedNode = 0;
bool valveOn = false;
bool encoderAvailable = false;
bool encoderInitialized = false;
bool updiGateEnabled = true;
uint8_t lastI2cError = 0;
uint16_t motorRunDuration = 0;
uint32_t motorStartedAt = 0;
uint32_t valveStartedAt = 0;
uint16_t lastRawAngle = 0;
int32_t encoderPosition = 0;
uint32_t lastEncoderSampleAt = 0;
int32_t moveStartPosition = 0;
int32_t moveTargetPosition = 0;
int32_t lastMotionEncoderPosition = 0;
uint16_t moveDistance = 0;
int8_t moveEncoderSign = 0;
int8_t candidateEncoderSign = 0;
uint8_t candidateEncoderSamples = 0;
uint32_t motionStartedAt = 0;
uint32_t lastEncoderChangeAt = 0;
uint16_t blinkIntervalMs = DEFAULT_BLINK_MS;
uint32_t lastBlinkAt = 0;
bool statusLedOn = false;
bool ledBlinking = true;

void releaseBus() { USART0.CTRLB &= (uint8_t)~USART_TXEN_bm; pinMode(BUS_TX_PIN, INPUT); }
void startTransmit() { digitalWrite(BUS_TX_PIN, HIGH); pinMode(BUS_TX_PIN, OUTPUT); USART0.CTRLB |= USART_TXEN_bm; }
void responseHeader(const __FlashStringHelper *text) {
  delay(BUS_TURNAROUND_MS); startTransmit();
  Serial.print(F("NODE ")); Serial.print(NODE_ADDRESS); Serial.print(' '); Serial.print(text);
}
void finishResponse() { Serial.println(); Serial.flush(); releaseBus(); }
void sendSupplyVoltage() {
  const uint16_t millivolts = readSupplyVoltage();
  responseHeader(F("VDD "));
  Serial.print(millivolts);
  Serial.print(F(" mV"));
  finishResponse();
}

void releaseI2cLine(uint8_t pin) {
  pinMode(pin, INPUT);
}

void pullI2cLineLow(uint8_t pin) {
  digitalWrite(pin, LOW);
  pinMode(pin, OUTPUT);
}

bool raiseI2cClock() {
  releaseI2cLine(AS5600_SCL_PIN);
  for (uint16_t waitUs = 0; waitUs < 200; ++waitUs) {
    if (digitalRead(AS5600_SCL_PIN) == HIGH) return true;
    delayMicroseconds(1);
  }
  return false;
}

bool i2cStart() {
  releaseI2cLine(AS5600_SDA_PIN);
  if (!raiseI2cClock()) {
    lastI2cError = 1;
    return false;
  }
  delayMicroseconds(5);
  if (digitalRead(AS5600_SDA_PIN) == LOW) {
    lastI2cError = 2;
    return false;
  }
  pullI2cLineLow(AS5600_SDA_PIN);
  delayMicroseconds(5);
  pullI2cLineLow(AS5600_SCL_PIN);
  return true;
}

void i2cStop() {
  pullI2cLineLow(AS5600_SDA_PIN);
  delayMicroseconds(5);
  raiseI2cClock();
  delayMicroseconds(5);
  releaseI2cLine(AS5600_SDA_PIN);
  delayMicroseconds(5);
}

bool i2cWriteByte(uint8_t value) {
  for (uint8_t bit = 0; bit < 8; ++bit) {
    if (value & 0x80) releaseI2cLine(AS5600_SDA_PIN);
    else pullI2cLineLow(AS5600_SDA_PIN);
    delayMicroseconds(5);
    if (!raiseI2cClock()) return false;
    delayMicroseconds(5);
    pullI2cLineLow(AS5600_SCL_PIN);
    value <<= 1;
  }
  releaseI2cLine(AS5600_SDA_PIN);
  delayMicroseconds(5);
  if (!raiseI2cClock()) return false;
  const bool acknowledged = digitalRead(AS5600_SDA_PIN) == LOW;
  delayMicroseconds(5);
  pullI2cLineLow(AS5600_SCL_PIN);
  return acknowledged;
}

bool i2cReadByte(uint8_t &value, bool acknowledge) {
  value = 0;
  releaseI2cLine(AS5600_SDA_PIN);
  for (uint8_t bit = 0; bit < 8; ++bit) {
    delayMicroseconds(5);
    if (!raiseI2cClock()) return false;
    value = (uint8_t)((value << 1) | (digitalRead(AS5600_SDA_PIN) == HIGH));
    delayMicroseconds(5);
    pullI2cLineLow(AS5600_SCL_PIN);
  }
  if (acknowledge) pullI2cLineLow(AS5600_SDA_PIN);
  else releaseI2cLine(AS5600_SDA_PIN);
  delayMicroseconds(5);
  if (!raiseI2cClock()) return false;
  delayMicroseconds(5);
  pullI2cLineLow(AS5600_SCL_PIN);
  releaseI2cLine(AS5600_SDA_PIN);
  return true;
}

bool readAs5600RawAngle(uint16_t &angle) {
  lastI2cError = 0;
  if (!i2cStart()) {
    if (lastI2cError == 0) lastI2cError = 1;
  } else if (!i2cWriteByte((AS5600_ADDRESS << 1) | 0)) lastI2cError = 3;
  else if (!i2cWriteByte(AS5600_RAW_ANGLE_HIGH)) lastI2cError = 4;
  if (lastI2cError == 0) {
    releaseI2cLine(AS5600_SDA_PIN);
    if (!raiseI2cClock()) lastI2cError = 5;
    else {
      delayMicroseconds(5);
      pullI2cLineLow(AS5600_SDA_PIN);
      delayMicroseconds(5);
      pullI2cLineLow(AS5600_SCL_PIN);
      if (!i2cWriteByte((AS5600_ADDRESS << 1) | 1)) lastI2cError = 6;
    }
  }
  uint8_t high = 0;
  uint8_t low = 0;
  if (lastI2cError == 0 && !i2cReadByte(high, true)) lastI2cError = 7;
  if (lastI2cError == 0 && !i2cReadByte(low, false)) lastI2cError = 8;
  i2cStop();
  if (lastI2cError != 0) return false;
  angle = (((uint16_t)high << 8) | low) & 0x0FFF;
  return true;
}
void updateEncoder() {
  lastEncoderSampleAt = millis();
  uint16_t angle;
  if (!readAs5600RawAngle(angle)) {
    encoderAvailable = false;
    encoderInitialized = false;
    return;
  }
  encoderAvailable = true;
  if (!encoderInitialized) {
    lastRawAngle = angle;
    encoderInitialized = true;
    return;
  }
  int16_t delta = (int16_t)(angle - lastRawAngle);
  if (delta > (int16_t)AS5600_HALF_RANGE) delta -= 4096;
  if (delta < -(int16_t)AS5600_HALF_RANGE) delta += 4096;
  encoderPosition += delta;
  lastRawAngle = angle;
}
void sampleEncoderIfDue() {
  if (millis() - lastEncoderSampleAt >= ENCODER_SAMPLE_INTERVAL_MS) updateEncoder();
}
void updateUpdiGate() {
  const bool enabled = nodeMode == NODE_FLASH
      ? selectedNode == NODE_ADDRESS
      : updiGateEnabled;
  digitalWrite(UPDI_GATE_PIN, enabled ? LOW : HIGH);
}
void updateStatusLed() {
  if (nodeMode == NODE_FLASH) {
    ledBlinking = false;
    statusLedOn = selectedNode == NODE_ADDRESS;
    digitalWrite(STATUS_LED_PIN, statusLedOn ? LOW : HIGH);
    updateUpdiGate();
    return;
  }
  if (ledBlinking && millis() - lastBlinkAt >= blinkIntervalMs) {
    lastBlinkAt = millis();
    statusLedOn = !statusLedOn;
    digitalWrite(STATUS_LED_PIN, statusLedOn ? LOW : HIGH);
  }
  updateUpdiGate();
}
void stopMotor() {
  digitalWrite(DRV8871_IN1_PIN, LOW); digitalWrite(DRV8871_IN2_PIN, LOW);
  digitalWrite(DRV8871_SLEEP_PIN, LOW);
  motorDirection = MOTOR_OFF;
  motorRunDuration = 0;
}
void startMotor(MotorDirection direction, uint16_t duration) {
  stopMotor();
  delayMicroseconds(200);
  digitalWrite(DRV8871_SLEEP_PIN, HIGH);
  if (direction == MOTOR_FORWARD) digitalWrite(DRV8871_IN1_PIN, HIGH);
  else digitalWrite(DRV8871_IN2_PIN, HIGH);
  motorDirection = direction; motorRunDuration = duration; motorStartedAt = millis();
}
void setValve(bool on) {
  valveOn = on;
  valveStartedAt = on ? millis() : 0;
  digitalWrite(VALVE_GATE_PIN, on ? HIGH : LOW);
}
void stopAll() {
  stopMotor();
  setValve(false);
  motionState = MOTION_IDLE;
  moveTargetPosition = encoderPosition;
}
bool parseDuration(const char *text, uint16_t &value) {
  if (!text || !*text) return false;
  uint32_t parsed = 0;
  while (*text >= '0' && *text <= '9') { parsed = parsed * 10 + (*text++ - '0'); if (parsed > MAX_MOTOR_MS) return false; }
  if (*text || parsed == 0) return false; value = (uint16_t)parsed; return true;
}

bool parseUnsigned(const char *text, uint16_t minimum, uint16_t maximum,
                   uint16_t &value) {
  if (!text || !*text) return false;
  uint32_t parsed = 0;
  while (*text >= '0' && *text <= '9') {
    parsed = parsed * 10 + (uint32_t)(*text++ - '0');
    if (parsed > maximum) return false;
  }
  if (*text || parsed < minimum) return false;
  value = (uint16_t)parsed;
  return true;
}

bool startPositionMove(MotorDirection direction, uint16_t distance) {
  if (motionState != MOTION_IDLE || motorDirection != MOTOR_OFF || valveOn) return false;
  updateEncoder();
  if (!encoderAvailable) return false;
  moveStartPosition = encoderPosition;
  moveTargetPosition = moveStartPosition;
  lastMotionEncoderPosition = encoderPosition;
  moveDistance = distance;
  moveEncoderSign = 0;
  candidateEncoderSign = 0;
  candidateEncoderSamples = 0;
  motionStartedAt = millis();
  lastEncoderChangeAt = motionStartedAt;
  motionState = MOTION_MOVING;
  return true;
}

void updateMotion() {
  if (motionState != MOTION_MOVING) return;
  const uint32_t now = millis();
  if (!encoderAvailable) {
    stopMotor();
    motionState = MOTION_FAULT;
    return;
  }
  if (encoderPosition != lastMotionEncoderPosition) {
    const int32_t delta = encoderPosition - lastMotionEncoderPosition;
    lastMotionEncoderPosition = encoderPosition;
    lastEncoderChangeAt = now;
    if (moveEncoderSign == 0) {
      const int8_t observedSign = delta > 0 ? 1 : -1;
      if (observedSign == candidateEncoderSign) {
        if (candidateEncoderSamples < 2) ++candidateEncoderSamples;
      } else {
        candidateEncoderSign = observedSign;
        candidateEncoderSamples = 1;
      }
      if (candidateEncoderSamples >= 2) {
        moveEncoderSign = candidateEncoderSign;
        moveTargetPosition = moveStartPosition + (int32_t)moveEncoderSign * moveDistance;
      }
    }
    if (moveEncoderSign != 0) {
      const int32_t progress = (encoderPosition - moveStartPosition) * moveEncoderSign;
      if (progress >= moveDistance) {
        stopMotor();
        motionState = MOTION_IDLE;
        return;
      }
    }
  }
  if (now - motionStartedAt >= POSITION_MOVE_TIMEOUT_MS ||
      now - lastEncoderChangeAt >= ENCODER_STALL_TIMEOUT_MS) {
    stopMotor();
    motionState = MOTION_FAULT;
  }
}

bool parseBlinkInterval(const char *text, uint16_t &value) {
  if (!text || !*text) return false;
  uint32_t parsed = 0;
  while (*text >= '0' && *text <= '9') { parsed = parsed * 10 + (*text++ - '0'); if (parsed > 60000) return false; }
  if (*text || parsed < 50) return false;
  value = (uint16_t)parsed;
  return true;
}

void handleCommand(char *line) {
  char *command = strtok(line, " \t"); char *argument = strtok(NULL, " \t");
  if (!command) { responseHeader(F("ERR COMMAND")); finishResponse(); return; }
  if (!strcmp(command, "PING") && !argument) { responseHeader(F("PONG")); finishResponse(); return; }
#ifdef ANDRUINO_UART_BOOT
  if (!strcmp(command, "BOOT") && !argument) {
    if (motorDirection != MOTOR_OFF || motionState != MOTION_IDLE || valveOn) {
      responseHeader(F("ERR STOP OUTPUTS FIRST")); finishResponse(); return;
    }
    EEPROM.update(247, 0x42);
    if (EEPROM.read(247) != 0x42) {
      responseHeader(F("ERR BOOT REQUEST")); finishResponse(); return;
    }
    responseHeader(F("BOOT READY")); finishResponse();
    _PROTECTED_WRITE(RSTCTRL.SWRR, 1);
    return;
  }
#endif
  if (!strcmp(command, "VERSION") && !argument) { responseHeader(F("VERSION ATTINY1614-DRV8871-AS5600-1")); finishResponse(); return; }
  if (!strcmp(command, "VDD") && !argument) { sendSupplyVoltage(); return; }
  if (!strcmp(command, "UPDI") && argument && !strtok(NULL, " \t") &&
      (!strcmp(argument, "ENABLE") || !strcmp(argument, "DISABLE"))) {
    updiGateEnabled = !strcmp(argument, "ENABLE");
    updateUpdiGate();
    responseHeader(F("UPDI ")); Serial.print(!strcmp(argument, "ENABLE") ? F("ENABLED") : F("DISABLED")); finishResponse(); return;
  }
  if (!strcmp(command, "MODE") && argument && !strtok(NULL, " \t")) {
    if (!strcmp(argument, "COMM")) {
      nodeMode = NODE_COMM;
      updiGateEnabled = true;
      ledBlinking = true;
      statusLedOn = false;
      digitalWrite(STATUS_LED_PIN, HIGH);
      lastBlinkAt = millis();
      updateUpdiGate();
      responseHeader(F("MODE COMM")); finishResponse(); return;
    }
    if (!strcmp(argument, "FLASH")) {
      nodeMode = NODE_FLASH;
      updateStatusLed();
      responseHeader(F("MODE FLASH")); finishResponse(); return;
    }
  }
  if (!strcmp(command, "SELECT") && argument) {
    uint16_t requested;
    if (parseUnsigned(argument, 0, 7, requested) && !strtok(NULL, " \t")) {
      selectedNode = (uint8_t)requested;
      updateStatusLed();
      responseHeader(selectedNode == NODE_ADDRESS ? F("SELECTED") : F("NOT SELECTED"));
      finishResponse(); return;
    }
    responseHeader(F("ERR SELECT USES NODE 0 THROUGH 7")); finishResponse(); return;
  }
  if (!strcmp(command, "STOP") && !argument) {
    stopAll(); responseHeader(F("STOPPED VALVE OFF MOTOR OFF")); finishResponse(); return;
  }
  if (!strcmp(command, "LED") && argument && !strtok(NULL, " \t") &&
      (!strcmp(argument, "ON") || !strcmp(argument, "OFF")) && nodeMode == NODE_COMM) {
    ledBlinking = false;
    statusLedOn = !strcmp(argument, "ON");
    digitalWrite(STATUS_LED_PIN, statusLedOn ? LOW : HIGH);
    responseHeader(statusLedOn ? F("LED ON") : F("LED OFF")); finishResponse(); return;
  }
  if (!strcmp(command, "BLINK") && argument) {
    uint16_t interval;
    char *tail = strtok(NULL, " \t");
    if (nodeMode == NODE_COMM && parseBlinkInterval(argument, interval) && tail == NULL) {
      blinkIntervalMs = interval;
      lastBlinkAt = millis();
      statusLedOn = false;
      ledBlinking = true;
      digitalWrite(STATUS_LED_PIN, HIGH);
      responseHeader(F("BLINK ")); Serial.print(blinkIntervalMs); finishResponse(); return;
    }
  }
#ifdef ANDRUINO_UART_BOOT
  if (!strcmp(command, "VALVE") && argument && !strcmp(argument, "PULSE")) {
    uint16_t duration;
    char *durationText = strtok(NULL, " \t");
    if (!parseUnsigned(durationText, 1, MAX_VALVE_ON_MS, duration) ||
        strtok(NULL, " \t")) {
      responseHeader(F("ERR PULSE DURATION")); finishResponse(); return;
    }
    if (valveOn || motorDirection != MOTOR_OFF || motionState != MOTION_IDLE) {
      responseHeader(F("ERR BUSY")); finishResponse(); return;
    }
    setValve(true);
    delay(duration);
    setValve(false);
    responseHeader(F("VALVE PULSE DONE MS ")); Serial.print(duration); finishResponse(); return;
  }
#endif
  if (!strcmp(command, "VALVE") && argument && !strtok(NULL, " \t") && (!strcmp(argument, "ON") || !strcmp(argument, "OFF"))) {
    const bool turnOn = !strcmp(argument, "ON");
    if (turnOn && (motorDirection != MOTOR_OFF || motionState != MOTION_IDLE)) {
      responseHeader(F("ERR BUSY")); finishResponse(); return;
    }
    setValve(turnOn);
    responseHeader(F("VALVE ")); Serial.print(valveOn ? F("ON") : F("OFF")); finishResponse(); return;
  }
  if (!strcmp(command, "MOTOR") && argument) {
    if (!strcmp(argument, "OFF") && !strtok(NULL, " \t")) {
      stopMotor();
      if (motionState == MOTION_MOVING) motionState = MOTION_IDLE;
      responseHeader(F("MOTOR OFF")); finishResponse(); return;
    }
    char *durationText = strtok(NULL, " \t"); uint16_t duration;
    if ((!strcmp(argument, "FORWARD") || !strcmp(argument, "REVERSE")) &&
        parseDuration(durationText, duration) && !strtok(NULL, " \t")) {
      if (valveOn || motionState != MOTION_IDLE) {
        responseHeader(F("ERR BUSY")); finishResponse(); return;
      }
      startMotor(!strcmp(argument, "FORWARD") ? MOTOR_FORWARD : MOTOR_REVERSE, duration);
      responseHeader(F("MOTOR ")); Serial.print(argument); Serial.print(F(" STARTED MS ")); Serial.print(duration); finishResponse(); return;
    }
  }
  if (!strcmp(command, "MOVE") && argument) {
    const bool validDirection = !strcmp(argument, "FORWARD") || !strcmp(argument, "REVERSE");
    char *distanceText = strtok(NULL, " \t");
    uint16_t distance;
    if (validDirection && parseUnsigned(distanceText, 1, MAX_POSITION_MOVE_COUNTS, distance) &&
        !strtok(NULL, " \t")) {
      const MotorDirection direction = !strcmp(argument, "FORWARD") ? MOTOR_FORWARD : MOTOR_REVERSE;
      if (!encoderAvailable) {
        responseHeader(F("ERR ENCODER UNAVAILABLE")); finishResponse(); return;
      }
      if (!startPositionMove(direction, distance)) {
        responseHeader(F("ERR BUSY")); finishResponse(); return;
      }
      responseHeader(F("MOVE STARTED "));
      Serial.print(argument); Serial.print(F(" COUNTS ")); Serial.print(distance);
      finishResponse();
      // Keep motor startup noise out of the bus acknowledgement.
      startMotor(direction, 0);
      return;
    }
  }
  if (!strcmp(command, "MOTION_STATUS") && !argument) {
    sampleEncoderIfDue();
    updateMotion();
    responseHeader(F("MOTION_STATUS "));
    Serial.print(motionState == MOTION_MOVING ? F("MOVING") :
        motionState == MOTION_FAULT ? F("FAULT") : F("IDLE"));
    Serial.print(F(" ENCODER ")); Serial.print(encoderAvailable ? encoderPosition : -999999);
    Serial.print(F(" TARGET ")); Serial.print(moveTargetPosition);
    Serial.print(F(" ANGLE ")); Serial.print(encoderAvailable ? lastRawAngle : 4096);
    finishResponse(); return;
  }
  if (!strcmp(command, "READ_ENCODER") && !argument) {
    updateEncoder(); responseHeader(F("ENCODER "));
    Serial.print(encoderAvailable ? encoderPosition : -999999); finishResponse(); return;
  }
  if (!strcmp(command, "ANGLE") && !argument) {
    uint16_t angle; bool ok = readAs5600RawAngle(angle);
    responseHeader(F("ANGLE "));
    if (ok) Serial.print(angle);
    else { Serial.print(-1); Serial.print(F(" I2C_ERROR ")); Serial.print(lastI2cError); }
    finishResponse(); return;
  }
  if (!strcmp(command, "RESET_ENCODER") && !argument) {
    uint16_t angle;
    if (!readAs5600RawAngle(angle)) {
      responseHeader(F("ERR ENCODER UNAVAILABLE")); finishResponse(); return;
    }
    encoderPosition = 0; lastRawAngle = angle; encoderInitialized = true;
    encoderAvailable = true; lastEncoderSampleAt = millis();
    responseHeader(F("ENCODER 0")); finishResponse(); return;
  }
  if (!strcmp(command, "STATUS") && !argument) {
    updateEncoder(); updateMotion(); responseHeader(F("STATUS MOTOR "));
    Serial.print(motorDirection == MOTOR_FORWARD ? F("FORWARD") : motorDirection == MOTOR_REVERSE ? F("REVERSE") : F("OFF"));
    Serial.print(F(" VALVE ")); Serial.print(valveOn ? F("ON") : F("OFF")); Serial.print(F(" ENCODER ")); Serial.print(encoderAvailable ? encoderPosition : -999999);
    Serial.print(F(" UPDI ")); Serial.print(digitalRead(UPDI_GATE_PIN) == LOW ? F("ENABLED") : F("DISABLED"));
    Serial.print(F(" MOTION "));
    Serial.print(motionState == MOTION_MOVING ? F("MOVING") :
        motionState == MOTION_FAULT ? F("FAULT") : F("IDLE"));
    Serial.print(F(" TARGET ")); Serial.print(moveTargetPosition);
    Serial.print(F(" ANGLE ")); Serial.print(encoderAvailable ? lastRawAngle : 4096);
    finishResponse(); return;
  }
  responseHeader(F("ERR COMMAND")); finishResponse();
}

void setup() {
  digitalWrite(VALVE_GATE_PIN, LOW);
  digitalWrite(DRV8871_IN1_PIN, LOW);
  digitalWrite(DRV8871_IN2_PIN, LOW);
  digitalWrite(DRV8871_SLEEP_PIN, LOW);
  pinMode(VALVE_GATE_PIN, OUTPUT);
  pinMode(DRV8871_IN1_PIN, OUTPUT);
  pinMode(DRV8871_IN2_PIN, OUTPUT);
  pinMode(DRV8871_SLEEP_PIN, OUTPUT);
  pinMode(UPDI_GATE_PIN, OUTPUT);
  pinMode(STATUS_LED_PIN, OUTPUT);
  digitalWrite(STATUS_LED_PIN, HIGH);
  updateUpdiGate();
  releaseI2cLine(AS5600_SDA_PIN);
  releaseI2cLine(AS5600_SCL_PIN);
#ifdef ANDRUINO_UART_BOOT
  Serial.begin(LINK_BAUD, SERIAL_8N1 | SERIAL_RX_ONLY);
#else
  Serial.begin(LINK_BAUD);
#endif
  releaseBus();
  encoderAvailable = readAs5600RawAngle(lastRawAngle);
  encoderInitialized = encoderAvailable;
  encoderPosition = 0;
  lastEncoderSampleAt = millis();
  lastBlinkAt = millis();
}
void loop() {
  static char line[48]; static uint8_t length = 0; static bool overflow = false;
  if (motorDirection != MOTOR_OFF && motorRunDuration != 0 && millis() - motorStartedAt >= motorRunDuration) stopMotor();
  if (valveOn && millis() - valveStartedAt >= MAX_VALVE_ON_MS) setValve(false);
  updateStatusLed();
  sampleEncoderIfDue();
  updateMotion();
  while (Serial.available()) {
    char character = Serial.read();
    if (character == '\n') {
      if (!overflow && length) {
        line[length] = 0; char *address = strtok(line, " \t");
#ifdef ANDRUINO_UART_BOOT
        if (address && address[0] == '0' + NODE_ADDRESS && address[1] == '\0' &&
            address + strlen(address) < line + length) {
          char *commandLine = address + strlen(address) + 1;
          while (*commandLine == ' ' || *commandLine == '\t') ++commandLine;
          if (*commandLine) handleCommand(commandLine);
        }
#else
        if (address && atoi(address) == NODE_ADDRESS) { char *commandLine = address + strlen(address) + 1; while (*commandLine == ' ' || *commandLine == '\t') ++commandLine; handleCommand(commandLine); }
#endif
      }
      length = 0; overflow = false; releaseBus();
    } else if (character != '\r') {
      if (length < sizeof(line) - 1) line[length++] = character; else overflow = true;
    }
  }
}
