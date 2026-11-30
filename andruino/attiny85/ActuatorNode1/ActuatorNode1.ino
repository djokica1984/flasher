#include <Arduino.h>
#include <SoftwareSerial.h>
#include <avr/io.h>
#include <avr/wdt.h>
#include <stdlib.h>
#include <string.h>

const uint8_t NODE_ADDRESS = 1;
const uint8_t MOTOR_IN1_PIN = 0;
const uint8_t MOTOR_IN2_PIN = 1;
const uint8_t VALVE_GATE_PIN = 2;
const uint8_t UART_RX_PIN = 3;
const uint8_t UART_TX_PIN = 4;
const uint16_t UART_BAUD = 9600;
const uint16_t MAX_MOTOR_MS = 2000;
const uint16_t MAX_VALVE_ON_MS = 1000;
const uint16_t LINK_TIMEOUT_MS = 500;
const uint16_t MOTOR_DEADTIME_US = 200;

#ifndef ACTUATOR_OUTPUTS_ENABLED
#define ACTUATOR_OUTPUTS_ENABLED 0
#endif

SoftwareSerial linkSerial(UART_RX_PIN, UART_TX_PIN);

enum MotorDirection { MOTOR_OFF, MOTOR_FORWARD, MOTOR_REVERSE };

MotorDirection motorDirection = MOTOR_OFF;
bool valveOn = false;
bool linkFault = false;
uint32_t lastValidCommandAt = 0;
uint32_t motorStartedAt = 0;
uint32_t valveStartedAt = 0;
uint16_t motorDurationMs = 0;
uint16_t lastSequence = 0;
bool hasLastSequence = false;

uint16_t readSupplyMillivolts() {
  const uint8_t savedAdmux = ADMUX;
  const uint8_t savedAdcsra = ADCSRA;
  ADMUX = _BV(MUX3) | _BV(MUX2);
  ADCSRA = _BV(ADEN) | _BV(ADPS2) | _BV(ADPS1) | _BV(ADPS0);
  delay(2);
  ADCSRA |= _BV(ADSC);
  while (ADCSRA & _BV(ADSC)) {}
  ADCSRA |= _BV(ADSC);
  while (ADCSRA & _BV(ADSC)) {}
  const uint16_t reading = ADC;
  ADCSRA = savedAdcsra;
  ADMUX = savedAdmux;
  if (reading == 0) return 0;
  return (uint16_t)(1125300UL / reading);
}

void stopMotor() {
  digitalWrite(MOTOR_IN1_PIN, LOW);
  digitalWrite(MOTOR_IN2_PIN, LOW);
  motorDirection = MOTOR_OFF;
  motorDurationMs = 0;
}

void stopAll() {
  stopMotor();
  digitalWrite(VALVE_GATE_PIN, LOW);
  valveOn = false;
  valveStartedAt = 0;
}

bool startMotor(MotorDirection direction, uint16_t durationMs) {
#if !ACTUATOR_OUTPUTS_ENABLED
  (void)direction;
  (void)durationMs;
  return false;
#else
  if (valveOn || direction == MOTOR_OFF) return false;
  if (motorDirection == direction) {
    motorDurationMs = durationMs;
    motorStartedAt = millis();
    return true;
  }
  stopMotor();
  delayMicroseconds(MOTOR_DEADTIME_US);
  digitalWrite(direction == MOTOR_FORWARD ? MOTOR_IN1_PIN : MOTOR_IN2_PIN, HIGH);
  motorDirection = direction;
  motorDurationMs = durationMs;
  motorStartedAt = millis();
  return true;
#endif
}

bool setValve(bool on) {
  if (!on) {
    valveOn = false;
    valveStartedAt = 0;
    digitalWrite(VALVE_GATE_PIN, LOW);
    return true;
  }
#if !ACTUATOR_OUTPUTS_ENABLED
  return false;
#else
  if (motorDirection != MOTOR_OFF) return false;
  valveOn = true;
  valveStartedAt = millis();
  digitalWrite(VALVE_GATE_PIN, HIGH);
  return true;
#endif
}

void sendHeader(uint16_t sequence, const __FlashStringHelper *payload) {
  linkSerial.print('!');
  if (sequence < 10000) linkSerial.print('0');
  if (sequence < 1000) linkSerial.print('0');
  if (sequence < 100) linkSerial.print('0');
  if (sequence < 10) linkSerial.print('0');
  linkSerial.print(sequence);
  linkSerial.print(' ');
  linkSerial.print(F("NODE "));
  linkSerial.print(NODE_ADDRESS);
  linkSerial.print(' ');
  linkSerial.print(payload);
}

void sendSupplyVoltage(uint16_t sequence) {
  sendHeader(sequence, F("VDD "));
  linkSerial.print(readSupplyMillivolts());
  linkSerial.println(F(" mV"));
}

void sendStatus(uint16_t sequence) {
  sendHeader(sequence, F("STATUS MOTOR "));
  linkSerial.print(motorDirection == MOTOR_FORWARD ? F("FORWARD") :
      motorDirection == MOTOR_REVERSE ? F("REVERSE") : F("OFF"));
  linkSerial.print(F(" VALVE "));
  linkSerial.print(valveOn ? F("ON") : F("OFF"));
  linkSerial.print(F(" VDD "));
  linkSerial.print(readSupplyMillivolts());
  linkSerial.print(F(" mV LINK "));
  linkSerial.print(linkFault ? F("TIMEOUT") : F("OK"));
#if !ACTUATOR_OUTPUTS_ENABLED
  linkSerial.print(F(" OUTPUTS DISABLED"));
#endif
  linkSerial.println();
}

bool parseDuration(const char *text, uint16_t maximum, uint16_t &duration) {
  if (text == NULL || *text == '\0') return false;
  uint32_t parsed = 0;
  while (*text >= '0' && *text <= '9') {
    parsed = parsed * 10 + (uint32_t)(*text++ - '0');
    if (parsed > maximum) return false;
  }
  if (*text != '\0' || parsed == 0) return false;
  duration = (uint16_t)parsed;
  return true;
}

void handleCommand(char *line) {
  if (line[0] != '@') return;
  char *cursor = line + 1;
  uint32_t parsedSequence = 0;
  uint8_t sequenceDigits = 0;
  while (*cursor >= '0' && *cursor <= '9') {
    parsedSequence = parsedSequence * 10 + (uint32_t)(*cursor++ - '0');
    if (parsedSequence > 65535 || ++sequenceDigits > 5) return;
  }
  if (sequenceDigits == 0 || (*cursor != ' ' && *cursor != '\t')) return;
  while (*cursor == ' ' || *cursor == '\t') ++cursor;
  const uint16_t sequence = (uint16_t)parsedSequence;
  if (hasLastSequence && sequence == lastSequence) {
    sendHeader(sequence, F("ERR DUPLICATE REQUEST"));
    linkSerial.println();
    return;
  }
  lastSequence = sequence;
  hasLastSequence = true;

  char *command = strtok(cursor, " \t");
  char *argument = strtok(NULL, " \t");
  if (command == NULL) {
    sendHeader(sequence, F("ERR COMMAND"));
    linkSerial.println();
    return;
  }

  if (!strcmp(command, "PING") && argument == NULL) {
    lastValidCommandAt = millis();
    linkFault = false;
    sendHeader(sequence, F("PONG"));
    linkSerial.println();
    return;
  }
  if (!strcmp(command, "VERSION") && argument == NULL) {
    lastValidCommandAt = millis();
    linkFault = false;
    sendHeader(sequence, F("VERSION ATTINY85-DRV8871-VALVE-1"));
    linkSerial.println();
    return;
  }
  if (!strcmp(command, "HEARTBEAT") && argument == NULL) {
    lastValidCommandAt = millis();
    linkFault = false;
    sendHeader(sequence, F("HEARTBEAT"));
    linkSerial.println();
    return;
  }
  if (!strcmp(command, "VDD") && argument == NULL) {
    lastValidCommandAt = millis();
    linkFault = false;
    sendSupplyVoltage(sequence);
    return;
  }
  if (!strcmp(command, "STATUS") && argument == NULL) {
    lastValidCommandAt = millis();
    linkFault = false;
    sendStatus(sequence);
    return;
  }
  if (!strcmp(command, "STOP") && argument == NULL) {
    stopAll();
    lastValidCommandAt = millis();
    linkFault = false;
    sendHeader(sequence, F("STOPPED VALVE OFF MOTOR OFF"));
    linkSerial.println();
    return;
  }
  if (!strcmp(command, "VALVE") && argument != NULL &&
      strtok(NULL, " \t") == NULL &&
      (!strcmp(argument, "ON") || !strcmp(argument, "OFF"))) {
    const bool turnOn = !strcmp(argument, "ON");
    if (!setValve(turnOn)) {
      sendHeader(sequence, F("ERR "));
#if ACTUATOR_OUTPUTS_ENABLED
      linkSerial.println(F("BUSY"));
#else
      linkSerial.println(F("ACTUATORS DISABLED"));
#endif
      return;
    }
    lastValidCommandAt = millis();
    linkFault = false;
    sendHeader(sequence, turnOn ? F("VALVE ON") : F("VALVE OFF"));
    linkSerial.println();
    return;
  }
  if (!strcmp(command, "MOTOR") && argument != NULL) {
    if (!strcmp(argument, "OFF") && strtok(NULL, " \t") == NULL) {
      stopMotor();
      lastValidCommandAt = millis();
      linkFault = false;
      sendHeader(sequence, F("MOTOR OFF"));
      linkSerial.println();
      return;
    }
    char *durationText = strtok(NULL, " \t");
    uint16_t duration;
    const bool directionValid = !strcmp(argument, "FORWARD") ||
        !strcmp(argument, "REVERSE");
    if (directionValid && parseDuration(durationText, MAX_MOTOR_MS, duration) &&
        strtok(NULL, " \t") == NULL) {
      const MotorDirection direction = !strcmp(argument, "FORWARD")
          ? MOTOR_FORWARD : MOTOR_REVERSE;
      if (!startMotor(direction, duration)) {
        sendHeader(sequence, F("ERR "));
#if ACTUATOR_OUTPUTS_ENABLED
        linkSerial.println(F("BUSY"));
#else
        linkSerial.println(F("ACTUATORS DISABLED"));
#endif
        return;
      }
      lastValidCommandAt = millis();
      linkFault = false;
      sendHeader(sequence, direction == MOTOR_FORWARD
          ? F("MOTOR FORWARD STARTED MS ")
          : F("MOTOR REVERSE STARTED MS "));
      linkSerial.println(duration);
      return;
    }
  }

  sendHeader(sequence, F("ERR COMMAND"));
  linkSerial.println();
}

void updateSafetyTimers() {
  const uint32_t now = millis();
  if ((motorDirection != MOTOR_OFF || valveOn) &&
      now - lastValidCommandAt >= LINK_TIMEOUT_MS) {
    stopAll();
    linkFault = true;
  }
  if (motorDirection != MOTOR_OFF &&
      now - motorStartedAt >= motorDurationMs) {
    stopMotor();
  }
  if (valveOn && now - valveStartedAt >= MAX_VALVE_ON_MS) {
    setValve(false);
  }
}

void setup() {
  digitalWrite(MOTOR_IN1_PIN, LOW);
  digitalWrite(MOTOR_IN2_PIN, LOW);
  digitalWrite(VALVE_GATE_PIN, LOW);
  pinMode(MOTOR_IN1_PIN, OUTPUT);
  pinMode(MOTOR_IN2_PIN, OUTPUT);
  pinMode(VALVE_GATE_PIN, OUTPUT);

  linkSerial.begin(UART_BAUD);
  lastValidCommandAt = millis();
  wdt_enable(WDTO_1S);
}

void loop() {
  static char line[40];
  static uint8_t length = 0;
  static bool overflow = false;

  while (linkSerial.available() > 0) {
    const char character = (char)linkSerial.read();
    if (character == '\r') continue;
    if (character == '\n') {
      if (!overflow && length > 0) {
        line[length] = '\0';
        handleCommand(line);
      }
      length = 0;
      overflow = false;
    } else if (length < sizeof(line) - 1) {
      line[length++] = character;
    } else {
      overflow = true;
    }
  }

  updateSafetyTimers();
  wdt_reset();
}
