/*
 * Junkyard RC Set - Plus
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
 * JunkyardPlusTX - the transmitter of the Plus set: the simple Junkyard transmitter with more to play with.
 *
 * Runs on an ESP32 or on an ESP8266 / ESP8285 board. Works with JunkyardPlusRX on either chip.
 * Arduino IDE board:  ESP32 Dev Module   or   DOIT ESP-Mx DevKit (ESP8285)
 *
 * What the Plus adds to the simple transmitter:
 *   - 8 channels: 4 sticks, 2 aux knobs (pots), 2 switches     (or up to 8 channels from PPM)
 *   - dual rates on a switch, and expo
 *   - sub-trim for every channel
 *   - elevon or V-tail mixing
 *   - throttle cut on switch B (if you want it)
 *   - telemetry: link quality and the receiver's battery, on the Serial Monitor and the LED
 *   - transmit power and long range mode (in junkyard_plus.h)
 * All these are set in the SETTINGS below and loaded with the sketch: there is no menu. That keeps it simple.
 *
 * Two ways to feed it:
 *   sticks   pots and switches read directly                (ESP32 only: the ESP8285 has one analog input)
 *   PPM      the PPM signal of a transmitter or encoder     (both chips): this makes it an RF module
 * ESP32: a jumper from IO25 to GND at switch-on chooses PPM; without it, the sticks. The ESP8285 is always PPM.
 * On the Junkyard receiver board as an RF module: set RF_MODULE_BOARD to 1 below (PPM on servo header 8).
 * With PPM, rates, expo, mixing, sub-trim and reverse are left to the encoder: the channels go straight through.
 *
 * HOW TO USE (the same as the simple set)
 *   Bind      Switch on. The LED lights for 2 seconds: press the button in that time. LED flickers.
 *             Do the same on the receiver. Both LEDs steady = bound. Needed once.
 *   Channel   Three flying channels, A B C. A short press with the throttle at low goes to the next one.
 *             The LED shows it with 1, 2 or 3 long blinks, also at switch-on. The receiver follows by itself.
 *   Sticks    Calibrate: hold the button 3 seconds (the first start does it by itself). LED blinks slowly.
 *             Move all sticks and knobs to all ends, let go of the sticks, THROTTLE AT LOW, short press. Stored.
 *             Reverse: hold aileron, elevator or rudder fully over while switching on. Stored.
 *   Throttle  After switching on, throttle is sent as low until the stick has been at low once.
 *
 * LED         steady = the receiver answers         one wink a second = no receiver
 *             two winks a second = no input         three winks a second = receiver battery low
 *             slow blink = calibrating              flicker = bind
 *
 * The Serial Monitor (115200) shows the channels, the link quality and the receiver battery once a second.
 */
#include "junkyard_plus.h"

/* ============================== SETTINGS: PINS ==============================
 * Channel order: 1 aileron, 2 elevator, 3 throttle, 4 rudder, 5 aux knob 1, 6 aux knob 2, 7 switch A, 8 switch B
 */
/* 1 = loaded onto the Junkyard RECEIVER board, used as an RF module (ESP32 only):
 *     always PPM in, on servo header 8 (IO27); no jumper needed.
 *     Bind and channel button on the battery header J11, signal pin to GND: a bind plug or a push button.
 *     Power from the + and - of any header. */
#define RF_MODULE_BOARD  0

#if defined(ESP32)
  /* aileron, elevator, throttle, rudder, aux knob 1, aux knob 2.
     Only pins 32..39 can be used: the other analog pins do not work while the radio is on. */
  static const uint8_t PIN_POT[6] = { 32, 33, 34, 35, 36, 39 };
  #define AUX_KNOBS     2      /* how many aux knobs are fitted: 0, 1 or 2. A missing one sends the centre */
  #define PIN_SWITCH_A  26     /* switch to GND = channel 7 high. No switch fitted: channel 7 stays low */
  #define PIN_SWITCH_B  13     /* switch to GND = channel 8 high */
  #define PIN_RATES     14     /* switch to GND = low rates. No switch fitted: high rates */
  #define PIN_PPM       27
  #define PIN_MODE      25     /* jumper to GND at switch-on = PPM in (RF module); open = sticks */
  #define HAS_STICKS    1
#else
  #define PIN_PPM       14     /* "D5" on the ESP-M board. This chip: PPM only */
  #define HAS_STICKS    0
#endif
/* Pots: both ends to 3.3 V and GND, wiper to the pin. Switches: between the pin and GND. PPM: 3.3 V level
   (5 V: see the PPM part below). NEVER 5 V on any pin. */

/* ============================== SETTINGS: FLYING ============================== */
#define THROTTLE  2            /* which channel is the throttle (0 = the first one) */

/* Rates in percent of the full throw, for aileron, elevator, throttle (not used), rudder */
static const uint8_t RATE_HIGH[4] = { 100, 100, 100, 100 };
static const uint8_t RATE_LOW[4]  = {  70,  70, 100,  70 };
/* Expo in percent, 0 = straight. 30 makes the stick softer around the centre. Same order. */
static const uint8_t EXPO_HIGH[4] = {   0,   0,   0,   0 };
static const uint8_t EXPO_LOW[4]  = {  20,  20,   0,  20 };

/* Sub-trim in microseconds for channels 1..8: moves the centre of each servo a little. Keep it small (±100). */
static const int16_t SUBTRIM[CHANNELS] = { 0, 0, 0, 0, 0, 0, 0, 0 };

/* Mixing:  0 = none
 *          1 = elevon (flying wing): channel 1 = elevator + aileron, channel 2 = elevator - aileron
 *          2 = V-tail:               channel 2 = elevator + rudder,  channel 4 = elevator - rudder
 * A servo that moves the wrong way in a mix: reverse that channel (stick held over at switch-on). */
#define MIX_MODE  0

/* Channels 5..8 reversed from here (one bit each: bit 4 = channel 5 ... bit 7 = channel 8).
   Channels 1, 2 and 4 are reversed with the sticks at switch-on. */
#define REVERSE_IN_CODE  0b00000000

/* 1 = switch B closed holds the throttle at low (a safety switch for electric models) */
#define THROTTLE_CUT  0

/* Receiver battery alarm in millivolts: below this, the LED winks three times a second. 0 = no alarm.
   For example 4400 for a 4-cell NiMH pack, 6600 for a 2S LiPo. */
#define RX_BATT_ALARM_MV  0

/* ============================== WHAT IS REMEMBERED ============================== */
struct Saved {
  uint8_t  version;            /* change this number when you change this struct: old data is then dropped */
  uint8_t  flying;             /* 0, 1, 2 = flying channel A, B, C */
  uint8_t  reversed;           /* one bit per channel: 1 = reversed (set with the sticks) */
  uint8_t  calibrated;         /* 1 = the pot values below are good */
  uint16_t low[6];             /* what each pot reads at one end (for throttle and knobs: at LOW) */
  uint16_t high[6];            /* ... at the other end */
  uint16_t centre[6];          /* ... in the middle (sticks 1, 2, 4 only) */
};
#define SAVED_VERSION 1
static Saved saved;

/* ============================== WHAT CHANGES WHILE IT RUNS ============================== */
static uint32_t my_id;                       /* this chip's unique number = the bind ID */
static bool     ppm_mode = true;             /* true = PPM in, false = sticks (chosen at switch-on) */
static bool     bind_mode = false;
static bool     ignore_button = false;            /* set while a bind plug from switch-on is still in */
static bool     throttle_unlocked = false;
static uint8_t  counter = 0;
static volatile uint32_t answer_ms = 0;      /* when the receiver last said "I hear you" */
static volatile bool     answer_seen = false;
static volatile uint16_t rx_batt_mv = 0;     /* telemetry from the receiver */
static volatile uint16_t rx_packets = 0;     /* packets the receiver got in its last second */

/* Called by the radio for every packet that arrives. A transmitter only cares about its receiver's answer. */
void packet_received(const Packet &p)
{
  if (p.type == TYPE_ALIVE && p.tx_id == my_id) {
    answer_ms = millis(); answer_seen = true;
    rx_batt_mv = p.us[0];
    rx_packets = p.us[1];
  }
}

static void show_flying_channel(void)
{
  led(false); delay(400);
  blink((uint8_t)(saved.flying + 1), 300);
  delay(300);
  Serial.printf("CHANNEL %c (Wi-Fi channel %u)\r\n", 'A' + saved.flying, FLYING_CHANNEL[saved.flying]);
}

/* link quality in percent: what the receiver got, against what was sent */
static uint8_t link_quality(void)
{
  uint32_t q = (uint32_t)rx_packets * FRAME_MS / 10;           /* sent per second = 1000 / FRAME_MS */
  return (uint8_t)(q > 100 ? 100 : q);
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
    if (n >= 4 && n <= 16) {                /* more than 8 channels: the first 8 are used */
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

/* fills us[] and returns true if PPM is coming in. Channels the PPM does not have are sent as centre. */
static bool read_ppm(uint16_t us[CHANNELS])
{
  static uint32_t seen = 0, seen_ms = 0;
  uint32_t frames = ppm_frames;
  if (frames != seen) { seen = frames; seen_ms = millis(); }
  if (seen == 0 || millis() - seen_ms > 200) return false;
  noInterrupts();
  uint8_t n = ppm_channels;
  for (uint8_t i = 0; i < CHANNELS; i++) us[i] = i < n ? ppm_value[i] : 1500;
  interrupts();
  for (uint8_t i = 0; i < CHANNELS; i++) us[i] = constrain(us[i], 900, 2100);
  return true;
}

/* ============================== INPUT: STICKS, KNOBS AND SWITCHES ============================== */
static bool calibrating = false;             /* stays false in PPM mode */
#if HAS_STICKS
static uint16_t seen_min[6], seen_max[6];
#define POTS (4 + AUX_KNOBS)                 /* how many pots are read */

static bool centred(uint8_t i) { return i == 0 || i == 1 || i == 3; }   /* the sticks that spring back */

/* one pot, 0..4095. The average of 16 readings is steadier than one. */
static uint16_t read_pot(uint8_t i)
{
  uint32_t sum = 0;
  for (uint8_t n = 0; n < 16; n++) sum += analogRead(PIN_POT[i]);
  return (uint16_t)(sum / 16);
}

/* turns a pot reading into 1000..2000, using the calibration */
static uint16_t pot_to_us(uint8_t i, uint16_t raw)
{
  long us;
  if (!centred(i)) {                                         /* throttle and knobs: straight from low to high */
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

/* rate and expo on one centred stick. x is -500..500 around the centre. */
static int16_t rate_expo(int16_t x, uint8_t rate, uint8_t expo)
{
  float f = x / 500.0f;
  float e = expo / 100.0f;
  f = (1.0f - e) * f + e * f * f * f;        /* expo: a bit of "x cubed" makes the centre softer */
  return (int16_t)(f * 500.0f * rate / 100.0f);
}

static bool read_sticks(uint16_t us[CHANNELS])
{
  for (uint8_t i = 0; i < 6; i++) us[i] = i < POTS ? pot_to_us(i, read_pot(i)) : 1500;
  us[6] = digitalRead(PIN_SWITCH_A) == LOW ? 2000 : 1000;
  us[7] = digitalRead(PIN_SWITCH_B) == LOW ? 2000 : 1000;

  /* rates and expo on aileron, elevator and rudder */
  bool low = digitalRead(PIN_RATES) == LOW;
  for (uint8_t i = 0; i < 4; i++) {
    if (!centred(i)) continue;
    us[i] = (uint16_t)(1500 + rate_expo((int16_t)(us[i] - 1500), low ? RATE_LOW[i] : RATE_HIGH[i],
                                                                  low ? EXPO_LOW[i] : EXPO_HIGH[i]));
  }

  /* mixing */
  int16_t a = (int16_t)(us[0] - 1500), e = (int16_t)(us[1] - 1500), r = (int16_t)(us[3] - 1500);
  if (MIX_MODE == 1) { us[0] = (uint16_t)(1500 + e + a); us[1] = (uint16_t)(1500 + e - a); }
  if (MIX_MODE == 2) { us[1] = (uint16_t)(1500 + e + r); us[3] = (uint16_t)(1500 + e - r); }

  /* sub-trim, reverse, and the limits */
  uint8_t rev = saved.reversed | (uint8_t)REVERSE_IN_CODE;
  for (uint8_t i = 0; i < CHANNELS; i++) {
    int32_t v = (int32_t)(int16_t)us[i] + SUBTRIM[i];
    if ((rev >> i) & 1) v = 3000 - v;                        /* reverse: mirror around 1500 */
    us[i] = (uint16_t)constrain(v, 1000, 2000);
  }

  /* throttle cut */
  if (THROTTLE_CUT && digitalRead(PIN_SWITCH_B) == LOW) us[THROTTLE] = 1000;
  return true;
}

static void start_calibration(void)
{
  calibrating = true;
  for (uint8_t i = 0; i < POTS; i++) { seen_min[i] = 4095; seen_max[i] = 0; }
  Serial.println("CAL move all sticks and knobs to all ends; then let go, throttle at LOW, and press the button");
}

/* called every frame while calibrating; finish = the button was pressed */
static void calibration_step(bool finish)
{
  uint16_t raw[6];
  for (uint8_t i = 0; i < POTS; i++) {
    raw[i] = read_pot(i);
    if (raw[i] < seen_min[i]) seen_min[i] = raw[i];
    if (raw[i] > seen_max[i]) seen_max[i] = raw[i];
  }
  led((millis() / 400) & 1);
  if (!finish) return;

  bool good = true;
  for (uint8_t i = 0; i < POTS; i++) {
    if (seen_max[i] - seen_min[i] < 500) {                                 /* this pot was not moved */
      good = false;
      Serial.printf("CAL channel %u was not moved to both ends%s\r\n", i + 1,
                    i >= 4 ? " (no knob fitted? set AUX_KNOBS)" : "");
    }
    if (i == THROTTLE) {                                                   /* where it stands now is LOW */
      bool low_is_min = (raw[i] - seen_min[i]) < (seen_max[i] - raw[i]);
      saved.low[i]  = low_is_min ? seen_min[i] : seen_max[i];
      saved.high[i] = low_is_min ? seen_max[i] : seen_min[i];
      saved.centre[i] = 0;
    } else if (!centred(i)) {                                              /* knob: end to end */
      saved.low[i] = seen_min[i]; saved.high[i] = seen_max[i]; saved.centre[i] = 0;
    } else {
      saved.low[i] = seen_min[i]; saved.high[i] = seen_max[i]; saved.centre[i] = raw[i];
      if (raw[i] - seen_min[i] < 200 || seen_max[i] - raw[i] < 200) {        /* not let go to the centre */
        good = false;
        Serial.printf("CAL channel %u was not let go to its centre\r\n", i + 1);
      }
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
    Serial.println("CAL not accepted: try again");
    start_calibration();
  }
}

/* at switch-on: a stick held fully over reverses its channel */
static void reverse_by_stick(void)
{
  if (!saved.calibrated) return;
  uint8_t changed = 0;
  for (uint8_t i = 0; i < 4; i++) {
    if (!centred(i)) continue;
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
  if (PIN_LED != 255) pinMode(PIN_LED, OUTPUT);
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
  pinMode(PIN_SWITCH_A, INPUT_PULLUP);
  pinMode(PIN_SWITCH_B, INPUT_PULLUP);
  pinMode(PIN_RATES, INPUT_PULLUP);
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
  Serial.printf("\r\nJunkyard Plus TX, my ID %08lX, input: %s, %u dBm%s%s\r\n", (unsigned long)my_id,
                ppm_mode ? "PPM" : "sticks", (unsigned)TX_POWER_DBM, LONG_RANGE ? ", long range" : "",
                bind_mode ? ", BIND" : "");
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
  static const uint16_t alarm_mv = RX_BATT_ALARM_MV;
  bool batt_low = linked && alarm_mv > 0 && rx_batt_mv > 0 && rx_batt_mv < alarm_mv;
  uint16_t part = now % 1000;
  if (!have_input)    led(part < 60 || (part > 180 && part < 240));
  else if (batt_low)  led(part < 60 || (part > 180 && part < 240) || (part > 360 && part < 420));
  else if (linked)    led(true);
  else                led(part < 60);

  if (now - last_print > 1000) {
    last_print = now;
    if (!have_input) { Serial.printf("TX ch %c  no input: nothing is sent\r\n", 'A' + saved.flying); return; }
    Serial.printf("TX ch %c  %u %u %u %u  %u %u  %u %u", 'A' + saved.flying,
                  us[0], us[1], us[2], us[3], us[4], us[5], us[6], us[7]);
#if HAS_STICKS
    if (!ppm_mode) Serial.printf("  rates %s", digitalRead(PIN_RATES) == LOW ? "LOW" : "high");
#endif
    if (linked) {
      Serial.printf("  link %u %%", link_quality());
      if (rx_batt_mv) Serial.printf("  RX %u.%02u V%s", rx_batt_mv / 1000, (rx_batt_mv % 1000) / 10, batt_low ? " LOW" : "");
    } else {
      Serial.print("  no receiver");
    }
    Serial.println(throttle_unlocked ? "" : "  (throttle held low until the stick is at low)");
  }
}

/* ============================== IDEAS TO TRY NEXT ==============================
 *  - A buzzer on a free pin that beeps with the battery alarm.
 *  - Flight modes: switch A chooses a second set of rates and expo.
 *  - A 3-position switch on one analog pin: two resistors give three voltages.
 *  - Model memories: keep several Saved blocks and choose one at switch-on.
 *  - Measure the transmitter's own battery on a free ADC1 pin (32..39 are all used by the pots: drop a knob).
 */
