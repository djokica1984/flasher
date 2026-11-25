#include <SoftwareSerial.h>

// UNO D10 receives ESP TX; UNO D11 sends to ESP RX.
// Keep this link at 9600 baud: SoftwareSerial at 115200 baud is unreliable
// on the ATmega328P and can corrupt the ESP8266 bootloader traffic.
const uint32_t BRIDGE_BAUD = 9600;
const uint8_t ESP_IO0_PIN = 6;
const uint8_t ESP_IO2_PIN = 7;

SoftwareSerial espSerial(10, 11); // RX, TX

void setup() {
  // Set the strap-control pins HIGH before enabling their outputs so the
  // ESP-01S is not held in download mode during normal startup.
  digitalWrite(ESP_IO0_PIN, HIGH);
  digitalWrite(ESP_IO2_PIN, HIGH);
  pinMode(ESP_IO0_PIN, OUTPUT);
  pinMode(ESP_IO2_PIN, OUTPUT);

  Serial.begin(BRIDGE_BAUD);
  espSerial.begin(BRIDGE_BAUD);
}

void loop() {
  if (Serial.available() > 0) {
    espSerial.write(Serial.read());
  }

  if (espSerial.available() > 0) {
    Serial.write(espSerial.read());
  }
}

/*
  Flash-mode sequence:
  1. Disconnect the D6-to-IO0 wire before grounding IO0. D6 is HIGH during
     normal operation; grounding IO0 while D6 is connected would short an
     output to ground.
  2. Hold ESP IO0 LOW, reset/power-cycle the ESP-01S, then release IO0.
     Keep IO2 HIGH during reset. The ESP8266 boot ROM is now in download mode.
  3. Flash over the UNO's USB COM port, then remove the IO0 ground.
  4. Reconnect D6 to IO0 and reset/power-cycle the ESP-01S for normal boot.

  This sketch uses SoftwareSerial on D10/D11 so the UNO's USB hardware Serial
  remains connected to the PC. An alternative is to hold the UNO in reset
  (RST tied to GND) and use D0/D1 directly, but then this bridge sketch does
  not run and the USB-serial adapter directly serves the ESP.

  Optional manual pin helpers (do not parse commands from the data stream;
  that could corrupt binary esptool traffic):
    digitalWrite(ESP_IO0_PIN, LOW);  // Select download mode before ESP reset
    digitalWrite(ESP_IO0_PIN, HIGH); // Normal boot strap
    digitalWrite(ESP_IO2_PIN, HIGH); // Required HIGH strap for ESP-01S
  To use these helpers, temporarily add the desired call in setup(), upload
  the bridge sketch, and reset the ESP. The IO0 disconnect warning above
  still applies when grounding IO0 externally.
*/
