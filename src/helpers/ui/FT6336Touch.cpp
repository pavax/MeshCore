#ifdef RAK_WISMESHTAP

#include "FT6336Touch.h"

#ifndef DISPLAY_SCALE_X
  #define DISPLAY_SCALE_X 2.5f
#endif
#ifndef DISPLAY_SCALE_Y
  #define DISPLAY_SCALE_Y 3.75f
#endif

#ifndef PIN_3V3_EN
  #define PIN_3V3_EN 34
#endif

#ifndef FT6336_POLL_MS
  #define FT6336_POLL_MS 20   // ~50 Hz — catch finger-down quickly
#endif
#ifndef FT6336_RETRY_MS
  #define FT6336_RETRY_MS 5000
#endif
// Release-path (center/title) brush floor. L/R fires on down with hold=0.
#ifndef FT6336_HOLD_MS
  #define FT6336_HOLD_MS 10
#endif
// Near-zero between gestures; _emitted blocks double-fire within one contact.
#ifndef FT6336_COOLDOWN_MS
  #define FT6336_COOLDOWN_MS 0
#endif
// Max travel still treated as a tap (above this without horiz swipe → ignore).
#ifndef FT6336_MAX_MOVE
  #define FT6336_MAX_MOVE 14
#endif
// Vertical-dominant: not page nav; used to arm vertical content-scroll gestures.
#ifndef FT6336_VERT_CANCEL
  #define FT6336_VERT_CANCEL 10
#endif
// Horizontal swipe → page prev/next (physical landscape px).
#ifndef FT6336_SWIPE_MIN
  #define FT6336_SWIPE_MIN 36
#endif
// Vertical swipe → content scroll (chats list/thread). Same travel as horiz page swipe.
#ifndef FT6336_VERT_SCROLL_MIN
  #define FT6336_VERT_SCROLL_MIN FT6336_SWIPE_MIN
#endif
// Logical L/R strips (match HomeScreen); content band only (not title).
#ifndef FT6336_LR_LEFT_MAX
  #define FT6336_LR_LEFT_MAX 36
#endif
#ifndef FT6336_LR_RIGHT_MIN
  #define FT6336_LR_RIGHT_MIN 92
#endif
#ifndef FT6336_LR_TOP
  #define FT6336_LR_TOP 12
#endif

static const int16_t FT_NATIVE_H = 320;

static void ensureTouchRail() {
  pinMode(PIN_3V3_EN, OUTPUT);
  digitalWrite(PIN_3V3_EN, HIGH);
}

bool FT6336Touch::write8(uint8_t reg, uint8_t val) {
  if (!_wire) return false;
  _wire->beginTransmission(_addr);
  _wire->write(reg);
  _wire->write(val);
  return _wire->endTransmission() == 0;
}

uint8_t FT6336Touch::read8(uint8_t reg) {
  if (!_wire) return 0xFF;
  _wire->beginTransmission(_addr);
  _wire->write(reg);
  if (_wire->endTransmission(false) != 0) return 0xFF;
  if (_wire->requestFrom((int)_addr, 1) != 1) return 0xFF;
  return _wire->read();
}

bool FT6336Touch::probeAndInit(TwoWire& wire, uint8_t bus_id) {
  _wire = &wire;
  _bus_id = bus_id;

  uint8_t cipher = read8(0xA0);
  if (cipher != 0x02) {
    write8(0xA5, 0x00);
    delay(20);
    cipher = read8(0xA0);
  }
  if (cipher != 0x02) {
    _wire->beginTransmission(_addr);
    if (_wire->endTransmission() != 0) {
      _wire = nullptr;
      _bus_id = 0;
      return false;
    }
  }

  write8(0x02, 0x01);
  write8(0xA5, 0x00);
  write8(0xA4, 0x00);
  write8(0x86, 0x00);
  delay(5);
  return true;
}

bool FT6336Touch::begin(uint8_t int_pin, uint8_t addr) {
  _int_pin = int_pin;
  _addr = addr;
  _ok = false;
  _bus_id = 0;
  _wire = nullptr;
  _tracking = false;
  _cancel = false;
  _last_emit_ms = 0;
  _last_hold_ms = 0;
  _next_poll_ms = 0;

  ensureTouchRail();
  delay(50);

  Wire.setPins(PIN_WIRE_SDA, PIN_WIRE_SCL);
  Wire.begin();
  delay(2);
  if (probeAndInit(Wire, 1)) _ok = true;

  if (!_ok) {
#if defined(PIN_WIRE1_SDA) && defined(PIN_WIRE1_SCL)
    Wire1.setPins(PIN_WIRE1_SDA, PIN_WIRE1_SCL);
    Wire1.begin();
    delay(2);
    if (probeAndInit(Wire1, 2)) _ok = true;
#endif
  }

  // No attachInterrupt on WB_IO6 (NFC2 / SoftDevice).
  pinMode(_int_pin, INPUT_PULLUP);
  _next_retry_ms = millis() + FT6336_RETRY_MS;
  return _ok;
}

void FT6336Touch::softRetry() {
  if (!_wire || _bus_id == 0) return;
  if (millis() < _next_retry_ms) return;
  _next_retry_ms = millis() + FT6336_RETRY_MS;
  ensureTouchRail();
  uint8_t cipher = read8(0xA0);
  if (cipher == 0x02 || cipher != 0xFF) {
    write8(0xA5, 0x00);
    write8(0xA4, 0x00);
    write8(0x86, 0x00);
    _ok = true;
  }
}

bool FT6336Touch::readTouch(uint16_t& rx, uint16_t& ry, uint8_t& npoints) {
  npoints = 0;
  if (!_wire) return false;

  _wire->beginTransmission(_addr);
  _wire->write(0x02);
  if (_wire->endTransmission(false) != 0) return false;
  if (_wire->requestFrom((int)_addr, 5) != 5) return false;

  uint8_t status = _wire->read();
  uint8_t xh = _wire->read();
  uint8_t xl = _wire->read();
  uint8_t yh = _wire->read();
  uint8_t yl = _wire->read();

  npoints = status & 0x0F;
  if (npoints == 0 || npoints > 2) {
    npoints = 0;
    return true;
  }

  rx = ((uint16_t)(xh & 0x0F) << 8) | xl;
  ry = ((uint16_t)(yh & 0x0F) << 8) | yl;
  if (rx > 400 || ry > 400) {
    npoints = 0;
    return true;
  }
  return true;
}

void FT6336Touch::toLandscape(uint16_t rx, uint16_t ry, int16_t& x, int16_t& y) {
  y = (int16_t)rx;
  x = (int16_t)(FT_NATIVE_H - (int16_t)ry);
  if (x < 0) x = 0;
  if (y < 0) y = 0;
  if (x > 319) x = 319;
  if (y > 239) y = 239;
}

bool FT6336Touch::pollPhysical(int16_t& x, int16_t& y) {
  uint32_t now = millis();

  if (!_ok) {
    softRetry();
    return false;
  }
  if (!_wire) return false;

  if ((int32_t)(now - _next_poll_ms) < 0) return false;
  _next_poll_ms = now + FT6336_POLL_MS;

  uint16_t rx = 0, ry = 0;
  uint8_t n = 0;
  if (!readTouch(rx, ry, n)) {
    _ok = false;
    _tracking = false;
    _next_retry_ms = now + 1000;
    return false;
  }

  // Multi-touch noise → cancel any in-progress gesture.
  if (n > 1) {
    _tracking = false;
    _cancel = true;
    return false;
  }

  if (n == 1) {
    if (!_tracking) {
      _tracking = true;
      _cancel = false;
      _emitted = false;
      _down_rx = rx;
      _down_ry = ry;
      _last_rx = rx;
      _last_ry = ry;
      _max_move = 0;
      _max_vert = 0;
      _max_horiz = 0;
      _down_ms = now;

      // L/R: fire immediately on finger-down (content band only).
      int16_t px, py;
      toLandscape(rx, ry, px, py);
      int16_t lx = (int16_t)(px / DISPLAY_SCALE_X);
      int16_t ly = (int16_t)(py / DISPLAY_SCALE_Y);
      if (ly >= FT6336_LR_TOP && (lx < FT6336_LR_LEFT_MAX || lx > FT6336_LR_RIGHT_MIN)) {
        if (FT6336_COOLDOWN_MS == 0 || (now - _last_emit_ms) >= (uint32_t)FT6336_COOLDOWN_MS) {
          x = px;
          y = py;
          _last_hold_ms = 0;
          _last_emit_ms = now;
          _emitted = true;
          return true;
        }
      }
      return false;
    }

    _last_rx = rx;
    _last_ry = ry;
    // Landscape: x = f(raw_y), y = f(raw_x) — vertical finger travel is |Δraw_x|.
    uint16_t vert = (rx > _down_rx) ? (rx - _down_rx) : (_down_rx - rx);
    uint16_t horiz = (ry > _down_ry) ? (ry - _down_ry) : (_down_ry - ry);
    if (vert > _max_vert) _max_vert = vert;
    if (horiz > _max_horiz) _max_horiz = horiz;
    uint16_t move = vert > horiz ? vert : horiz;
    if (move > _max_move) _max_move = move;

    // Vertical-dominant: arm cancel so L/R page strips / horiz swipe stay off.
    if (_max_vert >= FT6336_VERT_CANCEL && _max_vert >= _max_horiz) {
      _cancel = true;
    }

    // Vertical swipe → content scroll once (UI maps to KEY_UP/DOWN on chats only).
    if (!_emitted && _max_vert >= FT6336_VERT_SCROLL_MIN && _max_vert > _max_horiz) {
      int16_t x0, y0, x1, y1;
      toLandscape(_down_rx, _down_ry, x0, y0);
      toLandscape(_last_rx, _last_ry, x1, y1);
      (void)x0;
      (void)x1;
      // Finger down (y↑) → scroll toward previous/older; finger up → next/newer.
      _last_scroll_dir = (y1 > y0) ? (int8_t)-1 : (int8_t)1;
      x = (int16_t)(64 * DISPLAY_SCALE_X);
      y = (int16_t)(28 * DISPLAY_SCALE_Y);
      _last_hold_ms = 0;
      _last_emit_ms = now;
      _emitted = true;
      _cancel = true;
      return true;
    }

    // Horizontal swipe → page flip once (finger-left = next, finger-right = prev).
    if (!_emitted && !_cancel && _max_horiz >= FT6336_SWIPE_MIN && _max_horiz > _max_vert) {
      int16_t x0, y0, x1, y1;
      toLandscape(_down_rx, _down_ry, x0, y0);
      toLandscape(_last_rx, _last_ry, x1, y1);
      (void)y0;
      (void)y1;
      // Synthesize a side-strip tap so HomeScreen/ChatUI KEY_PREV/NEXT handlers run.
      const int16_t mid_y = (int16_t)(28 * DISPLAY_SCALE_Y); // content band
      if (x1 < x0) {
        x = (int16_t)(110 * DISPLAY_SCALE_X); // right strip → NEXT
        y = mid_y;
      } else {
        x = (int16_t)(18 * DISPLAY_SCALE_X);  // left strip → PREV
        y = mid_y;
      }
      _last_hold_ms = 0;
      _last_emit_ms = now;
      _emitted = true;
      return true;
    }
    return false;
  }

  // Finger up
  if (!_tracking) return false;

  bool already = _emitted;
  bool cancel = _cancel;
  uint16_t hold_rx = _down_rx;
  uint16_t hold_ry = _down_ry;
  uint32_t down_ms = _down_ms;
  uint16_t max_move = _max_move;
  uint16_t max_vert = _max_vert;
  uint16_t max_horiz = _max_horiz;
  _tracking = false;
  _cancel = false;
  _emitted = false;

  // L/R down, horiz page swipe, or vert content-scroll already fired — swallow release.
  if (already) return false;
  // Vertical-dominant without reaching scroll threshold: ignore (protect center activate).
  if (cancel) return false;
  if (max_vert >= FT6336_VERT_CANCEL && max_vert >= max_horiz) return false;
  // Messy brush without a clear horiz swipe — ignore (protect center activate).
  if (max_move > FT6336_MAX_MOVE && max_horiz < FT6336_SWIPE_MIN) return false;
  uint32_t held = now - down_ms;
  if (held < FT6336_HOLD_MS) return false;  // center brush floor
  if (FT6336_COOLDOWN_MS != 0 && (now - _last_emit_ms) < (uint32_t)FT6336_COOLDOWN_MS) return false;

  toLandscape(hold_rx, hold_ry, x, y);
  _last_hold_ms = (held > 65535) ? 65535 : (uint16_t)held;
  _last_emit_ms = now;
  return true;
}

bool FT6336Touch::pollLogical(int16_t& lx, int16_t& ly) {
  int16_t px, py;
  if (!pollPhysical(px, py)) return false;
  lx = (int16_t)(px / DISPLAY_SCALE_X);
  ly = (int16_t)(py / DISPLAY_SCALE_Y);
  if (lx < 0) lx = 0;
  if (ly < 0) ly = 0;
  if (lx > 127) lx = 127;
  if (ly > 63) ly = 63;
  return true;
}

#endif
