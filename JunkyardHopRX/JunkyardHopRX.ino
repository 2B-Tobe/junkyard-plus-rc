/*
 * Junkyard RC Set - Hop
 * Copyright (C) 2026 Tobe (2B-Tobe)
 * Inspired by the members of Mode_Zero.
 *
 * This program is free software: you can redistribute it and/or modify it under the terms of the GNU General
 * Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
 * option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the
 * implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License
 * (the file LICENSE) for more details.
 *
 * DISCLAIMER: a hobby project to play and learn with. Radio control can hurt people and damage property: you
 * build, change and use it at your own risk. Always check the failsafe and the range first. It is not certified
 * (CE, UKCA, FCC); whoever builds and uses it is responsible for the radio rules where it is used.
 */
/*
 * JunkyardHopRX - the receiver of the Hop set: the Plus receiver, listening on one of three channels and moving
 * to the next when it is disturbed. Everything else is as in JunkyardPlusRX.
 *
 * Runs on an ESP32 or on an ESP8266 / ESP8285 board. Works with JunkyardHopTX on either chip (not with the Plus or simple sets).
 * Arduino IDE board:  ESP32 Dev Module   or   DOIT ESP-Mx DevKit (ESP8285)
 *
 * What the Plus adds to the simple receiver:
 *   - 8 servo outputs on the ESP32; 6 on the ESP-M board (8 with ESP_M_SERVOS below)
 *   - S.BUS out for a flight controller or a servo board (ESP32)
 *   - telemetry: sends its battery voltage and how many packets it gets back to the transmitter
 *   - failsafe: go to set positions, or hold the last positions
 *
 * HOW TO USE (the same as the simple set)
 *   Bind      Switch on with the bind plug in (signal to GND on the battery header), or press the button
 *             while the LED is lit in the first 2 seconds. LED flickers. Take the plug out once bound.
 *             Then do the same on the transmitter. LED steady = bound, and it is remembered.
 *             A receiver that has never been bound goes to bind by itself.
 *   Channels  Nothing to set. The transmitter sends every packet on the next of three channels: A, B, C ...
 *             The receiver listens on one of them. If it hears nothing there for HOP_MS, it moves to the
 *             next one, where the transmitter is sending as well. The servos hold still meanwhile.
 *   Failsafe  Half a second without packets: the servos go to FAILSAFE_US below (or stay, with FAILSAFE_HOLD).
 *   Nothing comes out of the servo pins or the S.BUS pin until the first packet after switching on.
 *
 * LED         steady = packets arriving         slow blink = no transmitter         flicker = bind
 *
 * Servos need 5 V from their own supply (or the board's 5 V pin for one small servo). Join the grounds.
 * Only the signal wire goes to the pin.
 */
#define JUNKYARD_SERVOS                      /* asks junkyard_hop.h for the servo functions */

/* ESP-M (ESP8285) board only: 6 or 8 servo outputs.
 *   6  servos on D1 D2 D5 D6 D7 D8. LED "L" and the Serial Monitor work as usual.        (default)
 *   8  also servo 7 on D0 and servo 8 on D4. Those pins are the board's LED pins, so the LED is
 *      switched off in the code. The Serial Monitor still works (TX/RX stay free). */
#define ESP_M_SERVOS  6
#if !defined(ESP32) && ESP_M_SERVOS == 8
  #define PIN_LED  255               /* no LED: D0 and D4 drive servos 7 and 8 */
  #define LED_ON   HIGH
#endif

#include "junkyard_hop.h"

/* ============================== SETTINGS ============================== */
#if defined(ESP32)
  /* servos 1..8: aileron, elevator, throttle, rudder, aux 1, aux 2, switch A, switch B */
  static const uint8_t PIN_SERVO[] = { 16, 17, 18, 19, 22, 25, 26, 27 };
  #define SBUS_OUT     1       /* 1 = S.BUS on PIN_SBUS (inverted, as flight controllers want it) */
  #define PIN_SBUS     33
  #define PIN_SBUS_IN  -1      /* S.BUS only sends: no receive pin (a pin here would get an unwanted pull-down) */
  #define BATT_SENSE   0       /* 1 = the two battery resistors are fitted on PIN_BATT; 0 = not fitted */
  #define PIN_BATT     34
#else
  #if ESP_M_SERVOS == 8
    static const uint8_t PIN_SERVO[] = { 5, 4, 14, 12, 13, 15, 16, 2 };  /* D1 D2 D5 D6 D7 D8 D0 D4 */
  #else
    static const uint8_t PIN_SERVO[] = { 5, 4, 14, 12, 13, 15 };         /* D1 D2 D5 D6 D7 D8 */
  #endif
  #define SBUS_OUT     0       /* not on this board */
  #define BATT_SENSE   0       /* 1 = measure the battery on A0 through two resistors (A0 takes 0 .. 1 V) */
  #define PIN_BATT     A0
#endif
#define SERVOS (sizeof(PIN_SERVO) / sizeof(PIN_SERVO[0]))

/* The battery divider: battery + -> R_TOP -> pin -> R_BOTTOM -> GND.
   ESP32: 10 k and 4.7 k measure up to about 9.5 V (2S LiPo or 4 to 6 cells NiMH).
   ESP-M (A0 takes 1 V): for example 47 k and 4.7 k. */
#define BATT_R_TOP     10000
#define BATT_R_BOTTOM   4700

/* where the servos go when the transmitter is lost: centre, centre, throttle low, centre, the rest centre/low */
static const uint16_t FAILSAFE_US[CHANNELS] = { 1500, 1500, 1000, 1500, 1500, 1500, 1000, 1000 };
#define FAILSAFE_HOLD  0       /* 1 = keep the last positions instead (throttle too: think before using this!) */

#define FAILSAFE_MS  500                 /* this long without a packet: failsafe */
#define HOP_MS       (5 * CHANNEL_MS)    /* this long without a packet (5 missed): move to the next channel */

/* ============================== WHAT IS REMEMBERED ============================== */
struct Saved {
  uint8_t  version;            /* change this number when you change this struct */
  uint8_t  channel;            /* the channel (0, 1, 2 = A, B, C) to start listening on: set at bind */
  uint32_t tx_id;              /* the transmitter this receiver obeys. 0 = none yet */
};
#define SAVED_VERSION 1
static Saved saved;

/* ============================== WHAT CHANGES WHILE IT RUNS ============================== */
static uint8_t  channel = 0;                     /* the channel (0, 1, 2 = A, B, C) the radio listens on now */
static bool     outputs_running = false;
static volatile bool     bind_mode = false;
static volatile uint32_t bind_id = 0;            /* the ID heard while in bind mode */
static volatile bool     new_packet = false;
static volatile uint32_t packet_ms = 0;          /* when the last good packet came */
static volatile uint16_t wanted_us[CHANNELS];    /* the positions in that packet */
static volatile uint16_t packets_counting = 0;   /* good packets in this second */
static uint16_t packets_per_second = 0;          /* good packets in the last second (link quality) */
static uint16_t batt_mv = 0;                     /* the battery, smoothed */

/* Called by the radio for every packet that arrives. Only store things here; loop() does the work. */
void packet_received(const Packet &p)
{
  if (p.type == TYPE_BIND) {
    if (bind_mode && bind_id == 0) bind_id = p.tx_id;
    return;
  }
  if (p.type == TYPE_DATA && saved.tx_id != 0 && p.tx_id == saved.tx_id) {     /* from MY transmitter only */
    for (uint8_t i = 0; i < CHANNELS; i++) wanted_us[i] = constrain(p.us[i], 900, 2100);
    packet_ms = millis();
    packets_counting++;
    new_packet = true;
  }
}

/* move to the next channel: A -> B -> C -> A */
static void next_channel(void)
{
  channel = (uint8_t)((channel + 1) % 3);
  radio_channel(WIFI_CHANNEL[channel]);
}

/* tell the transmitter "I hear you", with the telemetry */
static void send_answer(void)
{
  Packet p;
  p.magic = LINK_MAGIC;
  p.tx_id = saved.tx_id;
  p.type  = TYPE_ALIVE;
  p.count = 0;
  for (uint8_t i = 0; i < CHANNELS; i++) p.us[i] = 0;
  p.us[0] = batt_mv;
  p.us[1] = packets_per_second;
  radio_send(p);
}

/* ============================== BATTERY ============================== */
static void read_battery(void)
{
#if BATT_SENSE
  #if defined(ESP32)
    uint32_t pin_mv = analogReadMilliVolts(PIN_BATT);           /* the chip corrects its own ADC here */
  #else
    uint32_t pin_mv = (uint32_t)analogRead(PIN_BATT) * 1000u / 1023u;
  #endif
  uint32_t mv = pin_mv * (BATT_R_TOP + BATT_R_BOTTOM) / BATT_R_BOTTOM;
  if (mv < 1000) { batt_mv = 0; return; }                      /* nothing connected */
  batt_mv = batt_mv ? (uint16_t)((batt_mv * 7u + mv) / 8u) : (uint16_t)mv;   /* smooth it */
#endif
}

/* ============================== S.BUS ==============================
 * S.BUS is a serial line at 100000 baud, 8 data bits, even parity, 2 stop bits, inverted.
 * One frame is 25 bytes: a start byte 0x0F, 16 channels of 11 bits packed tightly, a flag byte, and 0x00.
 * 1000 us = 192, 1500 us = 992, 2000 us = 1792.
 */
#if SBUS_OUT
static void sbus_send(const uint16_t us[CHANNELS], bool lost)
{
  uint8_t frame[25] = { 0x0F };
  uint32_t bits = 0;
  uint8_t  nbits = 0, at = 1;
  for (uint8_t i = 0; i < 16; i++) {
    int32_t v = ((int32_t)(i < CHANNELS ? us[i] : 1500) - 880) * 8 / 5;
    bits |= (uint32_t)constrain(v, 0, 2047) << nbits;
    nbits += 11;
    while (nbits >= 8) { frame[at++] = (uint8_t)bits; bits >>= 8; nbits -= 8; }
  }
  frame[23] = lost ? 0x0C : 0x00;            /* bit 2 = frame lost, bit 3 = failsafe */
  frame[24] = 0x00;
  Serial2.write(frame, sizeof frame);
}
#endif

/* ============================== START ============================== */
void setup()
{
  Serial.begin(115200);
  pinMode(PIN_BUTTON, INPUT_PULLUP);
  if (PIN_LED != 255) pinMode(PIN_LED, OUTPUT);
  led(false);

  if (!memory_load(&saved, sizeof saved) || saved.version != SAVED_VERSION || saved.channel > 2) {
    memset(&saved, 0, sizeof saved);                 /* nothing stored yet: not bound */
    saved.version = SAVED_VERSION;
  }
  channel = saved.channel;

  if (!radio_begin(WIFI_CHANNEL[channel])) {
    Serial.println("The radio did not start");
    for (;;) blink(1, 100);
  }

  bool pressed = bind_at_start();                  /* bind plug fitted, or the button held */
  bind_mode = pressed || saved.tx_id == 0;           /* never bound: bind by itself */

  if (bind_mode) Serial.println("\r\nJunkyard Hop RX, BIND: waiting for a transmitter in bind");
  else           Serial.printf("\r\nJunkyard Hop RX, bound to transmitter %08lX\r\n", (unsigned long)saved.tx_id);
}

/* ============================== ROUND AND ROUND ============================== */
void loop()
{
  static uint32_t hopped = 0, last_print = 0, last_second = 0, last_batt = 0;
  static uint8_t  packets = 0;
  static bool     was_linked = false;
  static uint16_t out_us[CHANNELS];                  /* what the outputs are set to now */
  uint32_t now = millis();

  /* ---- bind: listen for a transmitter saying "this is my ID". It visits this channel every CHANNEL_MS. ---- */
  if (bind_mode) {
    led((now / 60) & 1);
    if (bind_id == 0) {
      if (now - hopped > HOP_MS) { hopped = now; next_channel(); }       /* nothing here: try the next one */
    } else {
      saved.tx_id   = bind_id;
      saved.channel = channel;
      memory_save(&saved, sizeof saved);
      for (uint8_t n = 0; n < 10; n++) { send_answer(); delay(40); }     /* so the transmitter knows */
      packet_ms = millis();
      bind_mode = false;
      Serial.printf("BIND stored: transmitter %08lX\r\n", (unsigned long)saved.tx_id);
    }
    delay(1);
    return;
  }

  /* ---- once a second: link quality; five times a second: the battery ---- */
  if (now - last_second >= 1000) { last_second = now; packets_per_second = packets_counting; packets_counting = 0; }
  if (now - last_batt >= 200)    { last_batt = now; read_battery(); }

  /* ---- a packet came: move the servos ---- */
  if (new_packet) {
    new_packet = false;
    if (!outputs_running) {                          /* the first packet: start the outputs now */
      for (uint8_t i = 0; i < SERVOS; i++) servo_begin(i, PIN_SERVO[i]);
#if SBUS_OUT
      Serial2.begin(100000, SERIAL_8E2, PIN_SBUS_IN, PIN_SBUS, true);
#endif
      outputs_running = true;
    }
    for (uint8_t i = 0; i < CHANNELS; i++) out_us[i] = wanted_us[i];
    for (uint8_t i = 0; i < SERVOS; i++) servo_write(i, out_us[i]);
    if (++packets >= 5) { packets = 0; send_answer(); }                  /* answer every fifth packet */
  }

  /* ---- how long since the last packet? ---- */
  uint32_t last = packet_ms;                         /* read it before the clock, so the age is never negative */
  uint32_t age  = millis() - last;
  bool linked   = outputs_running && age < FAILSAFE_MS;

  /* ---- nothing heard here for HOP_MS: this channel is disturbed, move to the next one ----
   * The transmitter sends on all three, so the next packet comes at most CHANNEL_MS after the move.
   * While moving, the servos keep their last position; the failsafe above only starts after FAILSAFE_MS. */
  if (age > HOP_MS && now - hopped > HOP_MS) {
    hopped = now;
    next_channel();
    if (outputs_running) Serial.printf("HOP to channel %c (Wi-Fi channel %u)\r\n", 'A' + channel, WIFI_CHANNEL[channel]);
  }

  /* ---- failsafe, once, at the moment the link is lost ---- */
  if (outputs_running && was_linked && !linked) {
    if (!FAILSAFE_HOLD) {
      for (uint8_t i = 0; i < CHANNELS; i++) out_us[i] = FAILSAFE_US[i];
      for (uint8_t i = 0; i < SERVOS; i++) servo_write(i, out_us[i]);
    }
    Serial.println(FAILSAFE_HOLD ? "FAILSAFE (holding)" : "FAILSAFE");
  }
  was_linked = linked;

#if SBUS_OUT
  /* ---- S.BUS every 14 ms, with the failsafe flag when the link is lost ---- */
  static uint32_t last_sbus = 0;
  if (outputs_running && now - last_sbus >= 14) { last_sbus = now; sbus_send(out_us, !linked); }
#endif

  /* ---- LED and Serial Monitor ---- */
  led(linked ? true : (now / 500) & 1);
  if (now - last_print > 1000) {
    last_print = now;
    if (linked) Serial.printf("RX ch %c  %u %u %u %u  %u %u  %u %u  %u packets/s", 'A' + channel,
                              out_us[0], out_us[1], out_us[2], out_us[3], out_us[4], out_us[5], out_us[6], out_us[7],
                              packets_per_second);
    else        Serial.print("RX no transmitter");
    if (batt_mv) Serial.printf("  battery %u.%02u V", batt_mv / 1000, (batt_mv % 1000) / 10);
    Serial.println();
  }
  delay(1);
}

/* ============================== IDEAS TO TRY NEXT ==============================
 *  - A PPM output for older flight controllers, on a free pin.
 *  - Send the signal strength (RSSI) back as well: the ESP32 can report it for each packet.
 *  - A ninth, tenth ... channel: S.BUS carries 16, the packet needs to grow in both sketches.
 *  - Failsafe set from the transmitter: send the current stick positions in a packet the receiver stores.
 */
