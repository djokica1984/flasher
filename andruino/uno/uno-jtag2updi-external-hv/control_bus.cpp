#include "control_bus.h"

#include <Arduino.h>
#include <EEPROM.h>
#include <SoftwareSerial.h>
#include <avr/pgmspace.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <util/delay.h>

#include "JICE_io.h"
#include "sys.h"

namespace {
const uint8_t BUS_PIN = 5;
const uint8_t FIRST_NODE = 1;
const uint8_t LAST_NODE = 7;
uint8_t activeNodeMask = (_BV(1) | _BV(2) | _BV(3) | _BV(4) | _BV(5) | _BV(6) | _BV(7));
const uint16_t BUS_BAUD = 2400;
const uint16_t RESPONSE_TIMEOUT_MS = 700;
const uint8_t REQUEST_ATTEMPTS = 3;
const uint8_t RETRY_DELAY_MS = 20;
const uint8_t RESPONSE_SIZE = 128;
const uint8_t EEPROM_MODE_ADDRESS = 0;
const uint8_t EEPROM_SELECTED_ADDRESS = 1;
const uint8_t EEPROM_MAGIC_ADDRESS = 2;
const uint8_t EEPROM_DESCRIPTOR_STAGE_ADDRESS = 3;
const uint8_t EEPROM_DESCRIPTOR_CRC_ADDRESS = 4;
const uint8_t EEPROM_DESCRIPTOR_RECEIVE_COMMAND_ADDRESS = 8;
const uint8_t EEPROM_DESCRIPTOR_DISPATCH_COMMAND_ADDRESS = 9;
const uint8_t EEPROM_MAGIC = 0xA7;
const uint8_t DEFAULT_UPDI_SENSE_PIN = A2;
const uint8_t DEFAULT_UPDI_SWITCH_PIN = 2;
const uint8_t HV_SWITCH_PIN = 3;
const uint8_t UPDI_DATA_PIN = 6;
const uint8_t EXTRA_SWITCH_PIN_1 = 4;
const uint8_t EXTRA_SWITCH_PIN_2 = 7;
const uint8_t SENSE_SAMPLES = 16;
const uint16_t SENSE_REFERENCE_MV = 5000;
const uint8_t SWITCH_OFF = 0;
const uint8_t SWITCH_UPDI = 1;
const uint8_t SWITCH_HV = 2;

SoftwareSerial busSerial(BUS_PIN, BUS_PIN);
bool communicationMode = true;
uint8_t selectedNode = 0;
uint8_t selectedAnalogSwitch = SWITCH_OFF;
uint8_t updiSwitchPin = DEFAULT_UPDI_SWITCH_PIN;
uint8_t updiSensePin = DEFAULT_UPDI_SENSE_PIN;
volatile uint8_t recoveryCommandStep = 0;
volatile uint8_t recoveryDescriptorStep = 0;
uint16_t recoveryDescriptorCalculatedCrc = 0;
uint16_t recoveryDescriptorReceivedCrc = 0;

void waitMilliseconds(uint8_t duration) {
  while (duration-- != 0) _delay_ms(1);
}

bool switchActiveHigh(uint8_t pin) {
  if (pin == DEFAULT_UPDI_SWITCH_PIN) return EXTERNAL_DATA_ACTIVE_HIGH != 0;
  if (pin == HV_SWITCH_PIN) return EXTERNAL_HV_ACTIVE_HIGH != 0;
  if (pin == EXTRA_SWITCH_PIN_2) return EXTERNAL_POWER_ACTIVE_HIGH != 0;
  return EXTERNAL_SWITCH_ACTIVE_HIGH != 0;
}

void writeAnalogSwitch(uint8_t pin, bool enabled) {
  const bool high = enabled == switchActiveHigh(pin);
  digitalWrite(pin, high ? HIGH : LOW);
}

void disableSignalSwitches() {
  writeAnalogSwitch(DEFAULT_UPDI_SWITCH_PIN, false);
  SYS::externalHVDisarm();
  writeAnalogSwitch(EXTRA_SWITCH_PIN_1, false);
  selectedAnalogSwitch = SWITCH_OFF;
}

void disableAnalogSwitches() {
  disableSignalSwitches();
  writeAnalogSwitch(EXTRA_SWITCH_PIN_2, false);
}

void setTargetPower(bool enabled) {
  disableSignalSwitches();
  waitMilliseconds(2);
  pinMode(EXTRA_SWITCH_PIN_2, OUTPUT);
  writeAnalogSwitch(EXTRA_SWITCH_PIN_2, enabled);
}

void selectUpdiSwitch(uint8_t controlPin, uint8_t sensePin) {
  disableSignalSwitches();
  waitMilliseconds(2);
  updiSwitchPin = controlPin;
  updiSensePin = sensePin;
  writeAnalogSwitch(updiSwitchPin, false);
  pinMode(updiSwitchPin, OUTPUT);
  writeAnalogSwitch(updiSwitchPin, true);
  selectedAnalogSwitch = SWITCH_UPDI;
  waitMilliseconds(10);
}

bool parseSwitchPin(const char *text, uint8_t &pin) {
  if (text[0] != 'D' || text[2] != '\0') return false;
  if (text[1] == '2') pin = 2;
  else if (text[1] == '4') pin = EXTRA_SWITCH_PIN_1;
  else return false;
  return true;
}

bool parseSensePin(const char *text, uint8_t &pin) {
  if (text[0] != 'A' || text[1] < '0' || text[1] > '5' ||
      text[2] != '\0') return false;
  pin = A0 + (text[1] - '0');
  return true;
}

char *nextToken(char *&cursor) {
  while (*cursor == ' ' || *cursor == '\t') ++cursor;
  if (*cursor == '\0') return NULL;

  char *token = cursor;
  while (*cursor != '\0' && *cursor != ' ' && *cursor != '\t') ++cursor;
  if (*cursor != '\0') *cursor++ = '\0';
  return token;
}

uint16_t readAnalogAverage(uint8_t pin) {
  uint32_t sum = 0;
  for (uint8_t sample = 0; sample < SENSE_SAMPLES; ++sample) {
    sum += analogRead(pin);
  }
  return (sum + SENSE_SAMPLES / 2) / SENSE_SAMPLES;
}

#ifdef EXTERNAL_UPDI_VREF_SENSE
bool readBandgapAdc(uint16_t &reading) {
  if (!(ADCSRA & _BV(ADEN))) return false;
  const uint8_t previousAdmux = ADMUX;
  ADMUX = _BV(REFS0) | _BV(MUX3) | _BV(MUX2) | _BV(MUX1);
  waitMilliseconds(2);
  bool complete = true;
  for (uint8_t sample = 0; sample < 2; ++sample) {
    ADCSRA |= _BV(ADSC);
    uint16_t remaining = 65535;
    while ((ADCSRA & _BV(ADSC)) && --remaining) {}
    if (ADCSRA & _BV(ADSC)) {
      complete = false;
      break;
    }
    reading = ADC;
  }
  ADMUX = previousAdmux;
  return complete && reading > 0 && reading < 1023;
}
#endif

struct BusRuntimeState {
  uint8_t sreg;
  uint8_t tccr0a;
  uint8_t tccr0b;
  uint8_t tcnt0;
  uint8_t ocr0a;
  uint8_t tifr0;
  uint8_t timsk0;
};

BusRuntimeState beginBusRuntime() {
  BusRuntimeState state;
  state.sreg = SREG;
  cli();
  state.tccr0a = TCCR0A;
  state.tccr0b = TCCR0B;
  state.tcnt0 = TCNT0;
  state.ocr0a = OCR0A;
  state.tifr0 = TIFR0;
  state.timsk0 = TIMSK0;
  TCCR0A = _BV(WGM01) | _BV(WGM00);
  TCCR0B = _BV(CS01) | _BV(CS00);
  TCNT0 = 0;
  OCR0A = 0;
  TIFR0 = _BV(TOV0);
  TIMSK0 |= _BV(TOIE0);
  sei();
  return state;
}

void endBusRuntime(const BusRuntimeState &state) {
  cli();
  TCCR0A = state.tccr0a;
  TCCR0B = state.tccr0b;
  TCNT0 = state.tcnt0;
  OCR0A = state.ocr0a;
  TIFR0 = state.tifr0;
  TIMSK0 = state.timsk0;
  SREG = state.sreg;
}

void releaseBus() {
  pinMode(BUS_PIN, INPUT_PULLUP);
  busSerial.listen();
}

void sendBusCommand(uint8_t node, const char *command) {
  busSerial.stopListening();
  pinMode(BUS_PIN, OUTPUT);
  digitalWrite(BUS_PIN, HIGH);
  busSerial.print(node);
  busSerial.print(' ');
  busSerial.println(command);
  busSerial.flush();
  releaseBus();
}

bool responseMatchesCommand(uint8_t node, const char *command, const char *response) {
  if (strncmp_P(command, PSTR("PING"), 4) == 0) {
    char expected[16];
    snprintf_P(expected, sizeof(expected), PSTR("NODE %u PONG"), node);
    return strcmp(response, expected) == 0;
  }
  if (strncmp_P(command, PSTR("BLINK "), 6) == 0) {
    char expected[24];
    snprintf_P(expected, sizeof(expected), PSTR("NODE %u BLINK %s"), node, command + 6);
    return strcmp(response, expected) == 0;
  }
  if (strncmp_P(command, PSTR("LED "), 4) == 0) {
    char expected[24];
    snprintf_P(expected, sizeof(expected), PSTR("NODE %u LED %s"), node, command + 4);
    return strcmp(response, expected) == 0;
  }
  char prefix[12];
  snprintf_P(prefix, sizeof(prefix), PSTR("NODE %u "), node);
  return strncmp(response, prefix, strlen(prefix)) == 0;
}

bool readBusResponse(uint8_t node, const char *command, char *response, size_t responseSize) {
  size_t length = 0;
  const uint32_t deadline = millis() + RESPONSE_TIMEOUT_MS;
  while ((int32_t)(millis() - deadline) < 0) {
    while (busSerial.available()) {
      const char character = (char)busSerial.read();
      if (character == '\r') continue;
      if (character == '\n') {
        response[length] = '\0';
        if (responseMatchesCommand(node, command, response)) return true;
        length = 0;
        continue;
      }
      if (length + 1 >= responseSize) {
        length = 0;
        continue;
      }
      response[length++] = character;
    }
  }
  response[0] = '\0';
  return false;
}

bool nodeIsActive(uint8_t node) {
  return node >= FIRST_NODE && node <= LAST_NODE && (activeNodeMask & _BV(node)) != 0;
}

bool requestNode(uint8_t node, const char *command, char *response, size_t responseSize) {
  if (node < FIRST_NODE || node > LAST_NODE) return false;
  for (uint8_t attempt = 0; attempt < REQUEST_ATTEMPTS; ++attempt) {
    while (busSerial.available()) busSerial.read();
    sendBusCommand(node, command);
    if (readBusResponse(node, command, response, responseSize)) return true;
    if (attempt + 1 < REQUEST_ATTEMPTS) waitMilliseconds(RETRY_DELAY_MS);
  }
  return false;
}

void writeHostLine(const char *line) {
  while (*line) JICE_io::put(*line++);
  JICE_io::put('\r');
  JICE_io::put('\n');
  JICE_io::flush();
}

void writeHostLineFlash(PGM_P line) {
  char character;
  while ((character = pgm_read_byte(line++)) != '\0') JICE_io::put(character);
  JICE_io::put('\r');
  JICE_io::put('\n');
  JICE_io::flush();
}

bool parseNode(const char *text, uint8_t &node) {
  if (text == NULL || *text == '\0') return false;
  char *end = NULL;
  const long parsed = strtol(text, &end, 10);
  if (*end != '\0' || parsed < FIRST_NODE || parsed > LAST_NODE) return false;
  node = (uint8_t)parsed;
  return true;
}

void makeNodeError(uint8_t node, char *response, size_t responseSize) {
  snprintf_P(response, responseSize, PSTR("ERR NO RESPONSE FROM NODE %u"), node);
}

bool setNodesMode(bool communication) {
  char modeCommand[12] = "MODE COMM";
  if (!communication) strcpy(modeCommand, "MODE FLASH");
  char response[RESPONSE_SIZE];
  for (uint8_t node = FIRST_NODE; node <= LAST_NODE; ++node) {
    if (!nodeIsActive(node)) continue;
    if (!requestNode(node, modeCommand, response, sizeof(response))) {
      makeNodeError(node, response, sizeof(response));
      writeHostLine(response);
      return false;
    }
  }
  communicationMode = communication;
  EEPROM.update(EEPROM_MODE_ADDRESS, communication ? 0 : 1);
  EEPROM.update(EEPROM_MAGIC_ADDRESS, EEPROM_MAGIC);
  return true;
}

void writeSystemModeResponse() {
  char result[RESPONSE_SIZE];
  char nodes[32] = "";
  size_t nodesLength = 0;
  for (uint8_t node = FIRST_NODE; node <= LAST_NODE; ++node) {
    if (!nodeIsActive(node)) continue;
    nodesLength += snprintf_P(nodes + nodesLength, sizeof(nodes) - nodesLength, PSTR("%s%u"), nodesLength == 0 ? "" : ",", node);
  }
  if (nodesLength == 0) strcpy(nodes, "NONE");
  if (selectedNode == 0) {
    snprintf_P(result, sizeof(result), PSTR("OK MODE %s; NODES %s MODE %s; SELECT NONE"),
             communicationMode ? "COMM" : "FLASH",
             nodes,
             communicationMode ? "COMM" : "FLASH");
  } else {
    snprintf_P(result, sizeof(result), PSTR("OK MODE %s; NODES %s MODE %s; SELECT NODE %u"),
             communicationMode ? "COMM" : "FLASH",
             nodes,
             communicationMode ? "COMM" : "FLASH",
             selectedNode);
  }
  writeHostLine(result);
}

void handleCommand(char *line) {
  while (*line == '@') ++line;
  for (char *character = line; *character; ++character) {
    *character = (char)toupper((unsigned char)*character);
  }

  char *cursor = line;
  char *command = nextToken(cursor);
  if (command == NULL) {
    writeHostLineFlash(PSTR("ERR EMPTY COMMAND"));
    return;
  }

  if ((strcmp_P(command, PSTR("IDENTIFY")) == 0)) {
    if (nextToken(cursor) != NULL) {
      writeHostLineFlash(PSTR("ERR IDENTIFY TAKES NO ARGUMENTS"));
    } else {
      writeHostLineFlash(PSTR("OK EXTERNAL-HV BUILD 10"));
    }
    return;
  }

  if ((strcmp_P(command, PSTR("RECOVERY")) == 0)) {
    char *action = nextToken(cursor);
    char *tail = nextToken(cursor);
    if (action == NULL || tail != NULL) {
      writeHostLineFlash(PSTR("ERR RECOVERY USES ARM|DISARM"));
      return;
    }
    if ((strcmp_P(action, PSTR("STATUS")) == 0)) {
      char result[64];
      snprintf_P(result, sizeof(result), PSTR("OK RECOVERY STEP=%u ARMED=%u D2=%u D3=%u D7=%u"),
               (unsigned int)recoveryCommandStep,
               (unsigned int)SYS::externalHVIsArmed(),
               (unsigned int)digitalRead(DEFAULT_UPDI_SWITCH_PIN),
               (unsigned int)digitalRead(HV_SWITCH_PIN),
               (unsigned int)digitalRead(EXTRA_SWITCH_PIN_2));
      writeHostLine(result);
    } else if ((strcmp_P(action, PSTR("ARM")) == 0)) {
      recoveryCommandStep = 1;
      SYS::externalHVDisarm();
      recoveryCommandStep = 2;
      setTargetPower(true);
      recoveryCommandStep = 3;
      SYS::externalHVArm();
      recoveryCommandStep = 4;
      writeHostLineFlash(PSTR("OK RECOVERY ARMED D7=0"));
    } else if ((strcmp_P(action, PSTR("DISARM")) == 0)) {
      SYS::externalHVDisarm();
      setTargetPower(false);
      writeHostLineFlash(PSTR("OK RECOVERY DISARMED D7=1"));
    } else {
      writeHostLineFlash(PSTR("ERR RECOVERY USES ARM|DISARM"));
    }
    return;
  }

  if (command[0] == 'H' && command[1] == 'V' && command[2] == '\0') {
    SYS::externalHVDisarm();
    char *action = nextToken(cursor);
    char *tail = nextToken(cursor);
    if (action == NULL || tail != NULL) {
      writeHostLineFlash(PSTR("ERR HV USES ARM|DISARM"));
      return;
    }
    if (action[0] == 'A' && action[1] == 'R' && action[2] == 'M' &&
        action[3] == '\0') {
      SYS::externalHVArm();
      writeHostLineFlash(PSTR("OK HV ARMED FOR NEXT DEVICE DESCRIPTOR"));
    } else if (action[0] == 'D' && action[1] == 'I' && action[2] == 'S' &&
               action[3] == 'A' && action[4] == 'R' && action[5] == 'M' &&
               action[6] == '\0') {
      SYS::externalHVDisarm();
      writeHostLineFlash(PSTR("OK HV DISARMED"));
    } else {
      writeHostLineFlash(PSTR("ERR HV USES ARM|DISARM"));
    }
    return;
  }

  if ((strcmp_P(command, PSTR("POWER")) == 0)) {
    recoveryCommandStep = 10;
    SYS::externalHVDisarm();
    recoveryCommandStep = 11;
    char *action = nextToken(cursor);
    char *tail = nextToken(cursor);
    if (action == NULL || tail != NULL) {
      writeHostLineFlash(PSTR("ERR POWER USES ON|OFF|ARM|DISARM"));
      return;
    }
    if ((strcmp_P(action, PSTR("ARM")) == 0)) {
      SYS::externalHVArm();
      recoveryCommandStep = 12;
      writeHostLineFlash(PSTR("OK HV ARMED FOR NEXT DEVICE DESCRIPTOR"));
      return;
    }
    if ((strcmp_P(action, PSTR("DISARM")) == 0)) {
      SYS::externalHVDisarm();
      recoveryCommandStep = 13;
      writeHostLineFlash(PSTR("OK HV DISARMED"));
      return;
    }
    if (!(strcmp_P(action, PSTR("ON")) == 0) && !(strcmp_P(action, PSTR("OFF")) == 0)) {
      writeHostLineFlash(PSTR("ERR POWER USES ON|OFF|ARM|DISARM"));
      return;
    }
    const bool enabled = (strcmp_P(action, PSTR("ON")) == 0);
    recoveryCommandStep = 14;
    setTargetPower(enabled);
    recoveryCommandStep = 15;
    if (enabled) SYS::externalHVArm();
    recoveryCommandStep = 16;
    char result[48];
    snprintf_P(result, sizeof(result), PSTR("OK POWER %s D7=%u%s"),
             enabled ? "ON" : "OFF", digitalRead(EXTRA_SWITCH_PIN_2),
             enabled ? " HV=ARMED" : "");
    writeHostLine(result);
    return;
  }

  if (strcmp_P(command, PSTR("SENSE")) == 0) {
    char *senseText = nextToken(cursor);
    char *tail = nextToken(cursor);
    uint8_t sensePin = updiSensePin;
    if ((senseText != NULL && !parseSensePin(senseText, sensePin)) ||
        tail != NULL) {
      writeHostLineFlash(PSTR("ERR SENSE USES OPTIONAL A0..A5"));
      return;
    }
    pinMode(sensePin, INPUT);
    const uint16_t adc = readAnalogAverage(sensePin);
    const uint16_t millivolts =
        ((uint32_t)adc * SENSE_REFERENCE_MV + 511) / 1023;
    char result[64];
    snprintf_P(result, sizeof(result), PSTR("OK SENSE A%u=%u,%umV REF=%umV"),
             sensePin - A0, adc, millivolts, SENSE_REFERENCE_MV);
    writeHostLine(result);
    return;
  }

  if ((strcmp_P(command, PSTR("SWITCH")) == 0)) {
    char *selection = nextToken(cursor);
    char *controlText = nextToken(cursor);
    char *senseText = nextToken(cursor);
    char *tail = nextToken(cursor);
    if (selection == NULL) {
      SYS::externalHVDisarm();
      writeHostLineFlash(PSTR("ERR SWITCH REQUIRES UPDI|HV|OFF"));
      return;
    }
    const bool selectHv =
        selection[0] == 'H' && selection[1] == 'V' &&
        selection[2] == '\0';
    if (selectHv) {
      if (tail != NULL) {
        SYS::externalHVDisarm();
        writeHostLineFlash(PSTR("ERR SWITCH TOO MANY ARGUMENTS"));
        return;
      }
      if (controlText == NULL || senseText != NULL) {
        SYS::externalHVDisarm();
        writeHostLineFlash(PSTR("ERR SWITCH HV USES ARM|DISARM"));
        return;
      }
      const bool arm = controlText[0] == 'A' && controlText[1] == 'R' &&
                       controlText[2] == 'M' && controlText[3] == '\0';
      const bool disarm = controlText[0] == 'D' && controlText[1] == 'I' &&
                          controlText[2] == 'S' && controlText[3] == 'A' &&
                          controlText[4] == 'R' && controlText[5] == 'M' &&
                          controlText[6] == '\0';
      if (arm) {
        SYS::externalHVArm();
        writeHostLineFlash(PSTR("OK HV ARMED FOR NEXT DEVICE DESCRIPTOR"));
      } else if (disarm) {
        SYS::externalHVDisarm();
        writeHostLineFlash(PSTR("OK HV DISARMED"));
      } else {
        SYS::externalHVDisarm();
        writeHostLineFlash(PSTR("ERR SWITCH HV USES ARM|DISARM"));
      }
      return;
    }

    recoveryCommandStep = 17;
    SYS::externalHVDisarm();
    recoveryCommandStep = 18;
    if (tail != NULL) {
      writeHostLineFlash(PSTR("ERR SWITCH TOO MANY ARGUMENTS"));
      return;
    }
    const bool selectUpdi =
        selection[0] == 'U' && selection[1] == 'P' &&
        selection[2] == 'D' && selection[3] == 'I' &&
        selection[4] == '\0';
    const bool selectPower =
        selection[0] == 'P' && selection[1] == 'O' &&
        selection[2] == 'W' && selection[3] == 'E' &&
        selection[4] == 'R' && selection[5] == '\0';
    const bool selectOff =
        selection[0] == 'O' && selection[1] == 'F' &&
        selection[2] == 'F' && selection[3] == '\0';
    if (selectPower) {
      if (controlText == NULL || senseText != NULL) {
        writeHostLineFlash(PSTR("ERR SWITCH POWER USES ON|OFF"));
        return;
      }
      const bool turnOn = controlText[0] == 'O' && controlText[1] == 'N' &&
                          controlText[2] == '\0';
      const bool turnOff = controlText[0] == 'O' && controlText[1] == 'F' &&
                           controlText[2] == 'F' && controlText[3] == '\0';
      if (!turnOn && !turnOff) {
        writeHostLineFlash(PSTR("ERR SWITCH POWER USES ON|OFF"));
        return;
      }
      recoveryCommandStep = 20;
      setTargetPower(turnOn);
      recoveryCommandStep = 21;
      if (turnOn) SYS::externalHVArm();
      recoveryCommandStep = 22;
      char result[48];
      snprintf_P(result, sizeof(result), PSTR("OK POWER %s D7=%u%s"),
               turnOn ? "ON" : "OFF", digitalRead(EXTRA_SWITCH_PIN_2),
               turnOn ? " HV=ARMED" : "");
      writeHostLine(result);
      return;
    } else if (selectUpdi) {
      uint8_t controlPin = updiSwitchPin;
      uint8_t sensePin = updiSensePin;
      if ((controlText != NULL &&
           !parseSwitchPin(controlText, controlPin)) ||
          (senseText != NULL && !parseSensePin(senseText, sensePin))) {
        writeHostLineFlash(PSTR("ERR SWITCH USES UPDI [D2|D4] [A0..A5]"));
        return;
      }
      selectUpdiSwitch(controlPin, sensePin);
    } else if (selectOff) {
      if (controlText != NULL || senseText != NULL) {
        writeHostLineFlash(PSTR("ERR SWITCH OFF TAKES NO ARGUMENTS"));
        return;
      }
      disableAnalogSwitches();
      selectedAnalogSwitch = SWITCH_OFF;
    } else {
      writeHostLineFlash(PSTR("ERR SWITCH USES UPDI [D2|D4] [A0..A5]|HV|OFF"));
      return;
    }
    pinMode(updiSensePin, INPUT);
    const uint16_t adc = readAnalogAverage(updiSensePin);
    const uint16_t millivolts =
        ((uint32_t)adc * SENSE_REFERENCE_MV + 511) / 1023;
    char result[64];
    snprintf_P(result, sizeof(result), PSTR("OK SWITCH %s D%u=%u A%u=%u,%umV"),
             selectedAnalogSwitch == SWITCH_UPDI ? "UPDI" : "OFF",
             updiSwitchPin, digitalRead(updiSwitchPin),
             updiSensePin - A0, adc, millivolts);
    writeHostLine(result);
    return;
  }

  if (strcmp_P(command, PSTR("UPDI")) == 0) {
    char *action = nextToken(cursor);
    char *nodeText = nextToken(cursor);
    uint8_t node;
    if (action == NULL || nodeText == NULL || nextToken(cursor) != NULL ||
        (strcmp_P(action, PSTR("ENABLE")) != 0 && strcmp_P(action, PSTR("DISABLE")) != 0) ||
        !parseNode(nodeText, node)) {
      writeHostLineFlash(PSTR("ERR UPDI USES ENABLE|DISABLE NODE 1 THROUGH 7"));
      return;
    }
    char nodeCommand[16];
    snprintf_P(nodeCommand, sizeof(nodeCommand), PSTR("UPDI %s"), action);
    char response[RESPONSE_SIZE];
    if (!requestNode(node, nodeCommand, response, sizeof(response))) {
      makeNodeError(node, response, sizeof(response));
    }
    writeHostLine(response);
    return;
  }

  if (strcmp_P(command, PSTR("MODE")) == 0) {
    char *mode = nextToken(cursor);
    if (mode == NULL || nextToken(cursor) != NULL) {
      writeHostLineFlash(PSTR("ERR FORMAT"));
      return;
    }
    if (strcmp_P(mode, PSTR("COMM")) == 0) {
      if (setNodesMode(true)) writeSystemModeResponse();
      return;
    }
    if (strcmp_P(mode, PSTR("FLASH")) == 0) {
      if (setNodesMode(false)) writeSystemModeResponse();
      return;
    }
    writeHostLineFlash(PSTR("ERR MODE USE COMM OR FLASH"));
    return;
  }

  if (strcmp_P(command, PSTR("RESTORE")) == 0) {
    if (nextToken(cursor) != NULL) {
      writeHostLineFlash(PSTR("ERR FORMAT"));
      return;
    }
    if (!setNodesMode(communicationMode)) return;
    char response[RESPONSE_SIZE];
    char selectCommand[12];
    snprintf_P(selectCommand, sizeof(selectCommand), PSTR("SELECT %u"), selectedNode);
    for (uint8_t node = FIRST_NODE; node <= LAST_NODE; ++node) {
      if (!nodeIsActive(node)) continue;
      if (!requestNode(node, selectCommand, response, sizeof(response))) {
        makeNodeError(node, response, sizeof(response));
        writeHostLine(response);
        return;
      }
    }
    writeSystemModeResponse();
    return;
  }

  if (strcmp_P(command, PSTR("DISCOVER")) == 0) {
    if (nextToken(cursor) != NULL) {
      writeHostLineFlash(PSTR("ERR FORMAT"));
      return;
    }
    char response[RESPONSE_SIZE];
    activeNodeMask = 0;
    char active[32] = "OK NODES";
    size_t activeLength = strlen(active);
    for (uint8_t node = FIRST_NODE; node <= LAST_NODE; ++node) {
      if (requestNode(node, "PING", response, sizeof(response))) {
        activeNodeMask |= _BV(node);
        activeLength += snprintf_P(active + activeLength, sizeof(active) - activeLength, PSTR("%s%u"), activeLength == 8 ? " " : ",", node);
      }
    }
    if (activeNodeMask == 0) strcpy(active, "OK NODES NONE");
    writeHostLine(active);
    return;
  }

  if (strcmp_P(command, PSTR("SELECT")) == 0) {
    uint8_t selected;
    char *nodeText = nextToken(cursor);
    if (!parseNode(nodeText, selected) || nextToken(cursor) != NULL) {
      writeHostLineFlash(PSTR("ERR SELECT USES NODE 1 THROUGH 7"));
      return;
    }
    char response[RESPONSE_SIZE];
    if (selected == 3 && !nodeIsActive(3)) {
      if (!requestNode(3, "PING", response, sizeof(response))) {
        writeHostLineFlash(PSTR("ERR NODE 3 NOT DETECTED"));
        return;
      }
      activeNodeMask |= _BV(3);
    }
    char selectCommand[12];
    snprintf_P(selectCommand, sizeof(selectCommand), PSTR("SELECT %u"), selected);
    for (uint8_t node = FIRST_NODE; node <= LAST_NODE; ++node) {
      if (!nodeIsActive(node)) continue;
      if (!requestNode(node, selectCommand, response, sizeof(response))) {
        makeNodeError(node, response, sizeof(response));
        writeHostLine(response);
        return;
      }
    }
    selectedNode = selected;
    EEPROM.update(EEPROM_SELECTED_ADDRESS, selectedNode);
    EEPROM.update(EEPROM_MAGIC_ADDRESS, EEPROM_MAGIC);
    char result[RESPONSE_SIZE];
    snprintf_P(result, sizeof(result), PSTR("OK SELECT NODE %u; SYSTEM MODE %s"),
             selected, communicationMode ? "COMM" : "FLASH");
    writeHostLine(result);
    return;
  }

  uint8_t node;
  char *nodeText = nextToken(cursor);
  if (!parseNode(nodeText, node)) {
    char result[64];
    snprintf_P(result, sizeof(result), PSTR("ERR BUILD10 NODE USES 1 THROUGH 7 CMD=%.12s ARG=%.12s"),
             command, nodeText == NULL ? "NONE" : nodeText);
    writeHostLine(result);
    return;
  }

  char forwardedCommand[48];
  if (strcmp_P(command, PSTR("PING")) == 0 || strcmp_P(command, PSTR("STATUS")) == 0 ||
      strcmp_P(command, PSTR("VERSION")) == 0 || strcmp_P(command, PSTR("STOP")) == 0 ||
      strcmp_P(command, PSTR("READ_ENCODER")) == 0 || strcmp_P(command, PSTR("RESET_ENCODER")) == 0 ||
      strcmp_P(command, PSTR("ANGLE")) == 0 ||
      strcmp_P(command, PSTR("MOTION_STATUS")) == 0) {
    if (nextToken(cursor) != NULL) {
      writeHostLineFlash(PSTR("ERR FORMAT"));
      return;
    }
    strcpy(forwardedCommand, command);
  } else if (strcmp_P(command, PSTR("LED")) == 0) {
    char *state = nextToken(cursor);
    char *tail = nextToken(cursor);
    if (state != NULL && tail == NULL && (strcmp_P(state, PSTR("ON")) == 0 || strcmp_P(state, PSTR("OFF")) == 0)) {
      snprintf_P(forwardedCommand, sizeof(forwardedCommand), PSTR("LED %s"), state);
    } else {
      writeHostLineFlash(PSTR("ERR LED USES ON|OFF"));
      return;
    }
  } else if (strcmp_P(command, PSTR("BLINK")) == 0) {
    char *interval = nextToken(cursor);
    char *tail = nextToken(cursor);
    char *end = NULL;
    const long blinkMs = interval == NULL ? -1 : strtol(interval, &end, 10);
    if (interval == NULL || *end != '\0' || blinkMs < 50 || blinkMs > 60000 || tail != NULL) {
      writeHostLineFlash(PSTR("ERR BLINK USES 50..60000 MS"));
      return;
    }
    snprintf_P(forwardedCommand, sizeof(forwardedCommand), PSTR("BLINK %s"), interval);
  } else if (strcmp_P(command, PSTR("MOVE")) == 0) {
    char *direction = nextToken(cursor);
    char *distance = nextToken(cursor);
    char *tail = nextToken(cursor);
    char *end = NULL;
    const long counts = distance == NULL ? -1 : strtol(distance, &end, 10);
    if (direction == NULL ||
        (strcmp_P(direction, PSTR("FORWARD")) != 0 && strcmp_P(direction, PSTR("REVERSE")) != 0) ||
        distance == NULL || *end != '\0' || counts < 1 || counts > 512 || tail != NULL) {
      writeHostLineFlash(PSTR("ERR MOVE USES FORWARD|REVERSE 1..512 COUNTS"));
      return;
    }
    snprintf_P(forwardedCommand, sizeof(forwardedCommand), PSTR("MOVE %s %ld"),
             direction, counts);
  } else if (strcmp_P(command, PSTR("VALVE")) == 0 || strcmp_P(command, PSTR("MOTOR")) == 0) {
    char *argument = nextToken(cursor);
    char *extra = nextToken(cursor);
    bool validValve = strcmp_P(command, PSTR("VALVE")) == 0 && argument != NULL &&
                      (strcmp_P(argument, PSTR("ON")) == 0 || strcmp_P(argument, PSTR("OFF")) == 0) && extra == NULL;
    bool validMotorOff = strcmp_P(command, PSTR("MOTOR")) == 0 && argument != NULL &&
                         strcmp_P(argument, PSTR("OFF")) == 0 && extra == NULL;
    bool validMotorRun = false;
    if (strcmp_P(command, PSTR("MOTOR")) == 0 && argument != NULL &&
        (strcmp_P(argument, PSTR("FORWARD")) == 0 || strcmp_P(argument, PSTR("REVERSE")) == 0)) {
      char *duration = extra;
      char *tail = duration == NULL ? NULL : nextToken(cursor);
      char *end = NULL;
      const long ms = duration == NULL ? -1 : strtol(duration, &end, 10);
      validMotorRun = duration != NULL && *end == '\0' && ms >= 1 && ms <= 60000 && tail == NULL;
    }
    if (!validValve && !validMotorOff && !validMotorRun) {
      writeHostLineFlash(PSTR("ERR USE VALVE <ON|OFF> OR MOTOR <OFF|FORWARD|REVERSE> [1..60000 MS]"));
      return;
    }
    if (validMotorRun) {
      snprintf_P(forwardedCommand, sizeof(forwardedCommand), PSTR("%s %s %s"), command, argument,
               extra);
    } else {
      snprintf_P(forwardedCommand, sizeof(forwardedCommand), PSTR("%s %s"), command, argument);
    }
  } else {
    writeHostLineFlash(PSTR("ERR COMMAND"));
    return;
  }

  char response[RESPONSE_SIZE];
  if (!requestNode(node, forwardedCommand, response, sizeof(response))) {
    makeNodeError(node, response, sizeof(response));
  }
  writeHostLine(response);
}
}

namespace ControlBus {
void init() {
  // This firmware's custom main bypasses Arduino core init(), which enables ADC.
  analogReference(DEFAULT);
  ADCSRA = _BV(ADEN) | _BV(ADPS2) | _BV(ADPS1) | _BV(ADPS0);

  writeAnalogSwitch(DEFAULT_UPDI_SWITCH_PIN, false);
  writeAnalogSwitch(HV_SWITCH_PIN, false);
  writeAnalogSwitch(EXTRA_SWITCH_PIN_1, false);
#ifdef EXTERNAL_POWER_ON_DEFAULT
  writeAnalogSwitch(EXTRA_SWITCH_PIN_2, true);
#else
  writeAnalogSwitch(EXTRA_SWITCH_PIN_2, false);
#endif
  pinMode(DEFAULT_UPDI_SWITCH_PIN, OUTPUT);
  pinMode(HV_SWITCH_PIN, OUTPUT);
  pinMode(EXTRA_SWITCH_PIN_1, OUTPUT);
  pinMode(EXTRA_SWITCH_PIN_2, OUTPUT);
  updiSwitchPin = DEFAULT_UPDI_SWITCH_PIN;
  updiSensePin = DEFAULT_UPDI_SENSE_PIN;
  selectedAnalogSwitch = SWITCH_OFF;

  if (EEPROM.read(EEPROM_MAGIC_ADDRESS) == EEPROM_MAGIC) {
    const uint8_t storedMode = EEPROM.read(EEPROM_MODE_ADDRESS);
    const uint8_t storedSelection = EEPROM.read(EEPROM_SELECTED_ADDRESS);
    if (storedMode <= 1 && storedSelection <= LAST_NODE) {
      communicationMode = storedMode == 0;
      selectedNode = storedSelection;
    } else {
      communicationMode = true;
      selectedNode = 0;
    }
  } else {
    communicationMode = true;
    selectedNode = 0;
    EEPROM.update(EEPROM_MODE_ADDRESS, 0);
    EEPROM.update(EEPROM_SELECTED_ADDRESS, 0);
    EEPROM.update(EEPROM_MAGIC_ADDRESS, EEPROM_MAGIC);
  }
  const uint8_t storedDescriptorStage = EEPROM.read(EEPROM_DESCRIPTOR_STAGE_ADDRESS);
  if (storedDescriptorStage == 4) {
    setRecoveryDescriptorStage(11);
    EEPROM.update(EEPROM_DESCRIPTOR_STAGE_ADDRESS, 11);
  } else {
    setRecoveryDescriptorStage(storedDescriptorStage <= 11 ? storedDescriptorStage : 0);
  }
  recoveryDescriptorCalculatedCrc =
      EEPROM.read(EEPROM_DESCRIPTOR_CRC_ADDRESS) |
      (static_cast<uint16_t>(EEPROM.read(EEPROM_DESCRIPTOR_CRC_ADDRESS + 1)) << 8);
  recoveryDescriptorReceivedCrc =
      EEPROM.read(EEPROM_DESCRIPTOR_CRC_ADDRESS + 2) |
      (static_cast<uint16_t>(EEPROM.read(EEPROM_DESCRIPTOR_CRC_ADDRESS + 3)) << 8);
  busSerial.begin(BUS_BAUD);
  releaseBus();
}

void handleHostCommand() {
  const BusRuntimeState runtimeState = beginBusRuntime();
  char line[48];
  size_t length = 0;
  bool overflow = false;
  const uint32_t deadline = millis() + 250;
  while ((int32_t)(millis() - deadline) < 0) {
    const char character = (char)JICE_io::get();
    if (character == '\n') break;
    if (character == '\r') continue;
    if (length + 1 < sizeof(line)) {
      line[length++] = character;
    } else {
      overflow = true;
    }
  }
  line[length] = '\0';
  if (overflow || length == 0) {
    writeHostLineFlash(PSTR("ERR COMMAND TOO LONG OR INCOMPLETE"));
  } else {
    for (char *character = line; *character; ++character) {
      *character = (char)toupper((unsigned char)*character);
    }
    if ((strcmp_P(line, PSTR("IDENTIFY")) == 0)) {
      writeHostLineFlash(PSTR("OK EXTERNAL-HV RAW IDENTIFY"));
#if defined(EXTERNAL_UPDI_VREF_SENSE) && EXTERNAL_DATA_ACTIVE_HIGH
    } else if (strcmp_P(line, PSTR("VOLTAGE_HW")) == 0) {
      writeHostLineFlash(PSTR("OK VOLTAGE D2_ACTIVE_HIGH=1"));
#endif
#ifdef EXTERNAL_UPDI_A6_SENSE
#ifdef EXTERNAL_UPDI_VREF_SENSE
    } else if (strcmp_P(line, PSTR("A6_VREF")) == 0) {
      uint16_t bandgap;
      if (!readBandgapAdc(bandgap)) {
        writeHostLineFlash(PSTR("ERR BANDGAP ADC UNAVAILABLE"));
      } else {
        analogRead(A6);
        const uint16_t adc = readAnalogAverage(A6);
        char result[48];
        snprintf_P(result, sizeof(result), PSTR("OK A6 ADC=%u VBG=%u"),
                   (unsigned int)adc, (unsigned int)bandgap);
        writeHostLine(result);
      }
#endif
    } else if (strcmp_P(line, PSTR("A6_READ")) == 0) {
      analogRead(A6);
      const uint16_t adc = readAnalogAverage(A6);
      char result[48];
      snprintf_P(result, sizeof(result), PSTR("OK A6 ADC=%u"), (unsigned int)adc);
      writeHostLine(result);
#endif
#ifdef EXTERNAL_UPDI_A7_SENSE
#ifdef EXTERNAL_UPDI_VREF_SENSE
    } else if (strcmp_P(line, PSTR("A7_VREF")) == 0) {
      uint16_t bandgap;
      if (!readBandgapAdc(bandgap)) {
        writeHostLineFlash(PSTR("ERR BANDGAP ADC UNAVAILABLE"));
      } else {
        analogRead(A7);
        const uint16_t adc = readAnalogAverage(A7);
        char result[48];
        snprintf_P(result, sizeof(result), PSTR("OK A7 ADC=%u VBG=%u"),
                   (unsigned int)adc, (unsigned int)bandgap);
        writeHostLine(result);
      }
    } else if (strcmp_P(line, PSTR("A7_HV_VREF")) == 0) {
      uint16_t powerOff, beforeHv, duringHv, afterHv, afterRelease, bandgap;
      if (!SYS::externalHVA7Pulse(powerOff, beforeHv, duringHv, afterHv, afterRelease)) {
        writeHostLineFlash(PSTR("ERR A7 ADC UNAVAILABLE OR INCOMPLETE"));
      } else if (!readBandgapAdc(bandgap)) {
        writeHostLineFlash(PSTR("ERR BANDGAP ADC UNAVAILABLE AFTER PULSE"));
      } else {
        char result[96];
        snprintf_P(result, sizeof(result),
                   PSTR("OK A7 OFF=%u PRE=%u HV=%u EARLY=%u POST=%u VBG=%u"),
                   (unsigned int)powerOff, (unsigned int)beforeHv,
                   (unsigned int)duringHv, (unsigned int)afterRelease,
                   (unsigned int)afterHv, (unsigned int)bandgap);
        writeHostLine(result);
      }
#endif
    } else if (strcmp_P(line, PSTR("A7_READ")) == 0) {
      analogRead(A7);
      const uint16_t adc = readAnalogAverage(A7);
      char result[48];
      snprintf_P(result, sizeof(result), PSTR("OK A7 ADC=%u"), (unsigned int)adc);
      writeHostLine(result);
    } else if (strcmp_P(line, PSTR("A7_HV_PULSE")) == 0) {
      uint16_t powerOff, beforeHv, duringHv, afterHv;
#ifdef EXTERNAL_UPDI_A7_RELEASE
      uint16_t afterRelease;
      if (!SYS::externalHVA7Pulse(powerOff, beforeHv, duringHv, afterHv, afterRelease)) {
#else
      if (!SYS::externalHVA7Pulse(powerOff, beforeHv, duringHv, afterHv)) {
#endif
        writeHostLineFlash(PSTR("ERR A7 ADC UNAVAILABLE OR INCOMPLETE"));
      } else {
        char result[80];
#ifdef EXTERNAL_UPDI_A7_RELEASE
        snprintf_P(result, sizeof(result), PSTR("OK A7 OFF=%u PRE=%u HV=%u EARLY=%u POST=%u"),
                   (unsigned int)powerOff, (unsigned int)beforeHv,
                   (unsigned int)duringHv, (unsigned int)afterRelease,
                   (unsigned int)afterHv);
#else
        snprintf_P(result, sizeof(result), PSTR("OK A7 OFF=%u PRE=%u HV=%u POST=%u"),
                   (unsigned int)powerOff, (unsigned int)beforeHv,
                   (unsigned int)duringHv, (unsigned int)afterHv);
#endif
        writeHostLine(result);
      }
#endif
    } else if ((strcmp_P(line, PSTR("RECOVERY_STATUS")) == 0)) {
      char result[48];
      snprintf_P(result, sizeof(result), PSTR("OK D2=%u D3=%u D7=%u HV=%u STEP=%u"),
               (unsigned int)digitalRead(DEFAULT_UPDI_SWITCH_PIN),
               (unsigned int)digitalRead(HV_SWITCH_PIN),
               (unsigned int)digitalRead(EXTRA_SWITCH_PIN_2),
               (unsigned int)SYS::externalHVIsArmed(),
               (unsigned int)ControlBus::recoveryDescriptorStage());
      writeHostLine(result);
    } else if (strcmp_P(line, PSTR("UPDI_TEST_IDLE")) == 0 ||
               strcmp_P(line, PSTR("UPDI_TEST_LOW")) == 0 ||
               strcmp_P(line, PSTR("UPDI_TEST_HV")) == 0 ||
               strcmp_P(line, PSTR("UPDI_TEST_OFF")) == 0) {
      const bool idle = strcmp_P(line, PSTR("UPDI_TEST_IDLE")) == 0;
      const bool low = strcmp_P(line, PSTR("UPDI_TEST_LOW")) == 0;
      const bool hv = strcmp_P(line, PSTR("UPDI_TEST_HV")) == 0;
      SYS::externalHVEnterManual();
      disableSignalSwitches();
      pinMode(UPDI_DATA_PIN, INPUT);
      waitMilliseconds(2);
      if (idle || low) {
        digitalWrite(UPDI_DATA_PIN, idle ? HIGH : LOW);
        pinMode(UPDI_DATA_PIN, OUTPUT);
        writeAnalogSwitch(DEFAULT_UPDI_SWITCH_PIN, true);
        selectedAnalogSwitch = SWITCH_UPDI;
#if EXTERNAL_DATA_ACTIVE_HIGH
        writeHostLineFlash(idle
            ? PSTR("OK TEST IDLE D6=1 D2=1 D3=0")
            : PSTR("OK TEST LOW D6=0 D2=1 D3=0"));
#else
        writeHostLineFlash(idle
            ? PSTR("OK TEST IDLE D6=1 D2=0 D3=0")
            : PSTR("OK TEST LOW D6=0 D2=0 D3=0"));
#endif
      } else if (hv) {
        SYS::externalHVManualOutput(true);
#if EXTERNAL_DATA_ACTIVE_HIGH
        writeHostLineFlash(PSTR("OK TEST HV D6=Z D2=0 D3=1"));
#else
        writeHostLineFlash(PSTR("OK TEST HV D6=Z D2=1 D3=1"));
#endif
      } else {
#if EXTERNAL_DATA_ACTIVE_HIGH
        writeHostLineFlash(PSTR("OK TEST OFF D6=Z D2=0 D3=0"));
#else
        writeHostLineFlash(PSTR("OK TEST OFF D6=Z D2=1 D3=0"));
#endif
      }
    } else if (line[0] == 'D' &&
               (line[1] == '2' || line[1] == '3' || line[1] == '7') &&
               line[2] == '_' &&
               (strcmp_P(line + 3, PSTR("ON")) == 0 ||
                strcmp_P(line + 3, PSTR("OFF")) == 0)) {
      const uint8_t pin = line[1] - '0';
      const bool enabled = strcmp_P(line + 3, PSTR("ON")) == 0;
      SYS::externalHVEnterManual();
      if (pin == HV_SWITCH_PIN) {
        SYS::externalHVManualOutput(enabled);
      } else {
        writeAnalogSwitch(pin, enabled);
        if (pin == DEFAULT_UPDI_SWITCH_PIN) {
          selectedAnalogSwitch = enabled ? SWITCH_UPDI : SWITCH_OFF;
        }
      }
      char result[24];
      snprintf_P(result, sizeof(result), PSTR("OK D%u=%u"), pin,
                 (unsigned int)digitalRead(pin));
      writeHostLine(result);
    } else if ((strcmp_P(line, PSTR("HV_RECOVER")) == 0)) {
      SYS::externalHVDisarm();
      writeHostLineFlash(PSTR("ERR HV_RECOVER USE HV_ARM"));
#ifdef EXTERNAL_HV_CHIP_ERASE
    } else if ((strcmp_P(line, PSTR("HV_ERASE_CONFIRM")) == 0)
#ifdef EXTERNAL_HV_FORCE_ERASE
               || (strcmp_P(line, PSTR("HV_FORCE_ERASE_CONFIRM")) == 0)
#endif
    ) {
#ifdef EXTERNAL_HV_FORCE_ERASE
      const HvChipErase::Result result =
          strcmp_P(line, PSTR("HV_FORCE_ERASE_CONFIRM")) == 0
              ? SYS::externalHVForceErase() : SYS::externalHVErase();
#else
      const HvChipErase::Result result = SYS::externalHVErase();
#endif
      if (result == HvChipErase::Complete) {
        writeHostLineFlash(PSTR("OK ERASE SEQUENCE ACKNOWLEDGED; VERIFY TARGET"));
      } else {
        SYS::externalHVEnterManual();
#ifdef EXTERNAL_POWER_ON_DEFAULT
        disableSignalSwitches();
#else
        setTargetPower(false);
#endif
        switch (result) {
          case HvChipErase::KeyNoResponse:
            writeHostLineFlash(PSTR("ERR ERASE KEY NO RESPONSE; OUTCOME UNKNOWN"));
            break;
          case HvChipErase::KeyRejected:
            writeHostLineFlash(PSTR("ERR ERASE KEY NOT ACCEPTED; OUTCOME UNKNOWN"));
            break;
          case HvChipErase::StatusNoResponse:
            writeHostLineFlash(PSTR("ERR ERASE STATUS NO RESPONSE; OUTCOME UNKNOWN"));
            break;
          default:
            writeHostLineFlash(PSTR("ERR ERASE STATUS TIMEOUT; OUTCOME UNKNOWN"));
        }
      }
#endif
    } else if ((strcmp_P(line, PSTR("HV_ARM")) == 0) ||
               (strcmp_P(line, PSTR("SWITCH_HV_ARM")) == 0)) {
      setRecoveryDescriptorStage(0);
      setRecoveryDescriptorCrc(0, 0);
      persistRecoveryDescriptorDiagnostics();
      SYS::externalHVArm();
      recoveryCommandStep = 26;
      writeHostLineFlash(PSTR("OK HV ARMED FOR NEXT DEVICE DESCRIPTOR"));
    } else if ((strcmp_P(line, PSTR("RECOVERY_ARM")) == 0) ||
               (strcmp_P(line, PSTR("POWER_ON")) == 0) ||
               (strcmp_P(line, PSTR("SWITCH_POWER_ON")) == 0)) {
      setRecoveryDescriptorStage(0);
      setRecoveryDescriptorCrc(0, 0);
      persistRecoveryDescriptorDiagnostics();
      SYS::externalHVDisarm();
      setTargetPower(true);
      SYS::externalHVArm();
      recoveryCommandStep = 22;
      writeHostLineFlash(PSTR("OK POWER ON D7=0 HV=ARMED"));
    } else if ((strcmp_P(line, PSTR("POWER_ON_NO_HV")) == 0)) {
      setRecoveryDescriptorStage(0);
      setRecoveryDescriptorCrc(0, 0);
      persistRecoveryDescriptorDiagnostics();
      SYS::externalHVDisarm();
      setTargetPower(true);
      recoveryCommandStep = 24;
      writeHostLineFlash(PSTR("OK POWER ON D7=0 HV=DISARMED"));
    } else if ((strcmp_P(line, PSTR("UPDI_CONNECT")) == 0)) {
      SYS::externalHVDisarm();
      selectUpdiSwitch(DEFAULT_UPDI_SWITCH_PIN, DEFAULT_UPDI_SENSE_PIN);
      recoveryCommandStep = 25;
#if EXTERNAL_DATA_ACTIVE_HIGH
      writeHostLineFlash(PSTR("OK UPDI CONNECTED D2=1 HV=DISARMED"));
#else
      writeHostLineFlash(PSTR("OK UPDI CONNECTED D2=0 HV=DISARMED"));
#endif
    } else if ((strcmp_P(line, PSTR("RECOVERY_DISARM")) == 0) ||
               (strcmp_P(line, PSTR("POWER_OFF")) == 0) ||
               (strcmp_P(line, PSTR("SWITCH_POWER_OFF")) == 0)) {
      setRecoveryDescriptorStage(0);
      setRecoveryDescriptorCrc(0, 0);
      persistRecoveryDescriptorDiagnostics();
      SYS::externalHVDisarm();
      setTargetPower(false);
      recoveryCommandStep = 23;
      writeHostLineFlash(PSTR("OK POWER OFF D7=1"));
    } else if ((strcmp_P(line, PSTR("HV_DISARM")) == 0) ||
               (strcmp_P(line, PSTR("SWITCH_HV_DISARM")) == 0)) {
      SYS::externalHVDisarm();
      writeHostLineFlash(PSTR("OK HV DISARMED"));
    } else {
      handleCommand(line);
    }
  }
  endBusRuntime(runtimeState);
}

void setRecoveryDescriptorStage(uint8_t stage) {
  recoveryDescriptorStep = stage;
}

uint8_t recoveryDescriptorStage() {
  return recoveryDescriptorStep;
}

void setRecoveryDescriptorCrc(uint16_t calculated, uint16_t received) {
  recoveryDescriptorCalculatedCrc = calculated;
  recoveryDescriptorReceivedCrc = received;
}

void persistRecoveryDescriptorCommand(uint8_t command, bool dispatch) {
  const uint8_t address = dispatch
      ? EEPROM_DESCRIPTOR_DISPATCH_COMMAND_ADDRESS
      : EEPROM_DESCRIPTOR_RECEIVE_COMMAND_ADDRESS;
  EEPROM.update(address, command);
}

void persistRecoveryDescriptorDiagnostics() {
  EEPROM.update(EEPROM_DESCRIPTOR_STAGE_ADDRESS, recoveryDescriptorStep);
  EEPROM.update(EEPROM_DESCRIPTOR_CRC_ADDRESS, recoveryDescriptorCalculatedCrc);
  EEPROM.update(EEPROM_DESCRIPTOR_CRC_ADDRESS + 1, recoveryDescriptorCalculatedCrc >> 8);
  EEPROM.update(EEPROM_DESCRIPTOR_CRC_ADDRESS + 2, recoveryDescriptorReceivedCrc);
  EEPROM.update(EEPROM_DESCRIPTOR_CRC_ADDRESS + 3, recoveryDescriptorReceivedCrc >> 8);
  EEPROM.update(EEPROM_DESCRIPTOR_RECEIVE_COMMAND_ADDRESS, 0xFF);
  EEPROM.update(EEPROM_DESCRIPTOR_DISPATCH_COMMAND_ADDRESS, 0xFF);
}

void persistRecoveryDescriptorStage() {
  EEPROM.update(EEPROM_DESCRIPTOR_STAGE_ADDRESS, recoveryDescriptorStep);
}
}
