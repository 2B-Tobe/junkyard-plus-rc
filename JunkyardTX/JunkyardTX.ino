/*
 * Junkyard RC Set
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
 * JunkyardTX - the transmitter of a simple 4 channel radio control set.
 *
 * Runs on an ESP32 or on an ESP8266 / ESP8285 board. Works with JunkyardRX on either chip.
 * Arduino IDE board:  ESP32 Dev Module   or   DOIT ESP-Mx DevKit (ESP8285)
 *
 * Two ways to feed it:
 *   sticks   four pots read directly                       (ESP32 only: the ESP8285 has one analog input)
 *   PPM      the PPM signal of a transmitter or encoder    (both chips): this makes it an RF module
 * ESP32: a jumper from IO25 to GND at switch-on chooses PPM; without it, the sticks. The ESP8285 is always PPM.
 * On the Junkyard receiver board as an RF module: set RF_MODULE_BOARD to 1 below (PPM on servo header 8).
 *
 * HOW TO USE
 *   Bind      Switch on. The LED lights for 2 seconds: press the button in that time. LED flickers.
 *             Do the same on the receiver. Both LEDs steady = bound. Needed once.
 *   Channel   Three flying channels, A B C. A short press with the throttle at low goes to the next one.
 *             The LED shows it with 1, 2 or 3 long blinks, also at switch-on. The receiver follows by itself.
 *   Sticks    Calibrate: hold the button 3 seconds (the first start does it by itself). LED blinks slowly.
 *             Move all sticks to all ends, let go, THROTTLE AT LOW, short press. Stored.
 *             Reverse: hold aileron, elevator or rudder fully over while switching on. Stored.
 *   Throttle  After switching on, throttle is sent as low until the stick has been at low once.
 *
 * LED         steady = the receiver answers         one wink a second = no receiver
 *             two winks a second = no input         slow blink = calibrating         flicker = bind
 *
 * The Serial Monitor (115200) tells what it is doing, once a second.
 */
#include "junkyard.h"

/* ============================== SETTINGS ============================== */
/* 1 = loaded onto the Junkyard RECEIVER board, used as an RF module (ESP32 only):
 *     always PPM in, on servo header 8 (IO27); no jumper needed.
 *     Bind and channel button on the battery header J11, signal pin to GND: a bind plug or a push button.
 *     Power from the + and - of any header. */
#define RF_MODULE_BOARD  0

#if defined(ESP32)
  static const uint8_t PIN_STICK[CHANNELS] = { 32, 33, 34, 35 };   /* aileron, elevator, throttle, rudder */
  #define PIN_PPM   27
  #define PIN_MODE  25         /* jumper to GND at switch-on = PPM in (RF module); open = stick pots */
  #define HAS_STICKS 1
#else
  #define PIN_PPM   14         /* "D5" on the ESP-M board. This chip: PPM only */
  #define HAS_STICKS 0
#endif
/* Pots: both ends to 3.3 V and GND, wiper to the pin. PPM: 3.3 V level (5 V: see the PPM part below).
   NEVER 5 V on any pin. */

#define THROTTLE  2            /* which channel is the throttle (0 = the first one) */
#define FRAME_MS  20           /* one packet every 20 ms = 50 a second.
                                  A packet is on the air for about 0.7 ms, so the radio is busy about 3.5 % of
                                  the time. Keep this at 8 or more to stay under 10 %. */

/* ============================== WHAT IS REMEMBERED ============================== */
struct Saved {
  uint8_t  version;            /* change this number when you change this struct: old data is then dropped */
  uint8_t  flying;             /* 0, 1, 2 = flying channel A, B, C */
  uint8_t  reversed;           /* one bit per channel: 1 = reversed */
  uint8_t  calibrated;         /* 1 = the stick values below are good */
  uint16_t low[CHANNELS];      /* what the pot reads at one end (for the throttle: at LOW) */
  uint16_t high[CHANNELS];     /* ... at the other end */
  uint16_t centre[CHANNELS];   /* ... in the middle (not used for the throttle) */
};
#define SAVED_VERSION 1
static Saved saved;

/* ============================== WHAT CHANGES WHILE IT RUNS ============================== */
static uint32_t my_id;                       /* this chip's unique number = the bind ID */
static bool     ppm_mode = true;             /* true = PPM in, false = stick pots (chosen at switch-on) */
static bool     bind_mode = false;
static bool     ignore_button = false;            /* set while a bind plug from switch-on is still in */
static bool     throttle_unlocked = false;
static uint8_t  counter = 0;
static volatile uint32_t answer_ms = 0;      /* when the receiver last said "I hear you" */
static volatile bool     answer_seen = false;

/* Called by the radio for every packet that arrives. A transmitter only cares about its receiver's answer. */
void packet_received(const Packet &p)
{
  if (p.type == TYPE_ALIVE && p.tx_id == my_id) { answer_ms = millis(); answer_seen = true; }
}

static void show_flying_channel(void)
{
  led(false); delay(400);
  blink((uint8_t)(saved.flying + 1), 300);
  delay(300);
  Serial.printf("CHANNEL %c (Wi-Fi channel %u)\r\n", 'A' + saved.flying, FLYING_CHANNEL[saved.flying]);
}

/* ============================== INPUT: PPM ==============================
 * PPM is a row of pulses, one channel after another, then a long gap. The time from one rising edge to the
 * next is that channel's value in microseconds. This small function runs at every rising edge.
 * Only rising edges are used, so positive and negative PPM both work. A PPM with more than 8 channels
 * is fine too: the first 8 are used. 3.3 V level. A 5 V PPM: a Schottky diode in the lead, stripe (cathode) towards the encoder: the pin's
 * own pull-up gives the 3.3 V, the diode pulls it low.
 */
static volatile uint16_t ppm_value[8];
static volatile uint8_t  ppm_channels = 0;
static volatile uint32_t ppm_frames = 0;

IRAM_ATTR static void ppm_edge(void)
{
  static uint32_t last = 0;
  static uint16_t value[8];
  static uint8_t  n = 99;                    /* 99 = waiting for the long gap */
  uint32_t now = micros(), t = now - last;
  last = now;
  if (t > 3000) {                            /* the long gap: the row before it is complete */
    if (n >= CHANNELS && n <= 16) {                /* more than 8 channels: the first 8 are used */
      uint8_t k = n < 8 ? n : 8;
      for (uint8_t i = 0; i < k; i++) ppm_value[i] = value[i];
      ppm_channels = k;
      ppm_frames++;
    }
    n = 0;
  } else if (t >= 700 && t <= 2300 && n < 16) {
    if (n < 8) value[n] = (uint16_t)t;
    n++;
  } else {
    n = 99;                                  /* something odd: start again at the next gap */
  }
}

/* fills us[] and returns true if PPM is coming in */
static bool read_ppm(uint16_t us[CHANNELS])
{
  static uint32_t seen = 0, seen_ms = 0;
  uint32_t frames = ppm_frames;
  if (frames != seen) { seen = frames; seen_ms = millis(); }
  if (seen == 0 || millis() - seen_ms > 200) return false;
  noInterrupts();
  for (uint8_t i = 0; i < CHANNELS; i++) us[i] = ppm_value[i];
  interrupts();
  for (uint8_t i = 0; i < CHANNELS; i++) us[i] = constrain(us[i], 900, 2100);
  return true;
}

/* ============================== INPUT: STICKS ============================== */
static bool     calibrating = false;            /* stays false in PPM mode */
#if HAS_STICKS
static uint16_t seen_min[CHANNELS], seen_max[CHANNELS];

/* one pot, 0..4095. The average of 16 readings is steadier than one. */
static uint16_t read_pot(uint8_t i)
{
  uint32_t sum = 0;
  for (uint8_t n = 0; n < 16; n++) sum += analogRead(PIN_STICK[i]);
  return (uint16_t)(sum / 16);
}

/* turns a pot reading into 1000..2000, using the calibration. No reverse yet. */
static uint16_t pot_to_us(uint8_t i, uint16_t raw)
{
  long us;
  if (i == THROTTLE) {                                       /* no centre: straight from low to high */
    long span = (long)saved.high[i] - (long)saved.low[i];
    us = span ? 1000 + ((long)raw - saved.low[i]) * 1000 / span : 1000;
  } else if (raw >= saved.centre[i]) {                       /* upper half */
    long span = (long)saved.high[i] - saved.centre[i];
    us = span > 0 ? 1500 + ((long)raw - saved.centre[i]) * 500 / span : 1500;
  } else {                                                   /* lower half */
    long span = (long)saved.centre[i] - saved.low[i];
    us = span > 0 ? 1500 - ((long)saved.centre[i] - raw) * 500 / span : 1500;
  }
  return (uint16_t)constrain(us, 1000, 2000);
}

static bool read_sticks(uint16_t us[CHANNELS])
{
  for (uint8_t i = 0; i < CHANNELS; i++) {
    us[i] = pot_to_us(i, read_pot(i));
    if (i != THROTTLE && ((saved.reversed >> i) & 1)) us[i] = 3000 - us[i];    /* reverse: mirror around 1500 */
  }
  return true;
}

static void start_calibration(void)
{
  calibrating = true;
  for (uint8_t i = 0; i < CHANNELS; i++) { seen_min[i] = 4095; seen_max[i] = 0; }
  Serial.println("CAL move all sticks to all ends; then let go, throttle at LOW, and press the button");
}

/* called every frame while calibrating; finish = the button was pressed */
static void calibration_step(bool finish)
{
  uint16_t raw[CHANNELS];
  for (uint8_t i = 0; i < CHANNELS; i++) {
    raw[i] = read_pot(i);
    if (raw[i] < seen_min[i]) seen_min[i] = raw[i];
    if (raw[i] > seen_max[i]) seen_max[i] = raw[i];
  }
  led((millis() / 400) & 1);
  if (!finish) return;

  bool good = true;
  for (uint8_t i = 0; i < CHANNELS; i++) {
    if (seen_max[i] - seen_min[i] < 500) good = false;                     /* this stick was not moved */
    if (i == THROTTLE) {                                                   /* where it stands now is LOW */
      bool low_is_min = (raw[i] - seen_min[i]) < (seen_max[i] - raw[i]);
      saved.low[i]  = low_is_min ? seen_min[i] : seen_max[i];
      saved.high[i] = low_is_min ? seen_max[i] : seen_min[i];
      saved.centre[i] = 0;
    } else {
      saved.low[i] = seen_min[i]; saved.high[i] = seen_max[i]; saved.centre[i] = raw[i];
      if (raw[i] - seen_min[i] < 200 || seen_max[i] - raw[i] < 200) good = false;   /* not let go to the centre */
    }
  }
  if (good) {
    saved.calibrated = 1;
    memory_save(&saved, sizeof saved);
    calibrating = false;
    throttle_unlocked = false;
    blink(3, 120);
    Serial.println("CAL stored");
  } else {
    saved.calibrated = 0;
    blink(10, 40);
    Serial.println("CAL not accepted: a stick was not moved to both ends, or not let go to its centre");
    start_calibration();
  }
}

/* at switch-on: a stick held fully over reverses its channel */
static void reverse_by_stick(void)
{
  if (!saved.calibrated) return;
  uint8_t changed = 0;
  for (uint8_t i = 0; i < CHANNELS; i++) {
    if (i == THROTTLE) continue;
    uint16_t us = pot_to_us(i, read_pot(i));
    if (us < 1100 || us > 1900) {
      saved.reversed ^= (uint8_t)(1u << i);
      changed++;
      Serial.printf("REVERSE channel %u is now %s\r\n", i + 1, (saved.reversed >> i) & 1 ? "reversed" : "normal");
    }
  }
  if (changed) { memory_save(&saved, sizeof saved); blink(3, 120); }
}
#endif

/* fills us[] from whichever input was chosen; returns false if there is no input */
static bool read_input(uint16_t us[CHANNELS])
{
#if HAS_STICKS
  if (!ppm_mode) return read_sticks(us);
#endif
  return read_ppm(us);
}

/* ============================== THE BUTTON ==============================
 * returns 1 when it was pressed briefly (at the moment it is let go), 2 once when it has been held 3 seconds
 */
static uint8_t button_event(void)
{
  static bool was_down = false, long_done = false;
  static uint32_t since = 0;
  bool down = button_down();
  uint8_t event = 0;
  if (down && !was_down) { since = millis(); long_done = false; }
  if (down && !long_done && millis() - since > 3000) { long_done = true; event = 2; }
  if (!down && was_down && !long_done && millis() - since > 30) event = 1;
  was_down = down;
  return event;
}

/* ============================== START ============================== */
void setup()
{
  Serial.begin(115200);
  pinMode(PIN_BUTTON, INPUT_PULLUP);
  pinMode(PIN_LED, OUTPUT);
  led(false);

  if (!memory_load(&saved, sizeof saved) || saved.version != SAVED_VERSION || saved.flying > 2) {
    memset(&saved, 0, sizeof saved);                 /* nothing stored yet: start fresh */
    saved.version = SAVED_VERSION;
  }

  my_id = chip_id();
  if (!radio_begin(FLYING_CHANNEL[saved.flying])) {
    Serial.println("The radio did not start");
    for (;;) blink(1, 100);
  }

#if HAS_STICKS
  pinMode(PIN_MODE, INPUT_PULLUP);
  delay(5);
  ppm_mode = RF_MODULE_BOARD || (digitalRead(PIN_MODE) == LOW);   /* the board option or the jumper chooses PPM */
#endif
  if (ppm_mode) {
    pinMode(PIN_PPM, INPUT_PULLUP);          /* pull-up: no floating input without PPM, and a 5 V PPM via a diode */
    attachInterrupt(digitalPinToInterrupt(PIN_PPM), ppm_edge, RISING);
  }
#if HAS_STICKS
  else reverse_by_stick();
#endif

  bind_mode = RF_MODULE_BOARD ? bind_at_start() : button_pressed_at_start();
  ignore_button = bind_mode && RF_MODULE_BOARD;      /* taking the bind plug out later is not a button press */
  Serial.printf("\r\nJunkyard TX, my ID %08lX, input: %s%s\r\n", (unsigned long)my_id,
                ppm_mode ? "PPM" : "sticks", bind_mode ? ", BIND" : "");
  if (!bind_mode) show_flying_channel();

#if HAS_STICKS
  if (!ppm_mode && !saved.calibrated) start_calibration();
#endif
}

/* ============================== ROUND AND ROUND ============================== */
void loop()
{
  static uint32_t next_frame = 0, bind_start = 0, last_print = 0;
  uint32_t now = millis();
  if ((int32_t)(now - next_frame) < 0) { delay(1); return; }      /* not time for the next packet yet */
  next_frame = now + FRAME_MS;

  uint8_t button = button_event();
  if (ignore_button) { if (!button_down()) ignore_button = false; button = 0; }

  Packet p;
  p.magic = LINK_MAGIC;
  p.tx_id = my_id;
  p.count = counter++;
  for (uint8_t i = 0; i < CHANNELS; i++) p.us[i] = 0;

  /* ---- bind: tell everyone "this is my ID" until a receiver answers, 20 seconds at most ---- */
  if (bind_mode) {
    if (!bind_start) bind_start = now;
    p.type = TYPE_BIND;
    radio_send(p);
    led((now / 60) & 1);
    if (answer_seen)                   { bind_mode = false; Serial.println("BIND a receiver answered"); show_flying_channel(); }
    else if (now - bind_start > 20000) { bind_mode = false; Serial.println("BIND ended after 20 s, nobody answered"); show_flying_channel(); }
    return;
  }

#if HAS_STICKS
  /* ---- stick calibration: nothing is sent meanwhile, so the receiver goes to failsafe ---- */
  if (!ppm_mode && button == 2 && !calibrating) start_calibration();
  if (calibrating) { calibration_step(button == 1); return; }
#endif

  /* ---- read the sticks or the PPM ---- */
  uint16_t us[CHANNELS];
  bool have_input = read_input(us);

  /* ---- short press: next flying channel, but only with the throttle at low ---- */
  if (button == 1) {
    if (!have_input || us[THROTTLE] < 1150) {
      saved.flying = (uint8_t)((saved.flying + 1) % 3);
      memory_save(&saved, sizeof saved);
      radio_channel(FLYING_CHANNEL[saved.flying]);
      answer_seen = false;
      show_flying_channel();
    } else {
      blink(10, 40);
      Serial.println("CHANNEL not changed: the throttle is not at low");
    }
    next_frame = millis();
    return;
  }

  /* ---- send. Without input nothing is sent, and the receiver goes to failsafe ---- */
  if (have_input) {
    if (!throttle_unlocked) {                      /* safety: no throttle until the stick has been at low */
      if (us[THROTTLE] < 1150) throttle_unlocked = true;
      else us[THROTTLE] = 1000;
    }
    p.type = TYPE_DATA;
    for (uint8_t i = 0; i < CHANNELS; i++) p.us[i] = us[i];
    radio_send(p);
  }

  /* ---- LED and Serial Monitor ---- */
  uint32_t last_answer = answer_ms;                /* read it before the clock, so the age is never negative */
  bool linked = answer_seen && (millis() - last_answer) < 500;
  uint16_t part = now % 1000;
  if (!have_input)  led(part < 60 || (part > 180 && part < 240));
  else if (linked)  led(true);
  else              led(part < 60);

  if (now - last_print > 1000) {
    last_print = now;
    if (!have_input) Serial.printf("TX ch %c  no input: nothing is sent\r\n", 'A' + saved.flying);
    else Serial.printf("TX ch %c  %u %u %u %u  %s%s\r\n", 'A' + saved.flying, us[0], us[1], us[2], us[3],
                       linked ? "receiver answers" : "no receiver",
                       throttle_unlocked ? "" : "  (throttle held low until the stick is at low)");
  }
}

/* ============================== IDEAS TO TRY ==============================
 *  - Dual rates or expo: change us[] just before "send" (for example halve the distance from 1500).
 *  - Elevon or V-tail mixing: combine two channels there.
 *  - More channels: make CHANNELS bigger in junkyard.h (both folders) and add pins.
 *  - A switch as a fifth channel: digitalRead() a pin and send 1000 or 2000.
 *  - Count the receiver's answers per second and print it: a simple link quality figure.
 */
