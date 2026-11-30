#include <ESP8266WiFi.h>
#include <WiFiClientSecureBearSSL.h>
#include <WiFiManager.h>
#include <Wire.h>

#define MQTT_MAX_PACKET_SIZE 512
#include <PubSubClient.h>
#include "secrets.h"

ADC_MODE(ADC_VCC);

const uint8_t NODE_ADDRESS = 1;
const uint8_t AS5600_ADDRESS = 0x36;
const uint8_t AS5600_RAW_ANGLE_REGISTER = 0x0C;
const uint16_t AS5600_RANGE = 4096;
const uint16_t MAX_MOVE_COUNTS = 2048;
const uint16_t LINK_BAUD = 9600;
const uint16_t ESP_SAMPLE_INTERVAL_MS = 5;
const uint16_t HEARTBEAT_INTERVAL_MS = 150;
const uint16_t MOTOR_REFRESH_INTERVAL_MS = 1000;
const uint16_t MAX_NODE_RESPONSE_MS = 300;
const uint32_t MOVE_TIMEOUT_MS = 60000;
const uint32_t ENCODER_STALL_TIMEOUT_MS = 3000;

enum MotionState { MOTION_IDLE, MOTION_MOVING, MOTION_FAULT };

BearSSL::WiFiClientSecure secureClient;
BearSSL::X509List brokerTrustAnchor(MQTT_ROOT_CA_PEM);
PubSubClient mqtt(secureClient);

char commandTopic[96];
char replyTopic[96];
char statusTopic[96];
char asyncLine[96];
uint8_t asyncLineLength = 0;
bool asyncLineOverflow = false;
uint16_t nextSequence = 1;
uint16_t lastHeartbeatSequence = 0;
uint32_t lastHeartbeatSentAt = 0;
uint32_t lastHeartbeatAckAt = 0;
uint32_t lastMqttAttemptAt = 0;
uint32_t lastStatusPublishAt = 0;
uint32_t lastEncoderSampleAt = 0;
uint32_t lastMotorRefreshAt = 0;
uint16_t lastRawAngle = 0;
int32_t encoderPosition = 0;
int32_t moveStartPosition = 0;
int32_t lastMotionPosition = 0;
uint16_t moveDistance = 0;
int8_t moveEncoderSign = 0;
int8_t candidateEncoderSign = 0;
uint8_t candidateEncoderSamples = 0;
uint32_t moveStartedAt = 0;
uint32_t lastEncoderChangeAt = 0;
uint32_t outputDeadline = 0;
bool encoderAvailable = false;
bool encoderInitialized = false;
bool encoderFaultDuringMove = false;
bool outputsMayBeOn = false;
bool valveCommandedOn = false;
MotionState motionState = MOTION_IDLE;
char activeMoveDirection[8] = "";
char lastRequestId[25] = "";
char lastRequestCommand[96] = "";
char lastRequestResponse[176] = "";

bool readRawAngle(uint16_t &angle) {
  Wire.beginTransmission(AS5600_ADDRESS);
  Wire.write(AS5600_RAW_ANGLE_REGISTER);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom((uint8_t)AS5600_ADDRESS, (uint8_t)2) != 2) return false;
  const uint8_t high = Wire.read();
  const uint8_t low = Wire.read();
  angle = (((uint16_t)high << 8) | low) & 0x0FFF;
  return true;
}

void sampleEncoder() {
  lastEncoderSampleAt = millis();
  uint16_t angle;
  if (!readRawAngle(angle)) {
    encoderAvailable = false;
    encoderInitialized = false;
    if (motionState == MOTION_MOVING) encoderFaultDuringMove = true;
    return;
  }
  encoderAvailable = true;
  if (!encoderInitialized) {
    lastRawAngle = angle;
    encoderInitialized = true;
    return;
  }
  int16_t delta = (int16_t)(angle - lastRawAngle);
  if (delta > (int16_t)(AS5600_RANGE / 2)) delta -= AS5600_RANGE;
  if (delta < -(int16_t)(AS5600_RANGE / 2)) delta += AS5600_RANGE;
  encoderPosition += delta;
  lastRawAngle = angle;
}

void sampleEncoderIfDue() {
  if (millis() - lastEncoderSampleAt >= ESP_SAMPLE_INTERVAL_MS) sampleEncoder();
}

bool parseAtTinyResponse(const char *line, uint16_t expectedSequence,
                         char *response, size_t responseSize) {
  if (line[0] != '!') return false;
  char *end = NULL;
  const unsigned long sequence = strtoul(line + 1, &end, 10);
  if (end == line + 1 || sequence != expectedSequence || *end != ' ') return false;
  ++end;
  if (*end == '\0' || strlen(end) >= responseSize) return false;
  strcpy(response, end);
  return true;
}

bool transactAtTiny(const char *command, char *response, size_t responseSize) {
  while (Serial.available() > 0) Serial.read();
  const uint16_t sequence = nextSequence++;
  char frame[64];
  const int frameLength = snprintf(frame, sizeof(frame), "@%05u %s\n",
                                   sequence, command);
  if (frameLength <= 0 || (size_t)frameLength >= sizeof(frame)) return false;
  Serial.write((const uint8_t *)frame, (size_t)frameLength);

  char line[96];
  size_t length = 0;
  const uint32_t deadline = millis() + MAX_NODE_RESPONSE_MS;
  while ((int32_t)(deadline - millis()) > 0) {
    while (Serial.available() > 0) {
      const char character = (char)Serial.read();
      if (character == '\r') continue;
      if (character == '\n') {
        line[length] = '\0';
        if (parseAtTinyResponse(line, sequence, response, responseSize)) {
          return true;
        }
        if (lastHeartbeatSequence != 0 &&
            parseAtTinyResponse(line, lastHeartbeatSequence,
                                response, responseSize) &&
            strcmp(response, "NODE 1 HEARTBEAT") == 0) {
          lastHeartbeatAckAt = millis();
        }
        length = 0;
      } else if (length < sizeof(line) - 1) {
        line[length++] = character;
      } else {
        length = 0;
      }
    }
    delay(1);
    yield();
  }
  return false;
}

void sendHeartbeat() {
  const uint32_t now = millis();
  if (!outputsMayBeOn || now - lastHeartbeatSentAt < HEARTBEAT_INTERVAL_MS) return;
  lastHeartbeatSentAt = now;
  lastHeartbeatSequence = nextSequence++;
  char frame[32];
  const int frameLength = snprintf(frame, sizeof(frame), "@%05u HEARTBEAT\n",
                                   lastHeartbeatSequence);
  if (frameLength > 0 && (size_t)frameLength < sizeof(frame)) {
    Serial.write((const uint8_t *)frame, (size_t)frameLength);
  }
}

void serviceAtTinyResponses() {
  while (Serial.available() > 0) {
    const char character = (char)Serial.read();
    if (character == '\r') continue;
    if (character == '\n') {
      asyncLine[asyncLineLength] = '\0';
      char response[64];
      if (!asyncLineOverflow && lastHeartbeatSequence != 0 &&
          parseAtTinyResponse(asyncLine, lastHeartbeatSequence,
                              response, sizeof(response)) &&
          strcmp(response, "NODE 1 HEARTBEAT") == 0) {
        lastHeartbeatAckAt = millis();
      }
      asyncLineLength = 0;
      asyncLineOverflow = false;
    } else if (asyncLineLength < sizeof(asyncLine) - 1) {
      asyncLine[asyncLineLength++] = character;
    } else {
      asyncLineOverflow = true;
    }
    if (asyncLineOverflow && character == '\n') asyncLineLength = 0;
  }
}

bool stopAtTiny(char *response, size_t responseSize) {
  const bool received = transactAtTiny("STOP", response, responseSize);
  outputsMayBeOn = false;
  valveCommandedOn = false;
  outputDeadline = 0;
  motionState = received ? MOTION_IDLE : MOTION_FAULT;
  activeMoveDirection[0] = '\0';
  return received && strncmp(response, "NODE 1 STOPPED", 14) == 0;
}

void failMotion(const char *reason) {
  char response[96];
  stopAtTiny(response, sizeof(response));
  motionState = MOTION_FAULT;
  (void)reason;
}

void serviceMotion() {
  sampleEncoderIfDue();
  const uint32_t now = millis();
  if (motionState != MOTION_MOVING) return;

  if (!encoderAvailable || encoderFaultDuringMove) {
    failMotion("encoder unavailable");
    return;
  }
  if (lastHeartbeatAckAt != 0 && now - lastHeartbeatAckAt > 750) {
    failMotion("ATtiny acknowledgement timeout");
    return;
  }
  if (encoderPosition != lastMotionPosition) {
    const int32_t delta = encoderPosition - lastMotionPosition;
    lastMotionPosition = encoderPosition;
    lastEncoderChangeAt = now;
    if (moveEncoderSign == 0) {
      const int8_t observedSign = delta > 0 ? 1 : -1;
      if (observedSign == candidateEncoderSign) {
        if (candidateEncoderSamples < 2) ++candidateEncoderSamples;
      } else {
        candidateEncoderSign = observedSign;
        candidateEncoderSamples = 1;
      }
      if (candidateEncoderSamples >= 2) moveEncoderSign = candidateEncoderSign;
    }
    if (moveEncoderSign != 0) {
      const int32_t progress = (encoderPosition - moveStartPosition) * moveEncoderSign;
      if (progress >= moveDistance) {
        char response[96];
        if (!stopAtTiny(response, sizeof(response))) motionState = MOTION_FAULT;
        return;
      }
    }
  }

  if (now - moveStartedAt >= MOVE_TIMEOUT_MS ||
      now - lastEncoderChangeAt >= ENCODER_STALL_TIMEOUT_MS) {
    failMotion("motion timeout or encoder stall");
    return;
  }

  if (now - lastMotorRefreshAt >= MOTOR_REFRESH_INTERVAL_MS) {
    char command[40];
    char response[96];
    snprintf(command, sizeof(command), "MOTOR %s 2000", activeMoveDirection);
    if (!transactAtTiny(command, response, sizeof(response)) ||
        strncmp(response, "NODE 1 MOTOR ", 13) != 0) {
      failMotion("motor refresh was not acknowledged");
      return;
    }
    lastMotorRefreshAt = now;
  }
}

uint16_t readEspVddMillivolts() {
  return ESP.getVcc();
}

bool parseNodeNumber(const char *text, uint8_t expected) {
  return text != NULL && text[0] == (char)('0' + expected) && text[1] == '\0';
}

bool parseUnsigned(const char *text, uint16_t minimum, uint16_t maximum,
                   uint16_t &value) {
  if (text == NULL || *text == '\0') return false;
  uint32_t parsed = 0;
  while (*text >= '0' && *text <= '9') {
    parsed = parsed * 10 + (uint32_t)(*text++ - '0');
    if (parsed > maximum) return false;
  }
  if (*text != '\0' || parsed < minimum) return false;
  value = (uint16_t)parsed;
  return true;
}

void copyResponse(char *destination, size_t size, const char *source) {
  if (size == 0) return;
  strncpy(destination, source, size - 1);
  destination[size - 1] = '\0';
}

bool queryAtTiny(const char *command, char *response, size_t responseSize) {
  if (!transactAtTiny(command, response, responseSize)) {
    copyResponse(response, responseSize, "NODE 1 ERR UART TIMEOUT");
    return false;
  }
  return strncmp(response, "NODE 1 ", 7) == 0;
}

bool parseAtTinyVdd(const char *status, uint16_t &millivolts) {
  const char *value = strstr(status, " VDD ");
  if (value == NULL) return false;
  value += 5;
  char *end = NULL;
  const unsigned long parsed = strtoul(value, &end, 10);
  if (end == value || parsed > 65535 || strncmp(end, " mV", 3) != 0) return false;
  millivolts = (uint16_t)parsed;
  return true;
}

bool startMove(const char *direction, uint16_t distance,
               char *response, size_t responseSize) {
  if (!encoderAvailable || !encoderInitialized) {
    copyResponse(response, responseSize, "NODE 1 ERR ENCODER UNAVAILABLE");
    return false;
  }
  if (motionState != MOTION_IDLE || outputsMayBeOn) {
    copyResponse(response, responseSize, "NODE 1 ERR BUSY");
    return false;
  }

  char command[40];
  snprintf(command, sizeof(command), "MOTOR %s 2000", direction);
  if (!queryAtTiny(command, response, responseSize) ||
      strncmp(response, "NODE 1 MOTOR ", 13) != 0) return false;

  moveStartPosition = encoderPosition;
  lastMotionPosition = encoderPosition;
  moveDistance = distance;
  moveEncoderSign = 0;
  candidateEncoderSign = 0;
  candidateEncoderSamples = 0;
  encoderFaultDuringMove = false;
  moveStartedAt = millis();
  lastHeartbeatAckAt = moveStartedAt;
  lastEncoderChangeAt = moveStartedAt;
  lastMotorRefreshAt = moveStartedAt;
  outputsMayBeOn = true;
  motionState = MOTION_MOVING;
  copyResponse(response, responseSize, "NODE 1 MOVE STARTED ");
  strncat(response, direction, responseSize - strlen(response) - 1);
  strncat(response, " COUNTS ", responseSize - strlen(response) - 1);
  char count[8];
  snprintf(count, sizeof(count), "%u", distance);
  strncat(response, count, responseSize - strlen(response) - 1);
  strncpy(activeMoveDirection, direction, sizeof(activeMoveDirection) - 1);
  activeMoveDirection[sizeof(activeMoveDirection) - 1] = '\0';
  return true;
}

bool executeCommand(char *command, char *response, size_t responseSize) {
  char *verb = strtok(command, " \t");
  char *first = strtok(NULL, " \t");
  if (verb == NULL) {
    copyResponse(response, responseSize, "ERR COMMAND");
    return false;
  }

  if (!strcmp(verb, "DISCOVER") && first == NULL) {
    copyResponse(response, responseSize, "OK NODES 1");
    return true;
  }
  if (!strcmp(verb, "MODE") && first != NULL &&
      strtok(NULL, " \t") == NULL) {
    if (!strcmp(first, "COMM")) {
      copyResponse(response, responseSize, "OK MODE COMM; SELECT NODE 1");
      return true;
    }
    if (!strcmp(first, "FLASH")) {
      copyResponse(response, responseSize, "ERR FLASH MODE UNSUPPORTED");
      return false;
    }
  }
  if (!strcmp(verb, "SELECT") && first != NULL &&
      strtok(NULL, " \t") == NULL && parseNodeNumber(first, NODE_ADDRESS)) {
    copyResponse(response, responseSize,
                 "OK SELECT NODE 1; SYSTEM MODE COMM");
    return true;
  }
  if (!strcmp(verb, "UPDI") && first != NULL &&
      (!strcmp(first, "ENABLE") || !strcmp(first, "DISABLE"))) {
    char *node = strtok(NULL, " \t");
    if (node != NULL && strtok(NULL, " \t") == NULL &&
        parseNodeNumber(node, NODE_ADDRESS)) {
      copyResponse(response, responseSize, "NODE 1 ERR UNSUPPORTED");
    } else {
      copyResponse(response, responseSize, "ERR UNKNOWN NODE");
    }
    return false;
  }

  if (!strcmp(verb, "VDD") && first != NULL &&
      strtok(NULL, " \t") == NULL) {
    if (!strcmp(first, "MASTER")) {
      snprintf(response, responseSize, "MASTER VDD %u mV",
               readEspVddMillivolts());
      return true;
    }
    if (parseNodeNumber(first, NODE_ADDRESS)) return queryAtTiny("VDD", response, responseSize);
  }

  if (first == NULL) {
    copyResponse(response, responseSize, "NODE 1 ERR COMMAND");
    return false;
  }
  if (!parseNodeNumber(first, NODE_ADDRESS)) {
    copyResponse(response, responseSize, "ERR UNKNOWN NODE");
    return false;
  }
  char *argument = strtok(NULL, " \t");
  char *extra = strtok(NULL, " \t");

  if (!strcmp(verb, "BLINK") || !strcmp(verb, "LED")) {
    copyResponse(response, responseSize, "NODE 1 ERR UNSUPPORTED");
    return false;
  }
  if (!strcmp(verb, "PING") && argument == NULL) {
    return queryAtTiny("PING", response, responseSize);
  }
  if (!strcmp(verb, "VERSION") && argument == NULL) {
    if (!queryAtTiny("VERSION", response, responseSize)) return false;
    char nodeVersion[64];
    copyResponse(nodeVersion, sizeof(nodeVersion), response);
    snprintf(response, responseSize, "NODE 1 VERSION ESP01S-ATTINY85-1; %s",
             nodeVersion);
    return true;
  }
  if (!strcmp(verb, "STATUS") && argument == NULL) {
    char nodeStatus[96];
    if (!queryAtTiny("STATUS", nodeStatus, sizeof(nodeStatus))) {
      copyResponse(response, responseSize, nodeStatus);
      return false;
    }
    sampleEncoder();
    const char *motor = strstr(nodeStatus, "MOTOR FORWARD") != NULL
        ? "FORWARD" : strstr(nodeStatus, "MOTOR REVERSE") != NULL
        ? "REVERSE" : "OFF";
    const char *valve = strstr(nodeStatus, "VALVE ON") != NULL ? "ON" : "OFF";
    valveCommandedOn = strcmp(valve, "ON") == 0;
    outputsMayBeOn = strcmp(motor, "OFF") != 0 || valveCommandedOn ||
        motionState == MOTION_MOVING;
    if (!outputsMayBeOn) outputDeadline = 0;
    const int32_t target = motionState == MOTION_MOVING && moveEncoderSign != 0
        ? moveStartPosition + moveDistance * moveEncoderSign : encoderPosition;
    snprintf(response, responseSize,
             "NODE 1 STATUS MOTOR %s VALVE %s ENCODER %ld "
             "UPDI DISABLED MOTION %s TARGET %ld ANGLE %d",
             motor, valve, (long)encoderPosition,
             motionState == MOTION_MOVING ? "MOVING" :
             motionState == MOTION_FAULT ? "FAULT" : "IDLE",
             (long)target, encoderAvailable ? (int)lastRawAngle : -1);
    return true;
  }
  if (!strcmp(verb, "STOP") && argument == NULL) {
    return stopAtTiny(response, responseSize);
  }
  if (!strcmp(verb, "ANGLE") && argument == NULL) {
    sampleEncoder();
    if (!encoderAvailable) {
      copyResponse(response, responseSize, "NODE 1 ANGLE -1 I2C_ERROR");
      return false;
    }
    snprintf(response, responseSize, "NODE 1 ANGLE %u", lastRawAngle);
    return true;
  }
  if (!strcmp(verb, "READ_ENCODER") && argument == NULL) {
    sampleEncoder();
    if (!encoderAvailable) {
      copyResponse(response, responseSize, "NODE 1 ERR ENCODER UNAVAILABLE");
      return false;
    }
    snprintf(response, responseSize, "NODE 1 ENCODER %ld", (long)encoderPosition);
    return true;
  }
  if (!strcmp(verb, "RESET_ENCODER") && argument == NULL) {
    if (motionState == MOTION_MOVING || outputsMayBeOn) {
      copyResponse(response, responseSize, "NODE 1 ERR BUSY");
      return false;
    }
    sampleEncoder();
    if (!encoderAvailable) {
      copyResponse(response, responseSize, "NODE 1 ERR ENCODER UNAVAILABLE");
      return false;
    }
    encoderPosition = 0;
    copyResponse(response, responseSize, "NODE 1 ENCODER 0");
    return true;
  }
  if (!strcmp(verb, "MOTION_STATUS") && argument == NULL) {
    sampleEncoder();
    snprintf(response, responseSize,
             "NODE 1 MOTION_STATUS %s ENCODER %ld TARGET %ld ANGLE %d",
             motionState == MOTION_MOVING ? "MOVING" :
             motionState == MOTION_FAULT ? "FAULT" : "IDLE",
             (long)encoderPosition,
             motionState == MOTION_MOVING
                 ? (long)(moveStartPosition + moveDistance * moveEncoderSign)
                 : (long)encoderPosition,
             encoderAvailable ? (int)lastRawAngle : -1);
    return true;
  }
  if (!strcmp(verb, "MOVE") && argument != NULL && extra != NULL &&
      strtok(NULL, " \t") == NULL) {
    uint16_t distance;
    if ((!strcmp(argument, "FORWARD") || !strcmp(argument, "REVERSE")) &&
        parseUnsigned(extra, 1, MAX_MOVE_COUNTS, distance)) {
      return startMove(argument, distance, response, responseSize);
    }
  }
  if (!strcmp(verb, "VALVE") && argument != NULL && extra == NULL &&
      (!strcmp(argument, "ON") || !strcmp(argument, "OFF"))) {
    char nodeCommand[24];
    snprintf(nodeCommand, sizeof(nodeCommand), "VALVE %s", argument);
    const bool success = queryAtTiny(nodeCommand, response, responseSize);
    if (success && strncmp(response, "NODE 1 VALVE ON", 15) == 0) {
      outputsMayBeOn = true;
      valveCommandedOn = true;
      outputDeadline = millis() + 1000;
    } else if (success && strncmp(response, "NODE 1 VALVE OFF", 16) == 0) {
      valveCommandedOn = false;
      outputsMayBeOn = motionState == MOTION_MOVING;
      outputDeadline = 0;
    }
    return success && (strncmp(response, "NODE 1 VALVE ON", 15) == 0 ||
                       strncmp(response, "NODE 1 VALVE OFF", 16) == 0);
  }
  if (!strcmp(verb, "MOTOR") && argument != NULL) {
    char nodeCommand[40];
    if (!strcmp(argument, "OFF") && extra == NULL) {
      const bool success = queryAtTiny("MOTOR OFF", response, responseSize);
      if (success && strncmp(response, "NODE 1 MOTOR OFF", 16) == 0) {
        motionState = MOTION_IDLE;
        outputsMayBeOn = valveCommandedOn;
        if (!valveCommandedOn) outputDeadline = 0;
        activeMoveDirection[0] = '\0';
      }
      return success && strncmp(response, "NODE 1 MOTOR OFF", 16) == 0;
    }
    uint16_t duration;
    if (extra != NULL && strtok(NULL, " \t") == NULL &&
        (!strcmp(argument, "FORWARD") || !strcmp(argument, "REVERSE")) &&
        parseUnsigned(extra, 1, 2000, duration)) {
      if (motionState != MOTION_IDLE) {
        copyResponse(response, responseSize, "ERR BUSY");
        return false;
      }
      snprintf(nodeCommand, sizeof(nodeCommand), "MOTOR %s %u", argument, duration);
      const bool success = queryAtTiny(nodeCommand, response, responseSize);
      if (success && (strncmp(response, "NODE 1 MOTOR FORWARD STARTED", 28) == 0 ||
                      strncmp(response, "NODE 1 MOTOR REVERSE STARTED", 28) == 0)) {
        outputsMayBeOn = true;
        outputDeadline = millis() + duration;
        motionState = MOTION_IDLE;
      }
      return success && (strncmp(response, "NODE 1 MOTOR FORWARD STARTED", 28) == 0 ||
                         strncmp(response, "NODE 1 MOTOR REVERSE STARTED", 28) == 0);
    }
  }

  copyResponse(response, responseSize, "NODE 1 ERR COMMAND");
  return false;
}

void publishReply(const char *requestId, const char *response) {
  char payload[192];
  const int length = snprintf(payload, sizeof(payload), "%s|%s", requestId, response);
  if (length > 0 && (size_t)length < sizeof(payload)) {
    mqtt.publish(replyTopic, payload, false);
  }
}

void onMqttMessage(char *topic, byte *payload, unsigned int length) {
  (void)topic;
  if (length == 0 || length >= 160) return;
  char message[160];
  memcpy(message, payload, length);
  message[length] = '\0';
  char *separator = strchr(message, '|');
  if (separator == NULL || separator == message || separator[1] == '\0') return;
  *separator++ = '\0';
  if (strlen(message) > 24) return;
  if (strlen(separator) >= sizeof(lastRequestCommand)) {
    publishReply(message, "ERR COMMAND TOO LONG");
    return;
  }
  if (strcmp(message, lastRequestId) == 0) {
    if (strcmp(separator, lastRequestCommand) == 0) {
      publishReply(message, lastRequestResponse);
    } else {
      publishReply(message, "ERR DUPLICATE REQUEST ID");
    }
    return;
  }
  char response[176];
  char requestCommand[96];
  copyResponse(requestCommand, sizeof(requestCommand), separator);
  executeCommand(requestCommand, response, sizeof(response));
  copyResponse(lastRequestId, sizeof(lastRequestId), message);
  copyResponse(lastRequestCommand, sizeof(lastRequestCommand), separator);
  copyResponse(lastRequestResponse, sizeof(lastRequestResponse), response);
  publishReply(message, response);
}

void publishStatus() {
  char nodeStatus[96];
  const bool actuatorAvailable =
      queryAtTiny("STATUS", nodeStatus, sizeof(nodeStatus));
  const char *motor = strstr(nodeStatus, "MOTOR FORWARD") != NULL
      ? "FORWARD" : strstr(nodeStatus, "MOTOR REVERSE") != NULL
      ? "REVERSE" : "OFF";
  const char *valve = strstr(nodeStatus, "VALVE ON") != NULL ? "ON" : "OFF";
  uint16_t attinyVdd = 0;
  const bool attinyVddAvailable =
      actuatorAvailable && parseAtTinyVdd(nodeStatus, attinyVdd);
  if (actuatorAvailable) {
    valveCommandedOn = strcmp(valve, "ON") == 0;
    outputsMayBeOn = strcmp(motor, "OFF") != 0 || valveCommandedOn ||
        motionState == MOTION_MOVING;
    if (!outputsMayBeOn) outputDeadline = 0;
  }
  sampleEncoder();
  char payload[384];
  char attinyVddJson[8];
  if (attinyVddAvailable) {
    snprintf(attinyVddJson, sizeof(attinyVddJson), "%u", attinyVdd);
  } else {
    copyResponse(attinyVddJson, sizeof(attinyVddJson), "null");
  }
  snprintf(payload, sizeof(payload),
           "{\"online\":true,\"actuator_ok\":%s,"
           "\"vdd_esp_mv\":%u,\"vdd_attiny_mv\":%s,\"angle\":%d,"
           "\"encoder\":%ld,\"encoder_ok\":%s,\"motion\":\"%s\","
           "\"motor\":\"%s\",\"valve\":\"%s\",\"actuator\":\"%s\"}",
           actuatorAvailable ? "true" : "false",
           readEspVddMillivolts(), attinyVddJson,
           encoderAvailable ? (int)lastRawAngle : -1,
           (long)encoderPosition, encoderAvailable ? "true" : "false",
           motionState == MOTION_MOVING ? "MOVING" :
           motionState == MOTION_FAULT ? "FAULT" : "IDLE", motor, valve,
           nodeStatus);
  mqtt.publish(statusTopic, payload, true);
}

void makeTopics() {
  snprintf(commandTopic, sizeof(commandTopic), "andruino/v1/%s/cmd", MQTT_DEVICE_ID);
  snprintf(replyTopic, sizeof(replyTopic), "andruino/v1/%s/reply", MQTT_DEVICE_ID);
  snprintf(statusTopic, sizeof(statusTopic), "andruino/v1/%s/status", MQTT_DEVICE_ID);
}

bool connectMqtt() {
  if (WiFi.status() != WL_CONNECTED) return false;
  if (time(nullptr) < 1700000000) {
    configTime(0, 0, "pool.ntp.org", "time.cloudflare.com");
    return false;
  }
  const char *offlinePayload = "{\"online\":false}";
  if (!mqtt.connect(MQTT_CLIENT_ID, MQTT_USERNAME, MQTT_PASSWORD,
                    statusTopic, 1, true, offlinePayload)) return false;
  if (!mqtt.subscribe(commandTopic, 1)) {
    mqtt.disconnect();
    return false;
  }
  mqtt.publish(statusTopic, "{\"online\":true}", true);
  lastStatusPublishAt = 0;
  return true;
}

void setup() {
  Serial.begin(LINK_BAUD);
  Wire.begin(0, 2);
  makeTopics();

  char response[96];
  queryAtTiny("STOP", response, sizeof(response));
  sampleEncoder();

  WiFi.mode(WIFI_STA);
  WiFiManager wifiManager;
  wifiManager.setConfigPortalTimeout(180);
  wifiManager.setConnectTimeout(20);
  wifiManager.autoConnect(WIFI_SETUP_AP_NAME);

  secureClient.setTrustAnchors(&brokerTrustAnchor);
  mqtt.setServer(MQTT_BROKER_HOST, MQTT_BROKER_PORT);
  mqtt.setCallback(onMqttMessage);
  mqtt.setKeepAlive(30);
  mqtt.setSocketTimeout(5);
  mqtt.setBufferSize(MQTT_MAX_PACKET_SIZE);
}

void loop() {
  serviceAtTinyResponses();
  serviceMotion();
  sendHeartbeat();

  if (WiFi.status() == WL_CONNECTED) {
    if (!mqtt.connected() && outputsMayBeOn) {
      char response[96];
      stopAtTiny(response, sizeof(response));
      motionState = MOTION_FAULT;
    }
    if (!mqtt.connected() && millis() - lastMqttAttemptAt >= 5000) {
      lastMqttAttemptAt = millis();
      connectMqtt();
    }
    if (mqtt.connected()) {
      mqtt.loop();
      if (millis() - lastStatusPublishAt >= 5000) {
        lastStatusPublishAt = millis();
        publishStatus();
      }
    }
  } else if (outputsMayBeOn) {
    char response[96];
    stopAtTiny(response, sizeof(response));
    motionState = MOTION_FAULT;
  }

  if (outputsMayBeOn && outputDeadline != 0 &&
      (int32_t)(millis() - outputDeadline) >= 0) {
    outputsMayBeOn = motionState == MOTION_MOVING;
    outputDeadline = 0;
  }

  yield();
}
