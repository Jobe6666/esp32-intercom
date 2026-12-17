// Settings shared by every intercom unit. WiFi and MQTT logins live in secrets.h.
#pragma once

// ---- Your WiFi and MQTT logins: copy secrets.example.h to secrets.h and fill it in ----
#include "secrets.h"

// ---- Audio tuning ----
// Mic gain: lower number = louder (each step doubles the level). 11-14 is sensible.
#define MIC_SHIFT 14   // 14 suits SPEAKER_BOOST 4; each step up halves the mic level
// If the mic is silent, change LEFT to RIGHT (some board/core combos swap channels).
#ifndef MIC_CHANNEL
#define MIC_CHANNEL I2S_CHANNEL_FMT_ONLY_RIGHT
#endif
// Speaker volume used until you change it from Home Assistant (0-100).
#define DEFAULT_VOLUME 70
#define SPEAKER_BOOST  4.0   // extra loudness for the speaker; lower it if calls distort

// ---- Screen ----
#define HAS_DISPLAY     1   // 0 if no screen is fitted
#define DISPLAY_SSD1306 0   // 0 = SH1106 (most 1.3" screens), 1 = SSD1306 (most 0.96" screens)
#define IDLE_BRIGHTNESS 40  // 0-255, brightness while showing the clock (full during calls)
#define CLOCK_24H       0   // 1 for a 24-hour clock
// Time zone, POSIX format. Perth: "AWST-8"
// Sydney/Melbourne: "AEST-10AEDT,M10.1.0,M4.1.0/3"   Brisbane: "AEST-10"
// Adelaide: "ACST-9:30ACDT,M10.1.0,M4.1.0/3"
#define TIMEZONE "AWST-8"

// ---- Pins ----
#if CONFIG_IDF_TARGET_ESP32S3
  // ESP32-S3 dev board
  #define PIN_MIC_SCK  4
  #define PIN_MIC_WS   5
  #define PIN_MIC_SD   6
  #define PIN_AMP_BCLK 15
  #define PIN_AMP_LRC  16
  #define PIN_AMP_DIN  7
  #define PIN_AMP_SD   17   // amp on/off; leave unconnected if not wired
  #define PIN_BUTTON   10
  #define PIN_OLED_SDA 8
  #define PIN_OLED_SCL 9
#else
  // Classic ESP32 dev board (matches the wiring diagram)
  #define PIN_MIC_SCK  32
  #define PIN_MIC_WS   25
  #define PIN_MIC_SD   33
  #define PIN_AMP_BCLK 26
  #define PIN_AMP_LRC  27
  #define PIN_AMP_DIN  22
  #define PIN_AMP_SD   17   // amp on/off; leave unconnected if not wired
  #define PIN_BUTTON   4
  #define PIN_OLED_SDA 21
  #define PIN_OLED_SCL 23
#endif
