# Junkyard Plus RC set

Radio control on ESP32 modules, using the chip's own 2.4 GHz radio (ESP-NOW): no extra radio chip, no router,
no Wi-Fi network. Measured range 200 - 300 m with the modules' PCB antennas: park flyers and indoor models.

The full technical description is in `docs/Junkyard_Plus_Technical_Description.docx`.

## System

| Unit | What it does |
|---|---|
| Receiver | Servo outputs, failsafe, telemetry back to the transmitter. S.BUS out on the ESP32-DevKitC |
| RF module | Connects to any transmitter or encoder with a PPM output and sends its channels |
| RF encoder | Complete transmitter electronics: sticks, knobs and switches read directly |

## Firmware

Three sets. Both ends of a link must run the same set.

| Set | Sketches | Channels | Link |
|---|---|---|---|
| Simple | `JunkyardTX`, `JunkyardRX` | 4 | one channel, selected with the button |
| Plus | `JunkyardPlusTX`, `JunkyardPlusRX` | 8 | one channel, selected with the button |
| Hop | `JunkyardHopTX`, `JunkyardHopRX` | 8 | three channels in turn; the receiver changes channel by itself |

Plus and Hop add dual rates, expo, sub-trim, elevon / V-tail mixing, throttle cut, telemetry (link quality and
receiver battery), S.BUS out, a failsafe choice, transmit power and long range mode. All settings are `#define`
lines at the top of the sketches. Each set has one shared header file, the same in both of its folders.

## Hardware

| Board | Use |
|---|---|
| Junkyard receiver board (`hardware/Junkyard_RX`) | Receiver, 8 servos. Also RF module with `RF_MODULE_BOARD 1` |
| Junkyard RF encoder board (`hardware/Junkyard_TX`) | RF encoder: 4 sticks, 2 knobs, 2 switches |
| ESP32-DevKitC (WROOM-32E) | RF module or receiver, without a custom board |
| diymore ESP-M (ESP8285) | Receiver option: 6 servos, or 8 with `ESP_M_SERVOS 8` |

The boards are 25 x 29 mm, 4 layers, with KiCad 10 projects and JLCPCB BOM and placement files. See
`hardware/README.md`.

## Arduino IDE

| Board | Package (Boards Manager) | Tools - Board |
|---|---|---|
| Junkyard boards, ESP32-DevKitC | esp32 by Espressif Systems | ESP32 Dev Module |
| diymore ESP-M | esp8266 by ESP8266 Community | DOIT ESP-Mx DevKit (ESP8285) |

Additional boards manager URLs (File - Preferences), separated by a comma:

    https://raw.githubusercontent.com/espressif/arduino-esp32/gh-pages/package_esp32_index.json
    https://arduino.esp8266.com/stable/package_esp8266com_index.json

No libraries to install. Open a sketch, choose board and port, press Upload. Serial Monitor at 115200.

On the ESP32-DevKitC, add this line above the `#include` line of the sketch, so the Boot button is the bind
button, and fit a LED with 330 ohm from IO21 to GND:

    #define PIN_BUTTON 0

For an RF module, set `#define RF_MODULE_BOARD 1` in the transmitter sketch. PPM goes to IO27 (3.3 V level; a
5 V PPM through a Schottky diode, cathode towards the encoder).

## Use

1. **Bind.** Receiver: switch on and press its button within 2 seconds (a new receiver binds by itself). The LED
   flickers. Transmitter: switch on and press its button within 2 seconds. Both LEDs steady: bound.
2. **Channel** (Simple and Plus). Short press with the throttle at low: channel A, B or C (Wi-Fi 1, 6, 11). The
   receiver follows. Hop needs no channel setting.
3. **Safety.** Throttle is sent as low until the throttle input has been at low once. After 0.5 s without
   packets the receiver sets throttle low and centres the rest (or holds, if chosen).

## Ready-to-flash firmware

No Arduino IDE needed: download a `.bin` file from the
[Releases](https://github.com/2B-Tobe/junkyard-plus-rc/releases) page and flash it from the browser.

1. Open https://espressif.github.io/esptool-js/ in Chrome or Edge.
2. Baud rate 921600 (115200 if it fails), click **Connect** and choose the board's COM port.
3. Flash address **0x0**, choose the `.bin` file, click **Program**.
4. Press EN/reset or switch the board off and on.

There is one file per set, board and role; the release page explains the names. Full procedure, also for
making new files after a code change: `docs/Junkyard_Firmware.pdf`. Boards without USB (the
Junkyard receiver board) need a 3.3 V USB-serial adapter on J1 (TX to RX, RX to TX, GND) and BOOT held while
switching on. Other settings, such as long range mode, need the sketch and the Arduino IDE.
The files are built by GitHub Actions from `tools/variants.txt` with `tools/build_firmware.sh`.

## Documents

| File | Content |
|---|---|
| `docs/Junkyard_Plus_Technical_Description.pdf` | Technical description |
| `docs/Junkyard_Bench_Set.pdf` | Step-by-step set-up: encoder, ESP32-DevKitC RF module, receiver |
| `docs/Junkyard_RC_Set.pdf` | Simple set |
| `docs/Junkyard_RC_Plus.pdf` | Plus set: settings and first test |
| `docs/Junkyard_Encoder_Board.pdf` | RF encoder board: build and use |
| `docs/Junkyard_Receiver_Board.pdf` | Receiver board: build and use, also as RF module |
| `docs/Junkyard_Dev_Boards.pdf` | Running the set on development boards |
| `docs/Junkyard_Firmware.pdf` | Flashing the ready-made files, and making new ones after a code change |

Each document is also in `docs/` as a Word file (`.docx`) for editing. GitHub shows the PDF files in the
browser; the Word files have to be downloaded.

## Disclaimer

A hobby project to play and learn with, shared as it is, without warranty. Radio control can hurt people and
damage property: do a failsafe and range check before every use. Not certified (CE, UKCA, FCC); whoever builds
and uses a set is responsible for the radio rules where it is used. Not affiliated with Espressif or any other
maker named here.

## Credits

- All members of Mode_Zero, for the inspiration, ideas and discussions behind this project.
- Espressif, for the ESP32 and ESP8266 Arduino cores and ESP-NOW.
- KiCad, used for the schematics and boards.

## Licence

Copyright (C) 2026 Tobe (2B-Tobe). GNU General Public License, version 3 or later. See `LICENSE`.
