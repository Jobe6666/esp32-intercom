#include "display.h"
#include "config.h"

#if HAS_DISPLAY

#include <Arduino.h>
#include <U8g2lib.h>
#include <Wire.h>
#include <math.h>
#include <time.h>

#if DISPLAY_SSD1306
static U8G2_SSD1306_128X64_NONAME_F_HW_I2C oled(U8G2_R0, U8X8_PIN_NONE, PIN_OLED_SCL, PIN_OLED_SDA);
#else
static U8G2_SH1106_128X64_NONAME_F_HW_I2C oled(U8G2_R0, U8X8_PIN_NONE, PIN_OLED_SCL, PIN_OLED_SDA);
#endif

static const int WIDTH = 128;

static bool        enabled     = true;
static bool        dirty       = true;
static DisplayMode shownMode   = DISPLAY_IDLE;
static char        shownCaller[48] = "";
static int         shownMinute = -2;
static char        temperature[16] = "";

static void drawCentered(const char *text, int baseline) {
  int x = (WIDTH - oled.getUTF8Width(text)) / 2;
  oled.drawUTF8(x < 0 ? 0 : x, baseline, text);
}

// Local time, or false if Home Assistant hasn't sent the time yet.
static bool localNow(struct tm *t) {
  time_t now = time(nullptr);
  if (now < 1700000000) return false;
  localtime_r(&now, t);
  return true;
}

static void drawIdle(const struct tm *t, bool haveTime) {
  // Move everything by a pixel or two each minute so the clock doesn't burn in.
  int m = shownMinute < 0 ? 0 : shownMinute;
  int dx = m % 4;
  int dy = (m / 4) % 3;

  oled.setFont(u8g2_font_6x12_tf);
  if (haveTime) {
    char date[24];
    strftime(date, sizeof(date), "%a %e %b", t);
    oled.drawUTF8(dx, 10 + dy, date);
  }
  if (temperature[0]) {
    oled.drawUTF8(WIDTH - 4 - oled.getUTF8Width(temperature) + dx, 10 + dy, temperature);
  }

  if (!haveTime) {
    drawCentered("Waiting for time", 40 + dy);
    return;
  }

  char clock[8];
  char suffix[4] = "";
#if CLOCK_24H
  snprintf(clock, sizeof(clock), "%02d:%02d", t->tm_hour, t->tm_min);
#else
  int hour = t->tm_hour % 12;
  snprintf(clock, sizeof(clock), "%d:%02d", hour == 0 ? 12 : hour, t->tm_min);
  strcpy(suffix, t->tm_hour < 12 ? "am" : "pm");
#endif
  oled.setFont(u8g2_font_logisoso28_tn);
  int clockWidth = oled.getStrWidth(clock);
  oled.setFont(u8g2_font_6x12_tf);
  int suffixWidth = suffix[0] ? oled.getStrWidth(suffix) + 2 : 0;
  int x = (WIDTH - 4 - clockWidth - suffixWidth) / 2 + dx;

  oled.setFont(u8g2_font_logisoso28_tn);
  oled.drawStr(x, 52 + dy, clock);
  if (suffix[0]) {
    oled.setFont(u8g2_font_6x12_tf);
    oled.drawStr(x + clockWidth + 2, 52 + dy, suffix);
  }
}

static void drawReceiving(const char *caller) {
  oled.setFont(u8g2_font_6x12_tf);
  drawCentered("Voice coming from", 14);

  // Largest font the name fits in.
  oled.setFont(u8g2_font_helvB18_tf);
  if (oled.getUTF8Width(caller) > WIDTH) oled.setFont(u8g2_font_helvB12_tf);
  if (oled.getUTF8Width(caller) > WIDTH) oled.setFont(u8g2_font_6x12_tf);
  drawCentered(caller, 48);
}

static void drawTalking() {
  oled.setFont(u8g2_font_helvB18_tf);
  drawCentered("Talking", 36);
  oled.setFont(u8g2_font_6x12_tf);
  drawCentered("Release to listen", 58);
}

static void drawMicTest(bool recording, const char *level) {
  oled.setFont(u8g2_font_6x12_tf);
  drawCentered("Mic test", 12);
  oled.setFont(u8g2_font_helvB12_tf);
  drawCentered(recording ? "Speak now" : "Playing back", 38);
  if (!recording) {
    oled.setFont(u8g2_font_6x12_tf);
    drawCentered(level, 58);
  }
}

// Log whether anything answers on the I2C bus, so a wiring fault shows up.
static void probeBus() {
  int found = 0;
  for (uint8_t addr = 1; addr < 127; addr++) {
    Wire.beginTransmission(addr);
    if (Wire.endTransmission() == 0) {
      Serial.printf("Screen check: device found at I2C address 0x%02X\n", addr);
      found++;
    }
  }
  if (!found) Serial.println("Screen check: NOTHING answers on SDA/SCL - check the screen wiring");
}

void displayBegin() {
  oled.setBusClock(400000);
  oled.begin();
  probeBus();
  uint32_t t = millis();
  oled.clearBuffer();
  oled.sendBuffer();
  Serial.printf("Screen check: a full redraw took %lu ms (normal is about 30)\n",
                (unsigned long)(millis() - t));
  oled.setContrast(IDLE_BRIGHTNESS);
  oled.clearBuffer();
  oled.setFont(u8g2_font_6x12_tf);
  drawCentered("Starting...", 36);
  oled.sendBuffer();
}

void displayRefresh() {
  dirty = true;
}

void displaySetEnabled(bool on) {
  enabled = on;
  oled.setPowerSave(on ? 0 : 1);
  dirty = true;
}

void displaySetTemperature(const char *value) {
  char next[16] = "";
  char *end;
  double celsius = strtod(value, &end);
  if (end != value && isfinite(celsius)) {
    snprintf(next, sizeof(next), "%.1f\xC2\xB0" "C", celsius);   // "21.5°C"
  }
  if (strcmp(next, temperature) != 0) {
    strcpy(temperature, next);
    dirty = true;
  }
}

void displayUpdate(DisplayMode mode, const char *caller) {
  if (!enabled) return;

  if (mode != shownMode) {
    shownMode = mode;
    dirty = true;
  }
  if (mode != DISPLAY_IDLE && strcmp(caller, shownCaller) != 0) {
    strlcpy(shownCaller, caller, sizeof(shownCaller));
    dirty = true;
  }

  struct tm t;
  bool haveTime = false;
  if (mode == DISPLAY_IDLE) {
    haveTime = localNow(&t);
    int minute = haveTime ? t.tm_hour * 60 + t.tm_min : -1;
    if (minute != shownMinute) {
      shownMinute = minute;
      dirty = true;
    }
  }
  if (!dirty) return;
  dirty = false;

  oled.setContrast(mode == DISPLAY_IDLE ? IDLE_BRIGHTNESS : 255);
  oled.clearBuffer();
  if (mode == DISPLAY_IDLE) drawIdle(&t, haveTime);
  else if (mode == DISPLAY_TALKING) drawTalking();
  else if (mode == DISPLAY_MIC_RECORD) drawMicTest(true, shownCaller);
  else if (mode == DISPLAY_MIC_PLAYBACK) drawMicTest(false, shownCaller);
  else drawReceiving(shownCaller);
  oled.sendBuffer();
}

#else   // no screen fitted

void displayBegin() {}
void displaySetEnabled(bool) {}
void displayRefresh() {}
void displaySetTemperature(const char *) {}
void displayUpdate(DisplayMode, const char *) {}

#endif
