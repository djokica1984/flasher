#include <ctype.h>
#include <stdlib.h>
#include <string.h>

const uint8_t LED_PIN = 2;
const uint32_t SERIAL_BAUD = 115200;
const float MIN_BLINK_HZ = 0.1f;
const float MAX_BLINK_HZ = 20.0f;
const size_t COMMAND_BUFFER_SIZE = 32;

enum class LedMode : uint8_t {
  Off,
  On,
  Blink
};

LedMode ledMode = LedMode::Off;
bool ledIsOn = false;
uint32_t blinkHalfPeriodMs = 500;
uint32_t lastBlinkToggleMs = 0;
char commandBuffer[COMMAND_BUFFER_SIZE];
size_t commandLength = 0;
bool discardingLongCommand = false;

void setLed(bool on) {
  ledIsOn = on;
  digitalWrite(LED_PIN, on ? LOW : HIGH);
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
    ledMode = LedMode::On;
    setLed(true);
    Serial.println(F("OK ON"));
    return;
  }

  if (strcmp(command, "OFF") == 0 && *argument == '\0') {
    ledMode = LedMode::Off;
    setLed(false);
    Serial.println(F("OK OFF"));
    return;
  }

  if (strcmp(command, "BLINK") == 0 && *argument != '\0') {
    char* end = nullptr;
    const float frequencyHz = strtof(argument, &end);
    while (*end == ' ' || *end == '\t') {
      ++end;
    }

    if (end != argument && *end == '\0' &&
        frequencyHz >= MIN_BLINK_HZ && frequencyHz <= MAX_BLINK_HZ) {
      blinkHalfPeriodMs =
          static_cast<uint32_t>(500.0f / frequencyHz + 0.5f);
      ledMode = LedMode::Blink;
      setLed(true);
      lastBlinkToggleMs = millis();
      Serial.println(F("OK BLINK"));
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
  digitalWrite(LED_PIN, HIGH);
  pinMode(LED_PIN, OUTPUT);

  Serial.begin(SERIAL_BAUD);
  setLed(false);
  Serial.println(F("ESP-01S LED controller ready"));
  printUsage();
}

void loop() {
  readSerialCommands();

  if (ledMode == LedMode::Blink) {
    const uint32_t now = millis();
    if (static_cast<uint32_t>(now - lastBlinkToggleMs) >=
        blinkHalfPeriodMs) {
      lastBlinkToggleMs = now;
      setLed(!ledIsOn);
    }
  }
}
