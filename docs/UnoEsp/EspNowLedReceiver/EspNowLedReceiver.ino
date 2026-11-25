#include <ESP8266WiFi.h>

extern "C" {
#include <espnow.h>
#include <user_interface.h>
}

const uint8_t LED_PIN = 2;
const uint8_t ESP_NOW_CHANNEL = 1;
const uint8_t PACKET_MAGIC = 0xA7;
const uint8_t COMMAND_OFF = 0;
const uint8_t COMMAND_ON = 1;
const uint8_t COMMAND_BLINK = 2;

enum class LedMode : uint8_t {
  Off,
  On,
  Blink
};

volatile bool commandPending = false;
volatile uint8_t pendingCommand = COMMAND_OFF;
volatile uint8_t pendingFrequencyDeciHz = 0;

LedMode ledMode = LedMode::Off;
bool ledIsOn = false;
uint32_t blinkHalfPeriodMs = 500;
uint32_t lastBlinkToggleMs = 0;

void stopWithError() {
  while (true) {
    delay(1000);
  }
}

void setLed(bool on) {
  ledIsOn = on;
  digitalWrite(LED_PIN, on ? LOW : HIGH);
}

void onDataReceived(uint8_t* macAddress, uint8_t* data, uint8_t length) {
  (void)macAddress;
  if (length != 3 || data[0] != PACKET_MAGIC) {
    return;
  }

  const uint8_t command = data[1];
  const uint8_t frequencyDeciHz = data[2];
  if (command > COMMAND_BLINK ||
      (command == COMMAND_BLINK &&
       (frequencyDeciHz < 1 || frequencyDeciHz > 200))) {
    return;
  }

  pendingCommand = command;
  pendingFrequencyDeciHz = frequencyDeciHz;
  commandPending = true;
}

void applyPendingCommand() {
  if (!commandPending) {
    return;
  }

  noInterrupts();
  const uint8_t command = pendingCommand;
  const uint8_t frequencyDeciHz = pendingFrequencyDeciHz;
  commandPending = false;
  interrupts();

  if (command == COMMAND_OFF) {
    ledMode = LedMode::Off;
    setLed(false);
  } else if (command == COMMAND_ON) {
    ledMode = LedMode::On;
    setLed(true);
  } else if (command == COMMAND_BLINK) {
    blinkHalfPeriodMs = 5000UL / frequencyDeciHz;
    ledMode = LedMode::Blink;
    setLed(true);
    lastBlinkToggleMs = millis();
  }
}

void setup() {
  digitalWrite(LED_PIN, HIGH);
  pinMode(LED_PIN, OUTPUT);
  setLed(false);

  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
  if (!wifi_set_channel(ESP_NOW_CHANNEL)) {
    stopWithError();
  }
  if (esp_now_init() != 0) {
    stopWithError();
  }
  if (esp_now_set_self_role(ESP_NOW_ROLE_SLAVE) != 0) {
    stopWithError();
  }
  if (esp_now_register_recv_cb(onDataReceived) != 0) {
    stopWithError();
  }
}

void loop() {
  applyPendingCommand();

  if (ledMode == LedMode::Blink) {
    const uint32_t now = millis();
    if (static_cast<uint32_t>(now - lastBlinkToggleMs) >=
        blinkHalfPeriodMs) {
      lastBlinkToggleMs = now;
      setLed(!ledIsOn);
    }
  }
}
