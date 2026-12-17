# ESP32 intercom: wiring checklist (per unit)

Source: README.md and include/config.h. Pins shown are for a classic ESP32 dev board.
If you have ESP32-S3 boards, use the S3 column in the README instead.

## Parts per unit
- ESP32 dev board
- I2S microphone module (e.g. INMP441 style)
- I2S amplifier module with a speaker
- Push button
- Small OLED screen (SH1106 1.3" or SSD1306 0.96")
- Jumper wires, and a USB cable for flashing

## Wiring (classic ESP32)

Give every module its own GND wire to a GND pin on the ESP32 rather than
chaining grounds from one module to the next. A single poor ground joint
otherwise upsets the button, screen and mic all at once.

Microphone
- VDD to 3V3
- GND and L/R to GND
- SCK to GPIO 32
- WS to GPIO 25
- SD to GPIO 33

Amplifier
- VIN to 5V
- GND to GND
- BCLK to GPIO 26
- LRC to GPIO 27
- DIN to GPIO 22
- SD to GPIO 17 (switches the amp off when idle; stops buzzing)
- GAIN: leave unconnected

Button
- One side to GPIO 4
- Other side to GND

Screen
- VCC to 3V3
- GND to GND
- SCL to GPIO 23
- SDA to GPIO 21

Check the labels printed on the screen, since pin order varies between screens.

## Troubleshooting quick reference
- Mic silent (mic test reads 0): switch that unit to the other channel with MIC_CHANNEL in platformio.ini (see README), and check L/R is on GND.
- Voice quiet or distorted: change MIC_SHIFT in config.h (lower is louder).
- No speaker sound: check amp is on 5V and its SD wire goes to GPIO 17.
- Screen blank: check SDA/SCL aren't swapped and VCC is on 3V3; try DISPLAY_SSD1306.
