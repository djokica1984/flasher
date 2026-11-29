#include "control_bus.h"

#include <Arduino.h>
#include <EEPROM.h>
#include <SoftwareSerial.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "JICE_io.h"

namespace {
const uint8_t BUS_PIN = 5;
const uint8_t FIRST_NODE = 1;
const uint8_t LAST_NODE = 7;
const uint8_t ALL_NODES_MASK =
    (_BV(1) | _BV(2) | _BV(3) | _BV(4) | _BV(5) | _BV(6) | _BV(7));
uint8_t activeNodeMask = ALL_NODES_MASK;
const uint16_t BUS_BAUD = 2400;
const uint16_t RESPONSE_TIMEOUT_MS = 700;
const uint8_t REQUEST_ATTEMPTS = 3;
const uint8_t RETRY_DELAY_MS = 20;
const uint8_t RESPONSE_SIZE = 128;
const uint8_t EEPROM_MODE_ADDRESS = 0;
const uint8_t EEPROM_SELECTED_ADDRESS = 1;
const uint8_t EEPROM_MAGIC_ADDRESS = 2;
const uint8_t EEPROM_MAGIC = 0xA7;

SoftwareSerial busSerial(BUS_PIN, BUS_PIN);
bool communicationMode = true;
uint8_t selectedNode = 0;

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
  while (*response == '@') ++response;
  char prefix[12];
  snprintf(prefix, sizeof(prefix), "NODE %u ", node);
  const size_t prefixLength = strlen(prefix);
  if (strncmp(response, prefix, prefixLength) != 0) return false;
  const char *payload = response + prefixLength;
  if (strncmp(payload, "ERR ", 4) == 0) return true;
  if (strcmp(command, "PING") == 0) return strcmp(payload, "PONG") == 0;
  if (strcmp(command, "VDD") == 0) return strncmp(payload, "VDD ", 4) == 0;
  if (strcmp(command, "STATUS") == 0) return strncmp(payload, "STATUS MOTOR ", 13) == 0;
  if (strcmp(command, "VERSION") == 0) return strncmp(payload, "VERSION ", 8) == 0;
  if (strcmp(command, "STOP") == 0) {
    return strcmp(payload, "STOPPED VALVE OFF MOTOR OFF") == 0;
  }
  if (strcmp(command, "READ_ENCODER") == 0 ||
      strcmp(command, "RESET_ENCODER") == 0) {
    return strncmp(payload, "ENCODER ", 8) == 0;
  }
  if (strcmp(command, "ANGLE") == 0) return strncmp(payload, "ANGLE ", 6) == 0;
  if (strcmp(command, "MOTION_STATUS") == 0) {
    return strncmp(payload, "MOTION_STATUS ", 14) == 0;
  }
  if (strncmp(command, "MODE ", 5) == 0) return strcmp(payload, command) == 0;
  if (strncmp(command, "SELECT ", 7) == 0) {
    return strcmp(payload, "SELECTED") == 0 || strcmp(payload, "NOT SELECTED") == 0;
  }
  if (strcmp(command, "UPDI ENABLE") == 0) {
    return strcmp(payload, "UPDI ENABLED") == 0;
  }
  if (strcmp(command, "UPDI DISABLE") == 0) {
    return strcmp(payload, "UPDI DISABLED") == 0;
  }
  if (strncmp(command, "BLINK ", 6) == 0 ||
      strncmp(command, "LED ", 4) == 0 ||
      strncmp(command, "VALVE ", 6) == 0) {
    return strcmp(payload, command) == 0;
  }
  if (strcmp(command, "MOTOR OFF") == 0) return strcmp(payload, command) == 0;
  if (strncmp(command, "MOVE ", 5) == 0) {
    const char *arguments = command + 5;
    const char *separator = strchr(arguments, ' ');
    if (separator == NULL || separator == arguments || separator[1] == '\0') return false;
    if (strncmp(payload, "MOVE STARTED ", 13) != 0) return false;
    payload += 13;
    const size_t directionLength = (size_t)(separator - arguments);
    if (strncmp(payload, arguments, directionLength) != 0 ||
        payload[directionLength] != ' ') return false;
    payload += directionLength + 1;
    if (strncmp(payload, "COUNTS ", 7) != 0) return false;
    return strcmp(payload + 7, separator + 1) == 0;
  }
  if (strncmp(command, "MOTOR ", 6) == 0) {
    const char *arguments = command + 6;
    const char *separator = strchr(arguments, ' ');
    if (separator == NULL || separator == arguments || separator[1] == '\0') return false;
    char expected[48];
    snprintf(expected, sizeof(expected), "MOTOR %.*s STARTED MS %s",
             (int)(separator - arguments), arguments, separator + 1);
    return strcmp(payload, expected) == 0;
  }
  return false;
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
    if (readBusResponse(node, command, response, responseSize)) {
      activeNodeMask |= _BV(node);
      return true;
    }
    if (attempt + 1 < REQUEST_ATTEMPTS) delay(RETRY_DELAY_MS);
  }
  return false;
}

void writeHostLine(const char *line) {
  while (*line) JICE_io::put(*line++);
  JICE_io::put('\r');
  JICE_io::put('\n');
  JICE_io::flush();
}

bool readMasterSupplyMillivolts(uint16_t &millivolts) {
  const uint8_t previousAdmux = ADMUX;
  const uint8_t previousAdcsra = ADCSRA;

  ADMUX = _BV(REFS0) | _BV(MUX3) | _BV(MUX2) | _BV(MUX1);
  ADCSRA = _BV(ADEN) | _BV(ADPS2) | _BV(ADPS1) | _BV(ADPS0);
  delay(2);

  uint16_t reading = 0;
  for (uint8_t sample = 0; sample < 2; ++sample) {
    ADCSRA |= _BV(ADSC);
    while (ADCSRA & _BV(ADSC)) {}
    reading = ADC;
  }

  ADMUX = previousAdmux;
  ADCSRA = previousAdcsra;

  if (reading == 0) return false;
  const uint32_t measured = 1125300UL / reading;
  if (measured > 65535UL) return false;
  millivolts = (uint16_t)measured;
  return true;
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
  snprintf(response, responseSize, "ERR NO RESPONSE FROM NODE %u", node);
}

bool setNodesMode(bool communication) {
  if (activeNodeMask == 0) {
    writeHostLine("ERR NO ACTIVE NODES");
    return false;
  }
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
  if (selectedNode == 0) {
    snprintf(result, sizeof(result), "OK MODE %s; NODES 1,2,3,4,5,6,7 MODE %s; SELECT NONE",
             communicationMode ? "COMM" : "FLASH",
             communicationMode ? "COMM" : "FLASH");
  } else {
    snprintf(result, sizeof(result),
             "OK MODE %s; NODES 1,2,3,4,5,6,7 MODE %s; SELECT NODE %u",
             communicationMode ? "COMM" : "FLASH",
             communicationMode ? "COMM" : "FLASH",
             selectedNode);
  }
  writeHostLine(result);
}

__attribute__((noinline))
bool parseMoveCommand(char *forwardedCommand, size_t commandSize) {
  char *direction = strtok(NULL, " \t");
  char *distance = strtok(NULL, " \t");
  char *tail = strtok(NULL, " \t");
  char *end = NULL;
  const long counts = distance == NULL ? -1 : strtol(distance, &end, 10);
  if (direction == NULL ||
      (strcmp(direction, "FORWARD") != 0 && strcmp(direction, "REVERSE") != 0) ||
      distance == NULL || *end != '\0' || counts < 1 || counts > 2048 || tail != NULL) {
    return false;
  }

  size_t directionLength = 0;
  while (direction[directionLength]) ++directionLength;
  char digits[4];
  uint8_t digitCount = 0;
  uint16_t remaining = (uint16_t)counts;
  do {
    digits[digitCount++] = (char)('0' + remaining % 10);
    remaining /= 10;
  } while (remaining != 0);
  if (commandSize < 7 + directionLength + digitCount) return false;

  char *output = forwardedCommand;
  *output++ = 'M';
  *output++ = 'O';
  *output++ = 'V';
  *output++ = 'E';
  *output++ = ' ';
  while (*direction) *output++ = *direction++;
  *output++ = ' ';

  while (digitCount != 0) *output++ = digits[--digitCount];
  *output = '\0';
  return true;
}

void handleCommand(char *line) {
  for (char *character = line; *character; ++character) {
    *character = (char)toupper((unsigned char)*character);
  }

  char *command = strtok(line, " \t");
  if (command == NULL) {
    writeHostLine("ERR EMPTY COMMAND");
    return;
  }

  if (strcmp(command, "UPDI") == 0) {
    char *action = strtok(NULL, " \t");
    char *nodeText = strtok(NULL, " \t");
    uint8_t node;
    if (action == NULL || nodeText == NULL || strtok(NULL, " \t") != NULL ||
        (strcmp(action, "ENABLE") != 0 && strcmp(action, "DISABLE") != 0) ||
        !parseNode(nodeText, node)) {
      writeHostLine("ERR UPDI USES ENABLE|DISABLE NODE 1 THROUGH 7");
      return;
    }
    char nodeCommand[16];
    snprintf(nodeCommand, sizeof(nodeCommand), "UPDI %s", action);
    char response[RESPONSE_SIZE];
    if (!requestNode(node, nodeCommand, response, sizeof(response))) {
      makeNodeError(node, response, sizeof(response));
    }
    writeHostLine(response);
    return;
  }

  if (strcmp(command, "MODE") == 0) {
    char *mode = strtok(NULL, " \t");
    if (mode == NULL || strtok(NULL, " \t") != NULL) {
      writeHostLine("ERR FORMAT");
      return;
    }
    if (strcmp(mode, "COMM") == 0) {
      if (setNodesMode(true)) writeSystemModeResponse();
      return;
    }
    if (strcmp(mode, "FLASH") == 0) {
      if (setNodesMode(false)) writeSystemModeResponse();
      return;
    }
    writeHostLine("ERR MODE USE COMM OR FLASH");
    return;
  }

  if (strcmp(command, "RESTORE") == 0) {
    if (strtok(NULL, " \t") != NULL) {
      writeHostLine("ERR FORMAT");
      return;
    }
    if (!setNodesMode(communicationMode)) return;
    char response[RESPONSE_SIZE];
    char selectCommand[12];
    snprintf(selectCommand, sizeof(selectCommand), "SELECT %u", selectedNode);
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

  if (strcmp(command, "DISCOVER") == 0) {
    if (strtok(NULL, " \t") != NULL) {
      writeHostLine("ERR FORMAT");
      return;
    }
    char response[RESPONSE_SIZE];
    activeNodeMask = 0;
    char active[32] = "OK NODES";
    size_t activeLength = strlen(active);
    for (uint8_t node = FIRST_NODE; node <= LAST_NODE; ++node) {
      if (requestNode(node, "PING", response, sizeof(response))) {
        activeNodeMask |= _BV(node);
        activeLength += snprintf(active + activeLength,
                                 sizeof(active) - activeLength,
                                 "%s%u", activeLength == 8 ? " " : ",", node);
      }
    }
    if (activeNodeMask == 0) strcpy(active, "OK NODES NONE");
    writeHostLine(active);
    return;
  }

  if (strcmp(command, "VDD") == 0) {
    char *target = strtok(NULL, " \t");
    if (target != NULL && strcmp(target, "MASTER") == 0 &&
        strtok(NULL, " \t") == NULL) {
      uint16_t millivolts;
      if (!readMasterSupplyMillivolts(millivolts)) {
        writeHostLine("ERR MASTER VDD ADC");
        return;
      }
      char response[RESPONSE_SIZE];
      snprintf(response, sizeof(response), "MASTER VDD %u mV", millivolts);
      writeHostLine(response);
      return;
    }

    uint8_t node;
    if (parseNode(target, node) && strtok(NULL, " \t") == NULL) {
      char response[RESPONSE_SIZE];
      if (!requestNode(node, "VDD", response, sizeof(response))) {
        makeNodeError(node, response, sizeof(response));
      }
      writeHostLine(response);
      return;
    }
    writeHostLine("ERR VDD USES MASTER OR NODE 1 THROUGH 7");
    return;
  }

  if (strcmp(command, "SELECT") == 0) {
    uint8_t selected;
    char *nodeText = strtok(NULL, " \t");
    if (!parseNode(nodeText, selected) || strtok(NULL, " \t") != NULL) {
      writeHostLine("ERR SELECT USES NODE 1 THROUGH 7");
      return;
    }
    char response[RESPONSE_SIZE];
    if (!nodeIsActive(selected)) {
      if (!requestNode(selected, "PING", response, sizeof(response))) {
        char error[32];
        snprintf(error, sizeof(error), "ERR NODE %u NOT DETECTED", selected);
        writeHostLine(error);
        return;
      }
    }
    char selectCommand[12];
    snprintf(selectCommand, sizeof(selectCommand), "SELECT %u", selected);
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
    snprintf(result, sizeof(result), "OK SELECT NODE %u; SYSTEM MODE %s",
             selected, communicationMode ? "COMM" : "FLASH");
    writeHostLine(result);
    return;
  }

  uint8_t node;
  char *nodeText = strtok(NULL, " \t");
  if (!parseNode(nodeText, node)) {
    writeHostLine("ERR NODE USES 1 THROUGH 7");
    return;
  }

  char forwardedCommand[48];
  if (strcmp(command, "PING") == 0 || strcmp(command, "STATUS") == 0 ||
      strcmp(command, "VERSION") == 0 || strcmp(command, "STOP") == 0 ||
      strcmp(command, "READ_ENCODER") == 0 || strcmp(command, "RESET_ENCODER") == 0 ||
      strcmp(command, "ANGLE") == 0 ||
      strcmp(command, "MOTION_STATUS") == 0) {
    if (strtok(NULL, " \t") != NULL) {
      writeHostLine("ERR FORMAT");
      return;
    }
    strcpy(forwardedCommand, command);
  } else if (strcmp(command, "LED") == 0) {
    char *state = strtok(NULL, " \t");
    char *tail = strtok(NULL, " \t");
    if (state != NULL && tail == NULL && (strcmp(state, "ON") == 0 || strcmp(state, "OFF") == 0)) {
      snprintf(forwardedCommand, sizeof(forwardedCommand), "LED %s", state);
    } else {
      writeHostLine("ERR LED USES ON|OFF");
      return;
    }
  } else if (strcmp(command, "BLINK") == 0) {
    char *interval = strtok(NULL, " \t");
    char *tail = strtok(NULL, " \t");
    char *end = NULL;
    const long blinkMs = interval == NULL ? -1 : strtol(interval, &end, 10);
    if (interval == NULL || *end != '\0' || blinkMs < 50 || blinkMs > 60000 || tail != NULL) {
      writeHostLine("ERR BLINK USES 50..60000 MS");
      return;
    }
    snprintf(forwardedCommand, sizeof(forwardedCommand), "BLINK %s", interval);
  } else if (command[0] == 'M' && command[1] == 'O' && command[2] == 'V' &&
             command[3] == 'E' && command[4] == '\0') {
    if (!parseMoveCommand(forwardedCommand, sizeof(forwardedCommand))) {
      writeHostLine("ERR FORMAT");
      return;
    }
  } else if (strcmp(command, "VALVE") == 0 || strcmp(command, "MOTOR") == 0) {
    char *argument = strtok(NULL, " \t");
    char *extra = strtok(NULL, " \t");
    bool validValve = strcmp(command, "VALVE") == 0 && argument != NULL &&
                      (strcmp(argument, "ON") == 0 || strcmp(argument, "OFF") == 0) && extra == NULL;
    bool validMotorOff = strcmp(command, "MOTOR") == 0 && argument != NULL &&
                         strcmp(argument, "OFF") == 0 && extra == NULL;
    bool validMotorRun = false;
    if (strcmp(command, "MOTOR") == 0 && argument != NULL &&
        (strcmp(argument, "FORWARD") == 0 || strcmp(argument, "REVERSE") == 0)) {
      char *duration = extra;
      char *tail = duration == NULL ? NULL : strtok(NULL, " \t");
      char *end = NULL;
      const long ms = duration == NULL ? -1 : strtol(duration, &end, 10);
      validMotorRun = duration != NULL && *end == '\0' && ms >= 1 && ms <= 60000 && tail == NULL;
    }
    if (!validValve && !validMotorOff && !validMotorRun) {
      writeHostLine("ERR USE VALVE <ON|OFF> OR MOTOR <OFF|FORWARD|REVERSE> [1..60000 MS]");
      return;
    }
    if (validMotorRun) {
      snprintf(forwardedCommand, sizeof(forwardedCommand), "%s %s %s", command, argument,
               extra);
    } else {
      snprintf(forwardedCommand, sizeof(forwardedCommand), "%s %s", command, argument);
    }
  } else {
    writeHostLine("ERR COMMAND");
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
  if (EEPROM.read(EEPROM_MAGIC_ADDRESS) == EEPROM_MAGIC) {
    const uint8_t storedMode = EEPROM.read(EEPROM_MODE_ADDRESS);
    const uint8_t storedSelection = EEPROM.read(EEPROM_SELECTED_ADDRESS);
    if (storedMode <= 1 && storedSelection <= LAST_NODE) {
      communicationMode = storedMode == 0;
      selectedNode = storedSelection;
      activeNodeMask = selectedNode == 0 ? ALL_NODES_MASK : _BV(selectedNode);
    } else {
      communicationMode = true;
      selectedNode = 0;
      activeNodeMask = ALL_NODES_MASK;
    }
  } else {
    communicationMode = true;
    selectedNode = 0;
    activeNodeMask = ALL_NODES_MASK;
    EEPROM.update(EEPROM_MODE_ADDRESS, 0);
    EEPROM.update(EEPROM_SELECTED_ADDRESS, 0);
    EEPROM.update(EEPROM_MAGIC_ADDRESS, EEPROM_MAGIC);
  }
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
  while (line[0] == '@') memmove(line, line + 1, strlen(line));
  if (overflow || length == 0) {
    writeHostLine("ERR COMMAND TOO LONG OR INCOMPLETE");
  } else {
    handleCommand(line);
  }
  endBusRuntime(runtimeState);
}
}
