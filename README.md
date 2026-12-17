# ESP32 intercom

Push-to-talk intercom between rooms. Audio stays on your local network and goes
directly between units. Home Assistant sees each unit as a device over MQTT.

## How it behaves

- Hold the button: both units play a short chime, then your voice comes out of
  every other unit. Start speaking after the chime.
- Release the button to listen. Only one side talks at a time.
- If Home Assistant or the MQTT broker is down, the intercom still works. The
  units fall back to broadcasting on the network.

## Before you start

Home Assistant needs the **Mosquitto broker** add-on and the **MQTT**
integration. Create a Home Assistant user for the intercoms to log in with.

## Wiring (same for every unit)

| Module pin | Classic ESP32 | ESP32-S3 |
|---|---|---|
| Mic VDD | 3V3 | 3V3 |
| Mic GND and L/R | GND | GND |
| Mic SCK | GPIO 32 | GPIO 4 |
| Mic WS | GPIO 25 | GPIO 5 |
| Mic SD | GPIO 33 | GPIO 6 |
| Amp VIN | 5V | 5V |
| Amp GND | GND | GND |
| Amp BCLK | GPIO 26 | GPIO 15 |
| Amp LRC | GPIO 27 | GPIO 16 |
| Amp DIN | GPIO 22 | GPIO 7 |
| Amp SD (optional) | GPIO 17 | GPIO 17 |
| Button | GPIO 4 to GND | GPIO 10 to GND |
| Screen VCC | 3V3 | 3V3 |
| Screen GND | GND | GND |
| Screen SCL | GPIO 23 | GPIO 9 |
| Screen SDA | GPIO 21 | GPIO 8 |

Screens differ in pin order (some have GND first, some VCC first), so go by
the labels printed on the screen.

The amp SD wire lets the firmware switch the amp off when nothing is
playing, which stops any hum or buzz between calls. Without it the amp
stays on all the time and everything else works the same.

Pins can be changed in `include/config.h`.

## Setup

1. Copy `include/secrets.example.h` to `include/secrets.h` and fill in your
   WiFi name and password, the Home Assistant IP address, and the MQTT
   login. `secrets.h` is in `.gitignore`, so it is never committed. Other
   settings (volume, screen, pins) are in `include/config.h`.
2. If you bought ESP32-S3 boards, change `board` in `platformio.ini` to
   `esp32-s3-devkitc-1`.
3. Plug in the first unit by USB and flash it:

   ```bash
   pio run -e office -t upload
   ```

4. Plug in the second unit and flash it:

   ```bash
   pio run -e lounge -t upload
   ```

5. In Home Assistant, open Settings > Devices & services > MQTT. "Office
   Intercom" and "Lounge Intercom" appear on their own.

To watch a unit's log over USB:

```bash
pio device monitor
```

## Home Assistant entities (per unit)

| Entity | Type | Use |
|---|---|---|
| Talking | binary sensor | On while the button is held |
| Receiving | binary sensor | On while audio is playing |
| Do not disturb | switch | Silences incoming calls |
| Volume | number | Speaker volume, 0-100 |
| Chime | button | Plays the chime on that unit, for automations |
| Screen | switch | Turns the screen off, e.g. overnight in the bedroom |
| Caller name | text | Name other units show when this one talks, e.g. "Alex" |

Volume, do not disturb, screen and caller name are remembered across power cuts.

## The screen

When idle it shows the time, date and room temperature. During a call it
shows "Voice coming from" and the caller name of the unit that's talking.
The caller name defaults to the room ("Office") and can be changed from
Home Assistant without reflashing.

The time and temperature come from Home Assistant, so add the automations in
`home-assistant/intercom-automations.yaml` (instructions are in the file).
Until the clock automation runs, the screen shows "Waiting for time".

Screen settings are in `include/config.h`: brightness, 12 or 24 hour clock,
time zone, and the screen type (SH1106 for most 1.3" screens, SSD1306 for
most 0.96" ones).

## Testing a single unit

You don't need a second unit to check the mic and speaker.

- **Mic:** press the unit's **Mic test** button in Home Assistant (under
  Diagnostic on the device page). After the chime, speak for 3 seconds. The
  unit then plays the recording back and shows the mic level. "No sound from
  mic" means the mic isn't heard; see Troubleshooting. Aim for a level of about
  30-80% when speaking at normal volume from arm's length.
- **Receiving:** send audio from your PC as if another unit were calling:

  ```bash
  python tools/send_test_audio.py 192.168.0.51 --say "Dinner is ready"
  ```

  Use the unit's IP address (it's in the log, or in your router). The
  screen shows "Voice coming from Another room".

## Cases (3D printed)

Two designs in `case/`, both OpenSCAD files with ready-made STLs. Component
sizes in the `.scad` files are estimates: measure your parts and re-export if
they differ (open the file in OpenSCAD, set `part`, then File > Export).

| Case | Files | Notes |
|---|---|---|
| Wall mount, 86 x 140 x 47 mm | `intercom-shell.stl`, `intercom-back.stl` | Hangs on two screws (keyholes). Shell prints face down. |
| Desk, 120 x 75 x 87 mm | `intercom-desk-shell.stl`, `intercom-desk-base.stl` | Front leans back 30°. Shell prints upside down (flat top on the bed). USB cable exits the right side. |

Both need 4 x M3 x 10 countersunk screws and no supports. The desk case also
takes four 10 mm stick-on rubber feet. The ESP32 sits upside down on a small
pad (foam tape) with its USB socket against the cable slot.

## Adding the bedroom unit

Build a third unit with the same wiring and flash it:

```bash
pio run -e bedroom -t upload
```

It finds the others by itself. A call goes to every other unit. For more rooms,
copy an `[env:...]` block in `platformio.ini` and give it a new `UNIT_ID`.

## Troubleshooting

- **Mic is silent (mic test reads 0):** the mic is on the other I2S channel.
  For that unit only, add `-DMIC_CHANNEL=I2S_CHANNEL_FMT_ONLY_LEFT` (or
  `_RIGHT`) to its `build_flags` in `platformio.ini`, as the lounge unit
  does. The default in `config.h` is `ONLY_RIGHT`. Also check the mic's L/R
  pin is connected, not left floating.
- **Voice too quiet or distorted:** change `MIC_SHIFT` in `config.h`. A lower
  number is louder.
- **Speaker too quiet at volume 100, or distorted on loud calls:** change
  `SPEAKER_BOOST` in `config.h` (4.0 by default).
- **Board keeps restarting with "flash read err" in the log:** a wire is on
  GPIO 12 or on one of the flash pins (CLK, SD0-SD3, CMD). Nothing should be
  connected to those.
- **No sound at all from the speaker:** check the amp is on 5V. On some amp
  boards the SD pin must be tied to 3V3 to enable it.
- **Buzzing from the speaker when idle:** wire the amp's SD pin to GPIO 17.
  If it buzzes during calls too, check the amp wires are pushed fully on and
  run the speaker wires away from the ESP32's antenna end.
- **Screen stays blank:** check SDA and SCL aren't swapped, and that VCC is on
  3V3. If it shows garbage or is shifted sideways, change `DISPLAY_SSD1306`
  in `config.h`.
- **Unit never appears in Home Assistant:** check the MQTT login in `secrets.h`
  and watch the log with `pio device monitor`.

## Licence

MIT. See [LICENSE](LICENSE). The firmware, case designs and tools are free to
use, change and share, as long as the copyright notice stays with them.
