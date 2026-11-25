#include <ESP8266WiFi.h>
#include <ctype.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

extern "C" {
#include <espnow.h>
#include <user_interface.h>
}

const uint8_t ESP_NOW_CHANNEL = 1;
const uint8_t PACKET_MAGIC = 0xA7;
const uint8_t COMMAND_OFF = 0;
const uint8_t COMMAND_ON = 1;
const uint8_t COMMAND_BLINK = 2;
const float MIN_BLINK_HZ = 0.1f;
const float MAX_BLINK_HZ = 20.0f;
const size_t COMMAND_BUFFER_SIZE = 32;

uint8_t broadcastAddress[] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
char commandBuffer[COMMAND_BUFFER_SIZE];
size_t commandLength = 0;
bool discardingLongCommand = false;

void stopWithError(const __FlashStringHelper* message) {
  Serial.println(message);
  while (true) {
    delay(1000);
  }
}

void sendCommand(uint8_t command, uint8_t frequencyDeciHz) {
  uint8_t packet[3] = {PACKET_MAGIC, command, frequencyDeciHz};
  const int result =
      esp_now_send(broadcastAddress, packet, sizeof(packet));

  if (result == 0) {
    Serial.println(F("QUEUED"));
  } else {
    Serial.print(F("ERR ESP-NOW send: "));
    Serial.println(result);
  }
}

void printUsage() {
  Serial.println(F("Commands: ON | OFF | BLINK <Hz>"));
  Serial.println(F("BLINK frequency range: 0.1 to 20 cycles/second"));
}

void processCommand() {
  for (size_t i = 0; i < commandLength; ++i) {
    commandBuffer[i] = static_cast<char>(
        toupper(static_cast<unsigned char>(commandBuffer[i])));
  }
  commandBuffer[commandLength] = '\0';

  char* command = commandBuffer;
  while (*command == ' ' || *command == '\t') {
    ++command;
  }
  if (*command == '\0') {
    return;
  }

  char* argument = command;
  while (*argument != '\0' && *argument != ' ' && *argument != '\t') {
    ++argument;
  }
  if (*argument != '\0') {
    *argument++ = '\0';
    while (*argument == ' ' || *argument == '\t') {
      ++argument;
    }
  }

  if (strcmp(command, "ON") == 0 && *argument == '\0') {
    sendCommand(COMMAND_ON, 0);
    return;
  }

  if (strcmp(command, "OFF") == 0 && *argument == '\0') {
    sendCommand(COMMAND_OFF, 0);
    return;
  }

  if (strcmp(command, "BLINK") == 0 && *argument != '\0') {
    char* end = nullptr;
    const float frequencyHz = strtof(argument, &end);
    while (*end == ' ' || *end == '\t') {
      ++end;
    }

    if (end != argument && *end == '\0' && isfinite(frequencyHz) &&
        frequencyHz >= MIN_BLINK_HZ && frequencyHz <= MAX_BLINK_HZ) {
      const uint8_t frequencyDeciHz =
          static_cast<uint8_t>(frequencyHz * 10.0f + 0.5f);
      sendCommand(COMMAND_BLINK, frequencyDeciHz);
      return;
    }
  }

  Serial.println(F("ERR invalid command"));
  printUsage();
}

void readSerialCommands() {
  while (Serial.available() > 0) {
    const char value = static_cast<char>(Serial.read());

    if (value == '\r' || value == '\n') {
      if (discardingLongCommand) {
        Serial.println(F("ERR command too long"));
      } else if (commandLength > 0) {
        processCommand();
      }
      commandLength = 0;
      discardingLongCommand = false;
    } else if (!discardingLongCommand) {
      if (commandLength < COMMAND_BUFFER_SIZE - 1) {
        commandBuffer[commandLength++] = value;
      } else {
        discardingLongCommand = true;
      }
    }
  }
}

void setup() {
  digitalWrite(2, HIGH);
  pinMode(2, OUTPUT);

  Serial.begin(115200);
  Serial.println(F("ESP-NOW serial sender starting"));

  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
  if (!wifi_set_channel(ESP_NOW_CHANNEL)) {
    stopWithError(F("ERR could not set Wi-Fi channel"));
  }
  if (esp_now_init() != 0) {
    stopWithError(F("ERR ESP-NOW init failed"));
  }
  if (esp_now_set_self_role(ESP_NOW_ROLE_CONTROLLER) != 0) {
    stopWithError(F("ERR could not set ESP-NOW role"));
  }
  if (esp_now_add_peer(
          broadcastAddress, ESP_NOW_ROLE_COMBO, ESP_NOW_CHANNEL, nullptr, 0) !=
      0) {
    stopWithError(F("ERR could not add ESP-NOW broadcast peer"));
  }

  Serial.println(F("Ready; ESP-NOW channel 1"));
  printUsage();
}

void loop() {
  readSerialCommands();
}
