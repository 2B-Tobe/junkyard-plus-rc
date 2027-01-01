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
 * junkyard_hop.h - the part that is the same in the Hop transmitter and the Hop receiver.
 *
 * It hides the differences between the two chips, so the sketches read the same on both:
 *   ESP32            (for example ESP32-WROOM-32E / 32UE modules and DevKit boards)
 *   ESP8266/ESP8285  (for example the DOIT "ESP-M" boards)
 *
 * What is in here:
 *   0. the radio settings: transmit power and long range mode
 *   1. the board's button and LED
 *   2. the packet that goes over the air, the radio (ESP-NOW) and the three channels
 *   3. the chip's own unique number, used as the bind ID
 *   4. a small memory that survives switching off
 *   5. servo outputs (receiver only)
 *
 * The same file sits in the JunkyardHopTX and the JunkyardHopRX folder. If you change it, copy it to the other.
 * The Hop set talks only to Hop units (packets marked "JYP2"): Plus and simple units ignore it, and the other way.
 */
#pragma once
#include <Arduino.h>

#if defined(ESP32)
  #include <WiFi.h>
  #include <esp_wifi.h>
  #include <esp_now.h>
  #include <Preferences.h>
#elif defined(ESP8266)
  #include <ESP8266WiFi.h>
  #include <EEPROM.h>
  extern "C" {
    #include <espnow.h>
    #include <user_interface.h>
  }
  #ifdef JUNKYARD_SERVOS
    #include <Servo.h>
  #endif
#else
  #error "This project is for an ESP32 or an ESP8266 / ESP8285 board"
#endif

/* ============================== 0. RADIO SETTINGS (the same in TX and RX) ==============================
 * TX_POWER_DBM   transmit power. In Europe the limit is 20 dBm (100 mW) INCLUDING the antenna gain, so with a
 *                2 dBi antenna use 18 or less. Lower power is also a simple way to do a range check on the ground.
 * LONG_RANGE     1 = Espressif's long range mode: a slower bit rate that reaches further. ESP32 only, and BOTH
 *                units must have it. It makes every packet longer on the air, so the transmitter then sends
 *                half as often, to keep the air time on each channel low. Try it: results vary.
 */
#define TX_POWER_DBM  18
#define LONG_RANGE    0

#if LONG_RANGE && !defined(ESP32)
  #error "Long range mode is for the ESP32 only: set LONG_RANGE to 0 for this board"
#endif
/* The transmitter sends one packet every SLOT_MS, each time on the next of the three channels: A, B, C, A, B ...
 * So each channel gets a packet every CHANNEL_MS (3 slots). The receiver listens on one channel only. */
#if LONG_RANGE
  #define SLOT_MS 20           /* a packet every 20 ms; on each channel every 60 ms = 16 a second */
#else
  #define SLOT_MS 10           /* a packet every 10 ms; on each channel every 30 ms = 33 a second */
#endif
/* Why not faster: one packet is about 0.73 ms on the air. One every 10 ms is 7.3 % air time, under the 10 %
 * that EN 300 328 allows for a transmitter that does not listen before it sends. */
#define CHANNEL_MS (3 * SLOT_MS)

/* ============================== 1. BUTTON AND LED ==============================
 * ESP32:  a push button from IO23 to GND (the chip's own pull-up is used, no resistor needed),
 *         and a LED with 330 ohm in series from IO21 to GND.
 *         These two pins have no special job at start-up, so the button may be held while switching on.
 * ESP-M:  the board's own FLASH button (GPIO0) and LED "L".
 *         Careful: holding FLASH WHILE switching on starts the chip's programming mode and the sketch does
 *         not run. That is why bind is "press it just AFTER switching on, while the LED is lit".
 */
#ifndef PIN_BUTTON
  #if defined(ESP32)
    #define PIN_BUTTON 23
  #else
    #define PIN_BUTTON 0
  #endif
#endif
#ifndef PIN_LED
  #if defined(ESP32)
    #define PIN_LED 21       /* LED + 330 ohm from this pin to GND */
    #define LED_ON  HIGH
  #else
    #define PIN_LED 16       /* LED "L" on the DOIT ESP-M boards. Stays dark? Try 2 */
    #define LED_ON  LOW      /* this LED lights when the pin is LOW */
  #endif
#endif

static inline void led(bool on)       { if (PIN_LED != 255) digitalWrite(PIN_LED, on ? LED_ON : !LED_ON); }   /* 255 = no LED */
static inline bool button_down(void)  { return digitalRead(PIN_BUTTON) == LOW; }

/* n blinks, each ms on and ms off. The program waits while it blinks. */
static inline void blink(uint8_t n, uint16_t ms)
{
  for (uint8_t i = 0; i < n; i++) { led(true); delay(ms); led(false); delay(ms); }
}

/* Lights the LED for 2 seconds after switching on. Returns true if the button was pressed in that time. */
static inline bool button_pressed_at_start(void)
{
  bool pressed = false;
  led(true);
  for (uint32_t t0 = millis(); millis() - t0 < 2000; ) {
    if (button_down()) { pressed = true; break; }
    delay(5);
  }
  led(false);
  while (button_down()) delay(5);        /* wait until it is let go */
  delay(50);
  return pressed;
}

/* Receiver: a bind plug (signal to GND on the battery header) or the button, held at switch-on, means bind.
 * Unlike button_pressed_at_start() this does not wait for it to be let go, so the plug may stay in until bound. */
static inline bool bind_at_start(void)
{
  led(true);
  for (uint32_t t0 = millis(); millis() - t0 < 2000; ) {
    if (button_down()) { led(false); return true; }
    delay(5);
  }
  led(false);
  return false;
}

/* ============================== 2. THE PACKET, THE RADIO AND THE THREE CHANNELS ==============================
 * ESP-NOW sends short packets straight from one ESP to another over the Wi-Fi radio: no router, no password.
 * Everything here is sent "to everyone" (broadcast). The tx_id inside the packet says whose it is.
 *
 * How a disturbed channel is survived, the simple way:
 *   - The TRANSMITTER sends every packet on the next channel in turn: A, B, C, A, B, C ... (see SLOT_MS).
 *     It always uses all three, so it never has to know which one is bad.
 *   - The RECEIVER stays on one channel. If it hears nothing there for a short while (HOP_MS in the
 *     receiver), it simply moves to the next channel. The transmitter is already sending there too.
 *   - No clocks have to agree, and nothing has to be set: the receiver always finds the transmitter.
 *   - The servos hold their position during a move; the failsafe only comes after half a second of nothing.
 *
 * The receiver's answer (TYPE_ALIVE) carries two pieces of telemetry in us[]:
 *   us[0]  the receiver's battery in millivolts (0 = not measured)
 *   us[1]  how many packets the receiver got in the last second (link quality)
 */
#define LINK_MAGIC  0x4A595032u          /* "JYP2": packets from anything else are ignored */
#define TYPE_DATA   1                    /* transmitter -> receiver: the stick positions */
#define TYPE_BIND   2                    /* transmitter -> receiver: "this is my ID, remember it" */
#define TYPE_ALIVE  3                    /* receiver -> transmitter: "I hear you" + telemetry */
#define CHANNELS    8

struct __attribute__((packed)) Packet {
  uint32_t magic;                        /* always LINK_MAGIC */
  uint32_t tx_id;                        /* the transmitter's unique number */
  uint8_t  type;                         /* TYPE_DATA, TYPE_BIND or TYPE_ALIVE */
  uint8_t  count;                        /* goes up by one with every packet */
  uint16_t us[CHANNELS];                 /* servo positions in microseconds, 1000 .. 1500 .. 2000 */
};

/* The three channels A, B, C. These Wi-Fi channels do not overlap each other. Same list in TX and RX. */
static const uint8_t WIFI_CHANNEL[3] = { 1, 6, 11 };

/* You write this function in the sketch. It is called for every good packet that arrives.
 * It is called from the radio's own task: keep it short, only store what came in. */
void packet_received(const Packet &p);

static inline void junk_received(const uint8_t *data, int len)
{
  if (len != (int)sizeof(Packet)) return;
  Packet p;
  memcpy(&p, data, sizeof p);
  if (p.magic != LINK_MAGIC) return;
  packet_received(p);
}

/* each chip (and each version of the ESP32 package) wants its own shape of receive function */
#if defined(ESP32) && ESP_ARDUINO_VERSION_MAJOR >= 3
  static void junk_cb(const esp_now_recv_info_t *info, const uint8_t *data, int len) { (void)info; junk_received(data, len); }
#elif defined(ESP32)
  static void junk_cb(const uint8_t *mac, const uint8_t *data, int len) { (void)mac; junk_received(data, len); }
#else
  static void junk_cb(uint8_t *mac, uint8_t *data, uint8_t len) { (void)mac; junk_received(data, len); }
#endif

static uint8_t EVERYONE[6] = { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };

/* tune the radio to a Wi-Fi channel (1..13) */
static inline void radio_channel(uint8_t wifi_channel)
{
#if defined(ESP32)
  esp_wifi_set_channel(wifi_channel, WIFI_SECOND_CHAN_NONE);
#else
  wifi_set_channel(wifi_channel);
#endif
}

/* start the radio. Returns false if it did not start. */
static inline bool radio_begin(uint8_t wifi_channel)
{
  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
#if defined(ESP32)
  esp_wifi_set_ps(WIFI_PS_NONE);                     /* no power saving: it would miss packets */
  #if LONG_RANGE
    esp_wifi_set_protocol(WIFI_IF_STA, WIFI_PROTOCOL_LR);
  #endif
  esp_wifi_set_max_tx_power((int8_t)(TX_POWER_DBM * 4));   /* the chip counts in quarter dBm */
  radio_channel(wifi_channel);
  if (esp_now_init() != ESP_OK) return false;
  esp_now_register_recv_cb(junk_cb);
  esp_now_peer_info_t everyone = {};
  memcpy(everyone.peer_addr, EVERYONE, 6);
  everyone.channel = 0;                              /* 0 = whatever channel the radio is on */
  everyone.encrypt = false;
  everyone.ifidx   = WIFI_IF_STA;
  esp_now_add_peer(&everyone);
#else
  WiFi.persistent(false);
  wifi_set_sleep_type(NONE_SLEEP_T);
  WiFi.setOutputPower((float)TX_POWER_DBM);
  radio_channel(wifi_channel);
  if (esp_now_init() != 0) return false;
  esp_now_set_self_role(ESP_NOW_ROLE_COMBO);         /* may send and receive */
  esp_now_register_recv_cb(junk_cb);
  esp_now_add_peer(EVERYONE, ESP_NOW_ROLE_COMBO, 0, NULL, 0);
#endif
  return true;
}

/* send one packet to everyone on the current channel */
static inline void radio_send(const Packet &p)
{
  esp_now_send(EVERYONE, (uint8_t *)&p, sizeof p);
}

/* ============================== 3. THE CHIP'S UNIQUE NUMBER ==============================
 * Every ESP gets its own address in the factory. We take the part of it that differs from chip to chip.
 * The transmitter puts this number in every packet; the receiver remembers it at bind.
 */
static inline uint32_t chip_id(void)
{
#if defined(ESP32)
  uint32_t id = (uint32_t)(ESP.getEfuseMac() >> 16);
#else
  uint32_t id = ESP.getChipId();
#endif
  return id ? id : 1;                                /* 0 means "not bound", so never use it as an ID */
}

/* ============================== 4. MEMORY ==============================
 * Keeps one small block of settings while the power is off.
 * memory_load returns false if nothing (or a block of another size) was stored.
 */
#if defined(ESP32)
  static Preferences junk_prefs;
  static inline bool memory_load(void *data, size_t len)
  {
    junk_prefs.begin("junkplus", false);
    return junk_prefs.getBytes("data", data, len) == len;
  }
  static inline void memory_save(const void *data, size_t len)
  {
    junk_prefs.putBytes("data", data, len);
  }
#else
  static inline bool memory_load(void *data, size_t len)
  {
    EEPROM.begin(128);
    if (len > 120 || EEPROM.read(0) != 0xA6 || EEPROM.read(1) != (uint8_t)len) return false;
    for (size_t i = 0; i < len; i++) ((uint8_t *)data)[i] = EEPROM.read(2 + i);
    return true;
  }
  static inline void memory_save(const void *data, size_t len)
  {
    EEPROM.write(0, 0xA6);
    EEPROM.write(1, (uint8_t)len);
    for (size_t i = 0; i < len; i++) EEPROM.write(2 + i, ((const uint8_t *)data)[i]);
    EEPROM.commit();
  }
#endif

/* ============================== 5. SERVO OUTPUTS (receiver) ==============================
 * servo_begin(n, pin) starts the pulses on a pin, servo_write(n, us) sets the position (1000..2000).
 * A servo pulse comes 50 times a second and is 1 to 2 thousandths of a second long.
 */
#ifdef JUNKYARD_SERVOS
  #if defined(ESP32)
    static uint8_t junk_servo_pin[CHANNELS];
    static inline void servo_write(uint8_t n, uint16_t us)
    {
      uint32_t duty = (uint32_t)us * 65536u / 20000u;          /* 16 bit timer, 20000 us per pulse period */
      #if ESP_ARDUINO_VERSION_MAJOR >= 3
        ledcWrite(junk_servo_pin[n], duty);
      #else
        ledcWrite(n, duty);
      #endif
    }
    static inline void servo_begin(uint8_t n, uint8_t pin)
    {
      junk_servo_pin[n] = pin;
      #if ESP_ARDUINO_VERSION_MAJOR >= 3
        ledcAttach(pin, 50, 16);
      #else
        ledcSetup(n, 50, 16);
        ledcAttachPin(pin, n);
      #endif
    }
  #else
    static Servo junk_servo[CHANNELS];
    static inline void servo_begin(uint8_t n, uint8_t pin) { junk_servo[n].attach(pin, 900, 2100); }
    static inline void servo_write(uint8_t n, uint16_t us) { junk_servo[n].writeMicroseconds(us); }
  #endif
#endif
