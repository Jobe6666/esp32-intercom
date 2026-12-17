# ESP32 intercom: wiring diagram (classic ESP32 dev board)

Pins taken from wiring-checklist.md, which in turn comes from include/config.h. Check the labels on your own modules before wiring.

```
                       ESP32 DEV BOARD
              +-------------------------------+
              |                               |
   MICROPHONE |  3V3 ----------------------+  |
   (I2S, e.g. |                            |  |
    INMP441)  |  GND ----------------+     |  |
              |                      |     |  |
   VDD -------+----------------------+-----+--+  <- VDD to 3V3
   GND/LR ----+----------------------+          <- GND and L/R to GND
   SCK  ------|-- GPIO 32                       
   WS   ------|-- GPIO 25                       
   SD   ------|-- GPIO 33                       
              |                               |
   AMPLIFIER  |  5V  ------> VIN               |
   (I2S, with |  GND ------> GND               |
    speaker)  |  GPIO 26 --> BCLK              |
              |  GPIO 27 --> LRC               |
              |  GPIO 22 --> DIN               |
              |                               |
   BUTTON     |  GPIO 4  ----+                 |
              |              |  push button    |
              |  GND  -------+                 |
              |                               |
   OLED       |  3V3 ------> VCC               |
   SH1106 or  |  GND ------> GND               |
   SSD1306    |  GPIO 23 --> SCL               |
              |  GPIO 21 --> SDA               |
              +-------------------------------+
```

## Connection list

| Part | Module pin | ESP32 pin |
|------|-----------|-----------|
| Microphone | VDD | 3V3 |
| Microphone | GND | GND |
| Microphone | L/R | GND |
| Microphone | SCK | GPIO 32 |
| Microphone | WS | GPIO 25 |
| Microphone | SD | GPIO 33 |
| Amplifier | VIN | 5V |
| Amplifier | GND | GND |
| Amplifier | BCLK | GPIO 26 |
| Amplifier | LRC | GPIO 27 |
| Amplifier | DIN | GPIO 22 |
| Button | one side | GPIO 4 |
| Button | other side | GND |
| Screen | VCC | 3V3 |
| Screen | GND | GND |
| Screen | SCL | GPIO 23 |
| Screen | SDA | GPIO 21 |

## Notes

- The microphone and screen run on 3.3 V, and the amplifier runs on 5 V.
- Check the labels printed on the screen, since pin order varies between screens.
- For ESP32-S3 boards, use the S3 column in the README instead.
