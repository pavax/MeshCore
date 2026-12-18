#pragma once

#ifdef RAK_WISMESHTAP

#include <Arduino.h>
#include <Wire.h>

/**
 * FT6336U (RAK14014) touch — SoftDevice-safe + intentional-tap filtering.
 *
 * L/R page strips: emit on finger-**down** (near-zero hold/cooldown).
 * Horizontal swipe: page prev/next once travel crosses threshold.
 * Center/title/activate: emit on finger-**release** (UI applies longer hold).
 * Vertical swipe: not page nav — emits content-scroll direction for chats/lists.
 */
class FT6336Touch {
public:
  bool begin(uint8_t int_pin = 10, uint8_t addr = 0x38);
  bool pollPhysical(int16_t& x, int16_t& y);
  bool pollLogical(int16_t& lx, int16_t& ly);
  bool isReady() const { return _ok; }
  uint8_t busId() const { return _bus_id; }
  // Hold duration of the last emitted tap (ms) — UI can require longer for center/activate.
  uint16_t lastHoldMs() const { return _last_hold_ms; }
  // Vertical content scroll from last poll: -1 = finger down / prev, +1 = finger up / next, 0 = none.
  // Cleared on read so each swipe steps once.
  int8_t consumeScrollDir() {
    int8_t d = _last_scroll_dir;
    _last_scroll_dir = 0;
    return d;
  }

private:
  TwoWire* _wire = nullptr;
  uint8_t _addr = 0x38;
  uint8_t _int_pin = 10;
  uint8_t _bus_id = 0;
  bool _ok = false;

  // Tap filter state (logical/physical landscape coords while tracking)
  bool _tracking = false;
  bool _cancel = false;
  bool _emitted = false;   // already fired this gesture (L/R down, horiz/vert swipe)
  uint16_t _down_rx = 0, _down_ry = 0;
  uint16_t _last_rx = 0, _last_ry = 0;
  uint16_t _max_move = 0;
  uint16_t _max_vert = 0;  // landscape Y travel (raw X) — vertical swipe
  uint16_t _max_horiz = 0; // landscape X travel (raw Y)
  uint32_t _down_ms = 0;
  uint32_t _last_emit_ms = 0;
  uint16_t _last_hold_ms = 0;
  int8_t _last_scroll_dir = 0;
  uint32_t _next_poll_ms = 0;
  uint32_t _next_retry_ms = 0;

  bool probeAndInit(TwoWire& wire, uint8_t bus_id);
  bool readTouch(uint16_t& rx, uint16_t& ry, uint8_t& npoints);
  uint8_t read8(uint8_t reg);
  bool write8(uint8_t reg, uint8_t val);
  void softRetry();
  static void toLandscape(uint16_t rx, uint16_t ry, int16_t& x, int16_t& y);
};

#endif
