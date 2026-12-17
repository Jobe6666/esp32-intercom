// Your WiFi and MQTT logins. Copy this file to secrets.h (same folder) and
// fill it in. secrets.h is listed in .gitignore so it never gets uploaded.
#pragma once

// ---- Your WiFi ----
#define WIFI_SSID     "your-wifi-name"
#define WIFI_PASSWORD "your-wifi-password"

// ---- Your Home Assistant MQTT broker (Mosquitto add-on) ----
#define MQTT_HOST     "192.168.0.10"     // Home Assistant's IP address
#define MQTT_PORT     1883
#define MQTT_USER     "intercom"         // a Home Assistant user for the intercoms
#define MQTT_PASSWORD "your-mqtt-password"
