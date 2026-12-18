// Keeps two life trackers equal over any packet link (ESP-NOW in the app, a simulation in the test).
// The state is split into chunks because one ESP-NOW packet holds 250 bytes. The whole state is
// re-sent every second and a half, so a lost packet only delays the sync. The newest edit wins:
// each edit raises a counter, and if both sides edit at once the higher device id wins.
// Boards hear each other as soon as they are on, but only boards that have joined share a match.
#pragma once
#include <stdint.h>
#include <string.h>
#include "table_state.h"

namespace tabletop {

class LifeSyncCore {
 public:
  using Tx = void (*)(void *ctx, const uint8_t *data, size_t len);
  static constexpr size_t CHUNK = 192;
  static constexpr size_t CHUNKS = (sizeof(Match) + CHUNK - 1) / CHUNK;
  static constexpr size_t HEADER = 16;
  static constexpr uint32_t BEAT_MS = 1500, LINK_MS = 5000;
  static_assert(CHUNKS <= 8, "the chunk mask is one byte");

  LifeSyncCore(uint8_t table, uint32_t id, Tx tx, void *ctx) : table_(table), id_(id), tx_(tx), ctx_(ctx) {}

  static constexpr size_t MAX_PEERS = 8;

  // Other boards heard in the last few seconds, and how many of those have joined.
  int nearby(uint32_t now) const { return count(now, false); }
  int joinedPeers(uint32_t now) const { return count(now, true); }
  bool joined() const { return joined_; }
  // True while this board has joined and at least one other joined board is in range.
  bool linked(uint32_t now) const { return joined_ && joinedPeers(now) > 0; }

  void join(uint32_t now) {
    if (joined_) return;
    joined_ = true;
    sendAt_ = now;  // tell the others at once
  }
  void leave(uint32_t now) {
    if (!joined_) return;
    joined_ = false;
    have_ = false;
    sendAt_ = now;
  }
  // Call when this board starts a new game, so that its match beats any older one it joins.
  void claim() { rev_ += 1u << 20; }

  void receive(const uint8_t *data, size_t len, uint32_t now) {
    if (len < HEADER || data[0] != 'M' || data[1] != 'L' || data[2] != table_) return;
    const uint8_t idx = data[3], count = data[4], n = data[5];
    uint32_t sender, rev;
    memcpy(&sender, data + 8, 4);
    memcpy(&rev, data + 12, 4);
    if (sender == id_ || count != CHUNKS || idx >= count) return;
    const size_t expect = idx + 1 < count ? CHUNK : sizeof(Match) - CHUNK * (count - 1);
    if (n != expect || len != HEADER + n) return;
    notePeer(sender, data[6] & 1, now);
    if (!joined_ || !(data[6] & 1)) return;  // only joined boards share a match
    if (rev != asmRev_ || sender != asmSender_) {
      asmRev_ = rev;
      asmSender_ = sender;
      mask_ = 0;
    }
    memcpy(buf_ + idx * CHUNK, data + HEADER, n);
    mask_ |= 1 << idx;
    if (mask_ != (1 << CHUNKS) - 1) return;
    mask_ = 0;
    Match incoming;
    memcpy(&incoming, buf_, sizeof(Match));
    if (!incoming.valid()) return;
    if (have_ && !(rev > candRev_ || (rev == candRev_ && sender > candSender_))) return;
    memcpy(&cand_, &incoming, sizeof(Match));
    candRev_ = rev;
    candSender_ = sender;
    have_ = true;
  }

  // Call often. Returns true when the other device's state replaced m.
  bool tick(Match &m, uint32_t now) {
    if (!started_) {
      memcpy(&last_, &m, sizeof(Match));
      started_ = true;
      sendAt_ = now;
    }
    if (memcmp(&m, &last_, sizeof(Match)) != 0) {  // edited here
      memcpy(&last_, &m, sizeof(Match));
      ++rev_;
      burst_ = 2;
      sendAt_ = now;
    }
    bool changed = false;
    if (have_ && joined_) {
      have_ = false;
      if (candRev_ > rev_ || (candRev_ == rev_ && candSender_ > id_ && memcmp(&cand_, &m, sizeof(Match)) != 0)) {
        changed = memcmp(&cand_, &m, sizeof(Match)) != 0;
        memcpy(&m, &cand_, sizeof(Match));
        memcpy(&last_, &cand_, sizeof(Match));
        rev_ = candRev_;
      }
    }
    if (static_cast<int32_t>(now - sendAt_) >= 0) {
      send(m);
      if (burst_) {  // a couple of quick repeats, since broadcasts are not acknowledged
        --burst_;
        sendAt_ = now + 50;
      } else {
        sendAt_ = now + BEAT_MS;
      }
    }
    return changed;
  }

 private:
  void send(const Match &m) {
    uint8_t packet[HEADER + CHUNK];
    for (size_t i = 0; i < CHUNKS; ++i) {
      const size_t n = i + 1 < CHUNKS ? CHUNK : sizeof(Match) - CHUNK * (CHUNKS - 1);
      memset(packet, 0, HEADER);
      packet[0] = 'M';
      packet[1] = 'L';
      packet[2] = table_;
      packet[3] = i;
      packet[4] = CHUNKS;
      packet[5] = n;
      packet[6] = joined_ ? 1 : 0;
      memcpy(packet + 8, &id_, 4);
      memcpy(packet + 12, &rev_, 4);
      memcpy(packet + HEADER, reinterpret_cast<const uint8_t *>(&m) + i * CHUNK, n);
      tx_(ctx_, packet, HEADER + n);
    }
  }

  struct Peer {
    uint32_t id = 0, at = 0;
    bool joined = false, used = false;
  };

  int count(uint32_t now, bool onlyJoined) const {
    int n = 0;
    for (const Peer &p : peers_)
      if (p.used && now - p.at < LINK_MS && (!onlyJoined || p.joined)) ++n;
    return n;
  }

  void notePeer(uint32_t id, bool joined, uint32_t now) {
    Peer *slot = nullptr;
    for (Peer &p : peers_) {
      if (p.used && p.id == id) { slot = &p; break; }
      if (!slot && (!p.used || now - p.at >= LINK_MS)) slot = &p;
    }
    if (!slot) return;
    slot->used = true;
    slot->id = id;
    slot->at = now;
    slot->joined = joined;
  }

  uint8_t table_;
  uint32_t id_;
  Tx tx_;
  void *ctx_;
  Match last_, cand_;
  uint8_t buf_[sizeof(Match)] = {};
  uint32_t rev_ = 0, candRev_ = 0, candSender_ = 0, asmRev_ = 0, asmSender_ = 0, sendAt_ = 0;
  uint8_t mask_ = 0, burst_ = 0;
  bool started_ = false, have_ = false, joined_ = false;
  Peer peers_[MAX_PEERS];
};

}  // namespace tabletop
