#include <ESP8266WiFi.h>
#include <ESP8266WebServer.h>
#include <ctype.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "WifiCredentials.h"

const char* TOKEN_PLACEHOLDER = "REPLACE_WITH_A_RANDOM_TOKEN";

const uint8_t LED_PIN = 2;
const float MIN_BLINK_HZ = 0.1f;
const float MAX_BLINK_HZ = 20.0f;
const size_t MAX_COMMAND_LENGTH = 32;

ESP8266WebServer server(80);

enum class LedMode : uint8_t {
  Off,
  On,
  Blink
};

LedMode ledMode = LedMode::Off;
bool ledIsOn = false;
bool serverStarted = false;
uint32_t blinkHalfPeriodMs = 500;
uint32_t lastBlinkToggleMs = 0;

void setLed(bool on) {
  ledIsOn = on;
  digitalWrite(LED_PIN, on ? LOW : HIGH);
}

bool tokenIsConfigured() {
  return strcmp(COMMAND_TOKEN, TOKEN_PLACEHOLDER) != 0 &&
         strlen(COMMAND_TOKEN) >= 16;
}

void handleRoot() {
  server.send(200, "text/plain", "ESP-01S LED controller ready\n");
}

void handleCommand() {
  if (!tokenIsConfigured()) {
    server.send(503, "text/plain",
                "ERR set a unique COMMAND_TOKEN in the sketch\n");
    return;
  }

  if (!server.hasHeader("X-Command-Token") ||
      server.header("X-Command-Token") != COMMAND_TOKEN) {
    server.send(401, "text/plain", "ERR unauthorized\n");
    return;
  }

  if (!server.hasArg("command") ||
      server.arg("command").length() > MAX_COMMAND_LENGTH) {
    server.send(400, "text/plain",
                "ERR expected ON, OFF, or BLINK <Hz>\n");
    return;
  }

  String command = server.arg("command");
  command.trim();
  command.toUpperCase();

  if (command == "ON") {
    ledMode = LedMode::On;
    setLed(true);
    server.send(200, "text/plain", "OK ON\n");
    return;
  }

  if (command == "OFF") {
    ledMode = LedMode::Off;
    setLed(false);
    server.send(200, "text/plain", "OK OFF\n");
    return;
  }

  if (command.startsWith("BLINK ")) {
    String frequencyText = command.substring(6);
    frequencyText.trim();
    const char* frequencyStart = frequencyText.c_str();
    char* end = nullptr;
    const float frequencyHz = strtof(frequencyStart, &end);

    if (end != frequencyStart && *end == '\0' && isfinite(frequencyHz) &&
        frequencyHz >= MIN_BLINK_HZ && frequencyHz <= MAX_BLINK_HZ) {
      const uint8_t frequencyDeciHz =
          static_cast<uint8_t>(frequencyHz * 10.0f + 0.5f);
      blinkHalfPeriodMs = 5000UL / frequencyDeciHz;
      ledMode = LedMode::Blink;
      setLed(true);
      lastBlinkToggleMs = millis();
      server.send(200, "text/plain", "OK BLINK\n");
      return;
    }
  }

  server.send(400, "text/plain",
              "ERR use ON, OFF, or BLINK <Hz> (0.1-20)\n");
}

void startServerWhenConnected() {
  if (serverStarted || WiFi.status() != WL_CONNECTED) {
    return;
  }

  server.begin();
  serverStarted = true;
  Serial.print(F("Ready at http://"));
  Serial.print(WiFi.localIP());
  Serial.println(F("/"));
}

void setup() {
  digitalWrite(LED_PIN, HIGH);
  pinMode(LED_PIN, OUTPUT);
  setLed(false);

  Serial.begin(115200);
  Serial.println();
  Serial.println(F("ESP-01S Wi-Fi LED receiver starting"));

  WiFi.mode(WIFI_STA);
  WiFi.persistent(false);
  WiFi.setAutoReconnect(true);
  WiFi.hostname("esp01s-led");
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  server.collectHeaders("X-Command-Token");
  server.on("/", HTTP_GET, handleRoot);
  server.on("/command", HTTP_POST, handleCommand);

  const uint32_t connectStartedMs = millis();
  while (WiFi.status() != WL_CONNECTED &&
         static_cast<uint32_t>(millis() - connectStartedMs) < 15000UL) {
    delay(250);
  }

  if (WiFi.status() != WL_CONNECTED) {
    Serial.println(F("Wi-Fi not connected yet; retrying in background."));
  }
  startServerWhenConnected();
  if (!tokenIsConfigured()) {
    Serial.println(
        F("Set a unique COMMAND_TOKEN of at least 16 characters before use."));
  }
}

void loop() {
  startServerWhenConnected();
  if (serverStarted && WiFi.status() == WL_CONNECTED) {
    server.handleClient();
  }

  if (ledMode == LedMode::Blink) {
    const uint32_t now = millis();
    if (static_cast<uint32_t>(now - lastBlinkToggleMs) >=
        blinkHalfPeriodMs) {
      lastBlinkToggleMs = now;
      setLed(!ledIsOn);
    }
  }
}
