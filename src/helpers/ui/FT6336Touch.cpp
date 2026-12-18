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
  #define FT6336_POLL_MS 50   // 20 Hz max — SoftDevice + shared Wire need headroom
#endif

#ifndef FT6336_RETRY_MS
  #define FT6336_RETRY_MS 5000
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

  // RAK14014-FT6336U::begin(): CIPHER_LOW 0xA0 == 0x02, then poke 0x02.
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
  write8(0xA5, 0x00); // POWER_MODE active
  write8(0xA4, 0x00); // G_MODE polling
  write8(0x86, 0x00); // CTRL keep-active
  delay(5);
  return true;
}

bool FT6336Touch::begin(uint8_t int_pin, uint8_t addr) {
  _int_pin = int_pin;
  _addr = addr;
  _ok = false;
  _bus_id = 0;
  _wire = nullptr;
  _was_down = false;
  _last_edge_ms = 0;
  _next_poll_ms = 0;

  ensureTouchRail();
  delay(50);

  // Probe once: Wire (Meshtastic) then Wire1. Lock to first success — never dual-poll.
  Wire.setPins(PIN_WIRE_SDA, PIN_WIRE_SCL);
  Wire.begin();
  delay(2);
  if (probeAndInit(Wire, 1)) {
    _ok = true;
  }

  if (!_ok) {
#if defined(PIN_WIRE1_SDA) && defined(PIN_WIRE1_SCL)
    Wire1.setPins(PIN_WIRE1_SDA, PIN_WIRE1_SCL);
    Wire1.begin();
    delay(2);
    if (probeAndInit(Wire1, 2)) {
      _ok = true;
    }
#endif
  }

  // Do NOT attachInterrupt on WB_IO6 (pin 10 = PIN_NFC2). SoftDevice GPIOTE on
  // NFC-capable pins is a known source of intermittent nRF52 faults under BLE.
  // Polling at FT6336_POLL_MS is enough and keeps I2C off the ISR path.
  pinMode(_int_pin, INPUT_PULLUP);

  _next_retry_ms = millis() + FT6336_RETRY_MS;
  return _ok;
}

void FT6336Touch::softRetry() {
  // Re-init registers on the locked bus only — never Wire.begin()/setPins again
  // (that races RTC/GPS/sensors and SoftDevice).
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

bool FT6336Touch::readTouch(uint16_t& rx, uint16_t& ry, bool& down) {
  down = false;
  if (!_wire) return false;

  // One transaction: TD_STATUS (0x02) + TOUCH1 X/Y (0x03..0x06) = 5 bytes.
  _wire->beginTransmission(_addr);
  _wire->write(0x02);
  if (_wire->endTransmission(false) != 0) return false;
  if (_wire->requestFrom((int)_addr, 5) != 5) return false;

  uint8_t status = _wire->read();
  uint8_t xh = _wire->read();
  uint8_t xl = _wire->read();
  uint8_t yh = _wire->read();
  uint8_t yl = _wire->read();

  uint8_t n = status & 0x0F;
  if (n == 0 || n > 2) return true; // bus OK, no finger

  rx = ((uint16_t)(xh & 0x0F) << 8) | xl;
  ry = ((uint16_t)(yh & 0x0F) << 8) | yl;
  if (rx > 400 || ry > 400) return true;
  down = true;
  return true;
}

bool FT6336Touch::pollPhysical(int16_t& x, int16_t& y) {
  uint32_t now = millis();

  if (!_ok) {
    softRetry();
    return false;
  }
  if (!_wire) return false;

  // Rate-limit: shared Wire also serves RTC / GPS / env sensors under SoftDevice.
  if ((int32_t)(now - _next_poll_ms) < 0) return false;
  _next_poll_ms = now + FT6336_POLL_MS;

  uint16_t rx = 0, ry = 0;
  bool down = false;
  if (!readTouch(rx, ry, down)) {
    // Bus error — schedule soft retry, don't hammer.
    _ok = false;
    _next_retry_ms = now + 1000;
    return false;
  }

  if (!down) {
    _was_down = false;
    return false;
  }

  if (_was_down || (now - _last_edge_ms) < 180) {
    _was_down = true;
    return false;
  }
  _was_down = true;
  _last_edge_ms = now;

  y = (int16_t)rx;
  x = (int16_t)(FT_NATIVE_H - (int16_t)ry);
  if (x < 0) x = 0;
  if (y < 0) y = 0;
  if (x > 319) x = 319;
  if (y > 239) y = 239;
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
