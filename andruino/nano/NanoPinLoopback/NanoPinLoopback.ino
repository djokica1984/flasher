#include <ctype.h>
#include <string.h>

const uint8_t D2_OUTPUT_PIN = 2;
const uint8_t D3_OUTPUT_PIN = 3;
const uint8_t A2_SENSE_PIN = A2;
const uint8_t A3_SENSE_PIN = A3;
const uint8_t ADC_SAMPLES = 16;
const uint16_t ADC_REFERENCE_MV = 5000;
const size_t COMMAND_BUFFER_SIZE = 32;

char commandBuffer[COMMAND_BUFFER_SIZE];
size_t commandLength = 0;
bool discardingLongCommand = false;

uint16_t readAnalogAverage(uint8_t pin) {
  analogRead(pin);
  uint32_t sum = 0;
  for (uint8_t sample = 0; sample < ADC_SAMPLES; ++sample) {
    sum += analogRead(pin);
  }
  return (sum + ADC_SAMPLES / 2) / ADC_SAMPLES;
}

uint16_t toMillivolts(uint16_t adc) {
  return ((uint32_t)adc * ADC_REFERENCE_MV + 511) / 1023;
}

void printStatus() {
  const uint16_t a2 = readAnalogAverage(A2_SENSE_PIN);
  const uint16_t a3 = readAnalogAverage(A3_SENSE_PIN);

  Serial.print(F("OK D2="));
  Serial.print(digitalRead(D2_OUTPUT_PIN));
  Serial.print(F(" A2="));
  Serial.print(a2);
  Serial.print(',');
  Serial.print(toMillivolts(a2));
  Serial.print(F("mV D3="));
  Serial.print(digitalRead(D3_OUTPUT_PIN));
  Serial.print(F(" A3="));
  Serial.print(a3);
  Serial.print(',');
  Serial.print(toMillivolts(a3));
  Serial.println(F("mV REF=5000mV"));
}

void processCommand() {
  for (size_t index = 0; index < commandLength; ++index) {
    commandBuffer[index] = static_cast<char>(
        toupper(static_cast<unsigned char>(commandBuffer[index])));
  }
  commandBuffer[commandLength] = '\0';

  char *command = commandBuffer;
  while (*command == ' ' || *command == '\t') ++command;
  if (*command == '@') ++command;
  while (*command == ' ' || *command == '\t') ++command;

  char *verb = strtok(command, " \t");
  char *pinText = strtok(NULL, " \t");
  char *stateText = strtok(NULL, " \t");
  char *extra = strtok(NULL, " \t");

  if (verb != NULL && strcmp(verb, "READ") == 0 &&
      pinText == NULL && stateText == NULL && extra == NULL) {
    printStatus();
    return;
  }

  uint8_t pin;
  if (verb == NULL || strcmp(verb, "SET") != 0 ||
      pinText == NULL || stateText == NULL || extra != NULL ||
      (strcmp(pinText, "D2") != 0 && strcmp(pinText, "D3") != 0) ||
      (strcmp(stateText, "0") != 0 && strcmp(stateText, "1") != 0)) {
    Serial.println(F("ERR|COMMAND|USE_SET_D2_D3_OR_READ"));
    return;
  }

  pin = strcmp(pinText, "D2") == 0 ? D2_OUTPUT_PIN : D3_OUTPUT_PIN;
  digitalWrite(pin, stateText[0] == '1' ? HIGH : LOW);
  delay(2);
  printStatus();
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
  digitalWrite(D2_OUTPUT_PIN, HIGH);
  digitalWrite(D3_OUTPUT_PIN, HIGH);
  pinMode(D2_OUTPUT_PIN, OUTPUT);
  pinMode(D3_OUTPUT_PIN, OUTPUT);
  pinMode(A2_SENSE_PIN, INPUT);
  pinMode(A3_SENSE_PIN, INPUT);
  analogReference(DEFAULT);
  ADCSRA = _BV(ADEN) | _BV(ADPS2) | _BV(ADPS1) | _BV(ADPS0);
  Serial.begin(19200);
}

void loop() {
  readSerialCommands();
}
