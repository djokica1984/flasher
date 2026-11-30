#pragma once

#define WIFI_SETUP_AP_NAME "Andruino-Setup"

#define MQTT_DEVICE_ID "actuator-node-1"
#define MQTT_CLIENT_ID "andruino-actuator-node-1"
#define MQTT_BROKER_HOST "broker.example.net"
#define MQTT_BROKER_PORT 8883
#define MQTT_USERNAME "replace-with-device-username"
#define MQTT_PASSWORD "replace-with-device-password"

#define MQTT_ROOT_CA_PEM \
  "-----BEGIN CERTIFICATE-----\n" \
  "Replace this line with the broker's trusted root CA certificate.\n" \
  "-----END CERTIFICATE-----\n"
