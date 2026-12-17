// Small OLED screen: clock, date and room temperature when idle, and who is
// talking during a call.
#pragma once

enum DisplayMode {
  DISPLAY_IDLE,
  DISPLAY_TALKING,
  DISPLAY_RECEIVING,
  DISPLAY_MIC_RECORD,     // mic test: recording
  DISPLAY_MIC_PLAYBACK,   // mic test: playing back; caller holds the level, e.g. "Level 42%"
};

void displayBegin();
void displaySetEnabled(bool on);

// Force a full redraw on the next displayUpdate(), e.g. after the amp has
// switched on in case the noise upset the screen.
void displayRefresh();

// Room temperature from Home Assistant, e.g. "21.53". Anything that is not a
// number ("unavailable", "") hides the temperature.
void displaySetTemperature(const char *value);

// Call every loop. Redraws only when something on screen has changed, because
// a redraw takes about 30 ms.
void displayUpdate(DisplayMode mode, const char *caller);
