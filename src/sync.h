// ESP-NOW link for the life counter. Boards with the same SYNC_TABLE hear each other; boards that
// have joined share one match.
#pragma once
#include <Arduino.h>
#include <WiFi.h>
#include <esp_now.h>
#include "sync_core.h"

#ifndef SYNC_TABLE
#define SYNC_TABLE 1  // boards only sync with others that have the same number (1-255)
#endif

class EspNowLifeSync {
 public:
  // Turns the radio on or off. Boards hear each other when it is on; they share a match once joined.
  void setEnabled(bool on) {
    if (on == enabled_) return;
    if (on) {
      if (!startRadio()) return;
      enabled_ = true;
    } else {
      if (core_) core_->leave(millis());
      stopRadio();
      enabled_ = false;
    }
  }
  bool enabled() const { return enabled_; }

  void join() { if (enabled_ && core_) core_->join(millis()); }
  void leave() { if (core_) core_->leave(millis()); }
  bool joined() const { return enabled_ && core_ && core_->joined(); }
  void newGame() { if (core_) core_->claim(); }
  int nearby() const { return enabled_ && core_ ? core_->nearby(millis()) : 0; }
  int connections() const { return enabled_ && core_ ? core_->joinedPeers(millis()) : 0; }
  bool linked() const { return enabled_ && core_ && core_->linked(millis()); }

  // True when the other board's match replaced `m`.
  bool poll(tabletop::Match &m) {
    if (!enabled_ || !core_) return false;
    uint8_t packet[kMax];
    size_t n;
    while (pop(packet, n)) core_->receive(packet, n, millis());
    return core_->tick(m, millis());
  }

 private:
  static constexpr int kSlots = 12, kMax = 250;
  static inline uint8_t slots_[kSlots][kMax];
  static inline uint8_t lengths_[kSlots];
  static inline volatile uint8_t head_ = 0, tail_ = 0;
  static inline portMUX_TYPE lock_ = portMUX_INITIALIZER_UNLOCKED;
  tabletop::LifeSyncCore *core_ = nullptr;
  bool enabled_ = false;

  bool startRadio() {
    WiFi.mode(WIFI_STA);
    WiFi.disconnect();
    if (esp_now_init() != ESP_OK) {
      Serial.println("ESP-NOW init failed; life sync is off");
      WiFi.mode(WIFI_OFF);
      return false;
    }
    esp_now_register_recv_cb(onReceive);
    esp_now_peer_info_t peer = {};
    memset(peer.peer_addr, 0xFF, 6);
    peer.channel = 0;
    peer.encrypt = false;
    if (esp_now_add_peer(&peer) != ESP_OK) {
      Serial.println("ESP-NOW broadcast peer failed; life sync is off");
      esp_now_deinit();
      WiFi.mode(WIFI_OFF);
      return false;
    }
    if (!core_) {
      uint8_t mac[6];
      WiFi.macAddress(mac);
      uint32_t id;
      memcpy(&id, mac + 2, 4);
      core_ = new tabletop::LifeSyncCore(SYNC_TABLE, id, transmit, nullptr);
    }
    Serial.printf("life sync on, table %d\n", SYNC_TABLE);
    return true;
  }

  void stopRadio() {
    esp_now_deinit();
    WiFi.mode(WIFI_OFF);
    portENTER_CRITICAL(&lock_);
    head_ = tail_ = 0;
    portEXIT_CRITICAL(&lock_);
  }

  // The radio's task calls this; the packet is queued and handled from loop().
  static void push(const uint8_t *data, int len) {
    if (len <= 0 || len > kMax) return;
    portENTER_CRITICAL(&lock_);
    const uint8_t next = (head_ + 1) % kSlots;
    if (next != tail_) {
      memcpy(slots_[head_], data, len);
      lengths_[head_] = len;
      head_ = next;
    }
    portEXIT_CRITICAL(&lock_);
  }

  static bool pop(uint8_t *out, size_t &n) {
    bool got = false;
    portENTER_CRITICAL(&lock_);
    if (tail_ != head_) {
      n = lengths_[tail_];
      memcpy(out, slots_[tail_], n);
      tail_ = (tail_ + 1) % kSlots;
      got = true;
    }
    portEXIT_CRITICAL(&lock_);
    return got;
  }

#if ESP_ARDUINO_VERSION_MAJOR >= 3
  static void onReceive(const esp_now_recv_info_t *, const uint8_t *data, int len) { push(data, len); }
#else
  static void onReceive(const uint8_t *, const uint8_t *data, int len) { push(data, len); }
#endif

  static void transmit(void *, const uint8_t *data, size_t len) {
    static const uint8_t all[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
    esp_now_send(all, data, len);
    delay(3);  // let the radio queue drain between chunks
  }
};
