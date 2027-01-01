# Boards

| Folder | Board |
|---|---|
| `Junkyard_RX` | Receiver: 8 servo headers, battery header, programming header |
| `Junkyard_TX` | RF encoder: 4 stick pots, 2 aux knobs, 2 switches, button and power headers |
| `Junkyard.pretty` | Module footprint used by both boards |

Open in KiCad 10: File - Open Project - `Junkyard_RX\Junkyard_RX.kicad_pro` (or the TX one).

## Files

| File | Content |
|---|---|
| `*.kicad_sch` | Schematic. Parts carry the JLCPCB number (field `LCSC`) |
| `*.kicad_pcb` | Routed board |
| `*.kicad_pro`, `fp-lib-table` | Project with design rules and net classes, and the `Junkyard` footprint library |
| `*_BOM_JLCPCB.csv` | Parts list for JLCPCB assembly. Module and pin headers are not included: hand-soldered |
| `*-all-pos.csv` | Placement file for JLCPCB assembly, top side |
| `Junkyard_TX_schematic.pdf` | RF encoder schematic |

## Board data (both boards)

| Item | Value |
|---|---|
| Size | 25 x 29 mm, 1.5 mm corner radius |
| PCB | 4 layers, 1.2 mm, JLCPCB stackup JLC04121H-7628, ENIG |
| Layers | F.Cu signals + GND, In1.Cu GND, In2.Cu 3.3 V, B.Cu module + GND |
| Module | ESP32-WROOM-32E-N4 (C701341), or ESP32-WROOM-32UE-N4 (C701344) for an external antenna, on the back |
| Module ground pad | Plated 1.2 mm hole with a 3.5 mm copper ring on top: soldered from the top |
| Antenna | The 32E antenna overhangs the top edge by 6.3 mm: keep that area free |
| Supply | 4.5 - 12 V. AO3401A reverse-polarity protection, SPX3819 3.3 V regulator |
| Programming | J1: 1 TX, 2 RX, 3 GND to a 3.3 V USB-serial adapter. Hold BOOT (SW1) while switching on to upload |
| LEDs | D1 = 3.3 V present, D2 on IO21 = link and bind state |

## Header strip

Rows from the top: S (signal), + , - .

Receiver:

| Header | Function | Pin 1 | Pin 2 | Pin 3 |
|---|---|---|---|---|
| J2 - J9 | Servos 1 - 8 | IO16, IO17, IO18, IO19, IO22, IO25, IO26, IO27 | battery + | GND |
| J11 | Battery | bind input (IO23): plug or push button to GND | battery + | GND |

Servo header 8 (J9) has 1 k in series and a BAT54WS clamp to 3.3 V, so it takes a 5 V PPM when the board runs as
an RF module (`RF_MODULE_BOARD 1` in the transmitter sketch): PPM to J9 pin 1, supply to any + and -, bind plug or
button on J11.

RF encoder:

| Header | Function | Pin 1 | Pin 2 | Pin 3 |
|---|---|---|---|---|
| J2 - J5 | Stick pots: aileron, elevator, throttle, rudder | wiper (IO32, IO33, IO34, IO35) | pot supply | GND |
| J6, J7 | Aux knobs | wiper (IO36, IO39) | pot supply | GND |
| J8, J9 | Switch A (channel 7), switch B (channel 8) | IO26, IO13 | pot supply | GND |
| J10 | Button (2 pins) | IO23 | GND | |
| J11 | Power | GND | battery +, 4.5 - 12 V | GND |

- A pot goes with its ends on pins 2 and 3 and its wiper on pin 1. A switch goes between pin 1 and pin 3.
- The pot supply is 3.3 V through a BAT54WS (about 3.05 V). Each wiper has 10 k in series and 100 nF to GND. A
  battery plugged into a pot or switch header by mistake (up to 12 V, either polarity) cannot reach the 3.3 V rail.
- J11 has GND on both outer pins: a battery lead fits either way round.
- The rate switch (IO14) and the PPM mode jumper (IO25) have no header: the sketch then runs high rates and reads
  the sticks.

## Ordering at JLCPCB

1. KiCad: File - Fabrication Outputs - Gerbers. Layers: F.Cu, In1.Cu, In2.Cu, B.Cu, F.Paste, F.Silkscreen,
   B.Silkscreen, F.Mask, B.Mask, Edge.Cuts. Plot.
2. Same window: Generate Drill Files, Excellon, millimetres.
3. Zip the output folder and upload it. Board: 4 layers, 1.2 mm, ENIG, stackup JLC04121H-7628.
4. Assembly: top side. Upload the `*_BOM_JLCPCB.csv` and `*-all-pos.csv` of the board. In the part preview, check
   the direction of the LEDs, Q1, U3, the diodes and SW1.

## Assembly by hand

1. Tin the module's ground pad lightly and the board's ground pad under it.
2. Place the module on the back, line it up, tack two corner pads, solder the edge pads.
3. Turn the board over. Heat the copper ring round the ground hole and feed solder into the hole until it flows
   through to the ground pad.
4. Solder the pin headers.
