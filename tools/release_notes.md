Ready-to-flash firmware for the Junkyard Plus RC set. No Arduino IDE needed.

**Flashing**
1. Open https://espressif.github.io/esptool-js/ in Chrome or Edge.
2. Baud rate 921600 (115200 if it fails), click **Connect** and choose the board's COM port.
3. Flash address **0x0**, choose the .bin file, click **Program**.
4. Press EN/reset or switch the board off and on.

Use the same set (Simple, Plus or Hop) on the transmitter and the receiver, then bind them.

**Which file**

| In the name | Board |
|---|---|
| `EncoderBoard` | Junkyard RF encoder board: sticks, or PPM with the jumper on IO25 |
| `RXboard` | Junkyard receiver board |
| `RXboard-RFmodule` | Junkyard receiver board used as RF module: PPM in on servo header 8 |
| `DevKitC-sticks` | ESP32-DevKitC with pots on 32–35; bind = BOOT button |
| `DevKitC` / `DevKitC-RFmodule` | ESP32-DevKitC; bind = BOOT button, LED on IO21 |
| `DevKitV1` / `DevKitV1-RFmodule` | DOIT ESP32 DevKit V1; bind = BOOT button, blue LED |
| `ESP-M` | diymore / DOIT ESP-M (ESP8285); PPM only on the TX |

RF module = PPM in on IO27 (D5 on the ESP-M). Long range mode is not in these files: build it from the sketch.
`SHA256SUMS.txt` holds the checksums.
