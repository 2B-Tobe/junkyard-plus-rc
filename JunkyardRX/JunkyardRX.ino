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
 * JunkyardRX - the receiver of a simple 4 channel radio control set.
 *
 * Runs on an ESP32 or on an ESP8266 / ESP8285 board. Works with JunkyardTX on either chip.
 * Arduino IDE board:  ESP32 Dev Module   or   DOIT ESP-Mx DevKit (ESP8285)
 *
 * HOW TO USE
 *   Bind      Switch on with the bind plug in (signal to GND on the battery header), or press the button
 *             while the LED is lit in the first 2 seconds. LED flickers. Take the plug out once bound.
 *             Then do the same on the transmitter. LED steady = bound, and it is remembered.
 *             A receiver that has never been bound goes to bind by itself.
 *   Channel   Chosen on the transmitter. The receiver looks on all three flying channels for its own
 *             transmitter: at bind, and whenever it hears nothing for a second.
 *   Failsafe  Half a second without packets: the servos go to FAILSAFE_US below.
 *   Nothing comes out of the servo pins until the first packet after switching on.
 *
 * LED         steady = packets arriving         slow blink = no transmitter         flicker = bind
 *
 * Servos need 5 V from their own supply (or the board's 5 V pin for one small servo). Join the grounds.
 * Only the signal wire goes to the pin.
 */
#define JUNKYARD_SERVOS                      /* asks junkyard.h for the servo functions */
#include "junkyard.h"

/* ============================== SETTINGS ============================== */
#if defined(ESP32)
  static const uint8_t PIN_SERVO[CHANNELS] = { 16, 17, 18, 19 };   /* aileron, elevator, throttle, rudder */
#else
  static const uint8_t PIN_SERVO[CHANNELS] = { 5, 4, 14, 12 };     /* "D1 D2 D5 D6" on the ESP-M board */
#endif

/* where the servos go when the transmitter is lost: centre, centre, throttle low, centre */
static const uint16_t FAILSAFE_US[CHANNELS] = { 1500, 1500, 1000, 1500 };

#define FAILSAFE_MS  500       /* this long without a packet: failsafe */
#define SEARCH_MS    1000      /* this long without a packet: look on the other flying channels */
#define LISTEN_MS    150       /* how long to listen on each channel while looking */

/* ============================== WHAT IS REMEMBERED ============================== */
struct Saved {
  uint8_t  version;            /* change this number when you change this struct */
  uint8_t  flying;             /* the flying channel (0, 1, 2) the transmitter was last found on */
  uint32_t tx_id;              /* the transmitter this receiver obeys. 0 = none yet */
};
#define SAVED_VERSION 1
static Saved saved;

/* ============================== WHAT CHANGES WHILE IT RUNS ============================== */
static uint8_t flying = 0;                       /* the flying channel the radio is on now */
static bool    servos_running = false;
static volatile bool     bind_mode = false;
static volatile uint32_t bind_id = 0;            /* the ID heard while in bind mode */
static volatile bool     new_packet = false;
static volatile uint32_t packet_ms = 0;          /* when the last good packet came */
static volatile uint16_t wanted_us[CHANNELS];    /* the positions in that packet */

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
    new_packet = true;
  }
}

static void next_flying_channel(void)
{
  flying = (uint8_t)((flying + 1) % 3);
  radio_channel(FLYING_CHANNEL[flying]);
}

/* tell the transmitter "I hear you" */
static void send_answer(void)
{
  Packet p;
  p.magic = LINK_MAGIC;
  p.tx_id = saved.tx_id;
  p.type  = TYPE_ALIVE;
  p.count = 0;
  for (uint8_t i = 0; i < CHANNELS; i++) p.us[i] = 0;
  radio_send(p);
}

/* ============================== START ============================== */
void setup()
{
  Serial.begin(115200);
  pinMode(PIN_BUTTON, INPUT_PULLUP);
  pinMode(PIN_LED, OUTPUT);
  led(false);

  if (!memory_load(&saved, sizeof saved) || saved.version != SAVED_VERSION || saved.flying > 2) {
    memset(&saved, 0, sizeof saved);                 /* nothing stored yet: not bound */
    saved.version = SAVED_VERSION;
  }
  flying = saved.flying;

  if (!radio_begin(FLYING_CHANNEL[flying])) {
    Serial.println("The radio did not start");
    for (;;) blink(1, 100);
  }

  bool pressed = bind_at_start();                  /* bind plug fitted, or the button held */
  bind_mode = pressed || saved.tx_id == 0;           /* never bound: bind by itself */

  if (bind_mode) Serial.println("\r\nJunkyard RX, BIND: waiting for a transmitter in bind");
  else           Serial.printf("\r\nJunkyard RX, bound to transmitter %08lX\r\n", (unsigned long)saved.tx_id);
}

/* ============================== ROUND AND ROUND ============================== */
void loop()
{
  static uint32_t hopped = 0, last_print = 0;
  static uint8_t  packets = 0;
  static bool     was_linked = false;
  uint32_t now = millis();

  /* ---- bind: listen on each flying channel in turn for a transmitter saying "this is my ID" ---- */
  if (bind_mode) {
    led((now / 60) & 1);
    if (bind_id == 0) {
      if (now - hopped > LISTEN_MS) { hopped = now; next_flying_channel(); }
    } else {
      saved.tx_id  = bind_id;
      saved.flying = flying;
      memory_save(&saved, sizeof saved);
      for (uint8_t n = 0; n < 10; n++) { send_answer(); delay(40); }     /* so the transmitter knows */
      packet_ms = millis();
      bind_mode = false;
      Serial.printf("BIND stored: transmitter %08lX\r\n", (unsigned long)saved.tx_id);
    }
    delay(1);
    return;
  }

  /* ---- a packet came: move the servos ---- */
  if (new_packet) {
    new_packet = false;
    if (!servos_running) {                           /* the first packet: start the servo pulses now */
      for (uint8_t i = 0; i < CHANNELS; i++) servo_begin(i, PIN_SERVO[i]);
      servos_running = true;
    }
    for (uint8_t i = 0; i < CHANNELS; i++) servo_write(i, wanted_us[i]);
    if (++packets >= 5) { packets = 0; send_answer(); }                  /* answer every fifth packet */
  }

  /* ---- how long since the last packet? ---- */
  uint32_t last = packet_ms;                         /* read it before the clock, so the age is never negative */
  uint32_t age  = millis() - last;
  bool linked   = servos_running && age < FAILSAFE_MS;

  /* ---- nothing for a second: the transmitter may have changed flying channel, go and look ---- */
  if (age > SEARCH_MS && now - hopped > LISTEN_MS) { hopped = now; next_flying_channel(); }

  /* ---- found it on another channel: remember that for the next switch-on ---- */
  if (linked && flying != saved.flying) {
    saved.flying = flying;
    memory_save(&saved, sizeof saved);
    Serial.printf("CHANNEL transmitter found on %c (Wi-Fi channel %u)\r\n", 'A' + flying, FLYING_CHANNEL[flying]);
  }

  /* ---- failsafe, once, at the moment the link is lost ---- */
  if (servos_running && was_linked && !linked) {
    for (uint8_t i = 0; i < CHANNELS; i++) servo_write(i, FAILSAFE_US[i]);
    Serial.println("FAILSAFE");
  }
  was_linked = linked;

  /* ---- LED and Serial Monitor ---- */
  led(linked ? true : (now / 500) & 1);
  if (now - last_print > 1000) {
    last_print = now;
    if (linked) Serial.printf("RX ch %c  %u %u %u %u\r\n", 'A' + flying, wanted_us[0], wanted_us[1], wanted_us[2], wanted_us[3]);
    else        Serial.println("RX no transmitter");
  }
  delay(1);
}

/* ============================== IDEAS TO TRY ==============================
 *  - Another failsafe: change FAILSAFE_US, or keep the last positions (do not write the servos at all).
 *  - Send the battery voltage back: put a reading in us[0] of the answer packet and print it in the transmitter.
 *  - More channels: make CHANNELS bigger in junkyard.h (both folders) and add pins to PIN_SERVO and FAILSAFE_US.
 *  - A PPM output for a flight controller, in place of the four servo pins.
 */
