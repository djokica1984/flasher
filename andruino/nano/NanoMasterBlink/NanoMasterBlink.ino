#include <ctype.h>
#include <string.h>

enum LedMode : uint8_t {
  LED_MODE_OFF,
  LED_MODE_ON,
  LED_MODE_BLINK
};

const uint8_t DEFAULT_BLINK_DECI_HZ = 10;
const size_t COMMAND_BUFFER_SIZE = 48;

LedMode ledMode = LED_MODE_BLINK;
bool ledIsOn = false;
uint8_t blinkFrequencyDeciHz = DEFAULT_BLINK_DECI_HZ;
uint32_t blinkHalfPeriodMs = 500;
uint32_t lastBlinkToggleMs = 0;
char commandBuffer[COMMAND_BUFFER_SIZE];
size_t commandLength = 0;
bool discardingLongCommand = false;

void setLed(bool on) {
  ledIsOn = on;
  digitalWrite(LED_BUILTIN, on ? HIGH : LOW);
}

bool parseFrequency(const char *text, uint8_t &frequencyDeciHz) {
  uint16_t wholeHz = 0;
  uint8_t fractionalHz = 0;
  bool decimalPointSeen = false;
  bool wholeDigitSeen = false;
  bool fractionalDigitSeen = false;

  for (const char *character = text; *character != '\0'; ++character) {
    if (*character >= '0' && *character <= '9') {
      if (decimalPointSeen) {
        if (fractionalDigitSeen) return false;
        fractionalHz = static_cast<uint8_t>(*character - '0');
        fractionalDigitSeen = true;
      } else {
        wholeHz = wholeHz * 10 + static_cast<uint8_t>(*character - '0');
        if (wholeHz > 20) return false;
        wholeDigitSeen = true;
      }
    } else if (*character == '.' && !decimalPointSeen) {
      decimalPointSeen = true;
    } else {
      return false;
    }
  }

  if ((!wholeDigitSeen && !fractionalDigitSeen) ||
      (decimalPointSeen && !fractionalDigitSeen)) {
    return false;
  }

  const uint16_t parsedDeciHz = wholeHz * 10 + fractionalHz;
  if (parsedDeciHz < 1 || parsedDeciHz > 200) return false;
  frequencyDeciHz = static_cast<uint8_t>(parsedDeciHz);
  return true;
}

void printStatus() {
  Serial.print(F("STATUS|MODE="));
  if (ledMode == LED_MODE_BLINK) {
    Serial.print(F("BLINK"));
  } else if (ledMode == LED_MODE_ON) {
    Serial.print(F("ON"));
  } else {
    Serial.print(F("OFF"));
  }
  Serial.print(F("|FREQ_DHZ="));
  Serial.print(blinkFrequencyDeciHz);
  Serial.print(F("|LED="));
  Serial.println(ledIsOn ? F("ON") : F("OFF"));
}

void processCommand() {
  for (size_t index = 0; index < commandLength; ++index) {
    commandBuffer[index] = static_cast<char>(
        toupper(static_cast<unsigned char>(commandBuffer[index])));
  }
  commandBuffer[commandLength] = '\0';

  char *command = commandBuffer;
  while (*command == ' ' || *command == '\t') ++command;
  if (*command == '\0') return;

  char *argument = command;
  while (*argument != '\0' && *argument != ' ' && *argument != '\t') ++argument;
  if (*argument != '\0') {
    *argument++ = '\0';
    while (*argument == ' ' || *argument == '\t') ++argument;
    char *end = argument + strlen(argument);
    while (end > argument && (end[-1] == ' ' || end[-1] == '\t')) {
      *--end = '\0';
    }
  }

  if (strcmp(command, "ON") == 0 && *argument == '\0') {
    ledMode = LED_MODE_ON;
    setLed(true);
    Serial.println(F("OK|ON"));
  } else if (strcmp(command, "OFF") == 0 && *argument == '\0') {
    ledMode = LED_MODE_OFF;
    setLed(false);
    Serial.println(F("OK|OFF"));
  } else if (strcmp(command, "BLINK") == 0 && *argument != '\0') {
    uint8_t requestedFrequencyDeciHz = 0;
    if (!parseFrequency(argument, requestedFrequencyDeciHz)) {
      Serial.println(F("ERR|BLINK|USE_0.1_TO_20.0_HZ"));
      return;
    }
    blinkFrequencyDeciHz = requestedFrequencyDeciHz;
    blinkHalfPeriodMs = 5000UL / blinkFrequencyDeciHz;
    ledMode = LED_MODE_BLINK;
    setLed(true);
    lastBlinkToggleMs = millis();
    Serial.print(F("OK|BLINK|FREQ_DHZ="));
    Serial.println(blinkFrequencyDeciHz);
  } else if (strcmp(command, "STATUS?") == 0 && *argument == '\0') {
    printStatus();
  } else if (strcmp(command, "HELP") == 0 && *argument == '\0') {
    Serial.println(F("HELP|BLINK <0.1..20.0 Hz>|ON|OFF|STATUS?"));
  } else {
    Serial.println(F("ERR|COMMAND|USE_HELP"));
  }
}

void readSerialCommands() {
  while (Serial.available() > 0) {
    const char incoming = static_cast<char>(Serial.read());
    if (incoming == '\r') continue;

    if (incoming == '\n') {
      if (discardingLongCommand) {
        Serial.println(F("ERR|COMMAND|TOO_LONG"));
      } else if (commandLength > 0) {
        processCommand();
      }
      commandLength = 0;
      discardingLongCommand = false;
    } else if (!discardingLongCommand) {
      if (commandLength < sizeof(commandBuffer) - 1) {
        commandBuffer[commandLength++] = incoming;
      } else {
        discardingLongCommand = true;
      }
    }
  }
}

void setup() {
  pinMode(LED_BUILTIN, OUTPUT);
  Serial.begin(115200);
  setLed(true);
  lastBlinkToggleMs = millis();
}

void loop() {
  readSerialCommands();

  if (ledMode == LED_MODE_BLINK) {
    const uint32_t now = millis();
    if (static_cast<uint32_t>(now - lastBlinkToggleMs) >= blinkHalfPeriodMs) {
      lastBlinkToggleMs = now;
      setLed(!ledIsOn);
    }
  }
}
