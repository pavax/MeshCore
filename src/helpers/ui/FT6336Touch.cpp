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

// Native FT6336 portrait height used by Meshtastic landscape transform.
static const int16_t FT_NATIVE_H = 320;

volatile static uint8_t s_ft_irq = 0;
static void ft_irq_isr() { s_ft_irq = 1; }

static void ensureTouchRail() {
  pinMode(PIN_3V3_EN, OUTPUT);
  digitalWrite(PIN_3V3_EN, HIGH);
}

bool FT6336Touch::write8(uint8_t reg, uint8_t val) {
  _wire->beginTransmission(_addr);
  _wire->write(reg);
  _wire->write(val);
  return _wire->endTransmission() == 0;
}

uint8_t FT6336Touch::read8(uint8_t reg) {
  _wire->beginTransmission(_addr);
  _wire->write(reg);
  if (_wire->endTransmission(false) != 0) return 0xFF;
  if (_wire->requestFrom((int)_addr, 1) != 1) return 0xFF;
  return _wire->read();
}

bool FT6336Touch::probeAndInit(TwoWire& wire, uint8_t bus_id) {
  _wire = &wire;
  _bus_id = bus_id;

  // RAK14014-FT6336U::begin() checks CIPHER_LOW (0xA0) == 0x02, then write 0x02=0x01.
  uint8_t cipher = read8(0xA0);
  if (cipher != 0x02) {
    // Some modules NAK empty probes but still answer register reads after wake.
    // Try power-mode wake then re-check.
    write8(0xA5, 0x00); // POWER_MODE active
    delay(20);
    cipher = read8(0xA0);
  }
  if (cipher != 0x02) {
    // Last chance: ACK on address only (weaker check).
    _wire->beginTransmission(_addr);
    if (_wire->endTransmission() != 0) {
      _wire = nullptr;
      _bus_id = 0;
      return false;
    }
  }

  write8(0x02, 0x01);       // same poke as RAK library begin()
  write8(0xA5, 0x00);       // POWER_MODE = active
  write8(0xA4, 0x00);       // G_MODE = polling (don't depend on INT)
  write8(0x86, 0x00);       // CTRL = keep active (no monitor sleep)
  delay(10);
  return true;
}

bool FT6336Touch::begin(uint8_t int_pin, uint8_t addr) {
  _int_pin = int_pin;
  _addr = addr;
  _ok = false;
  _bus_id = 0;
  _wire = nullptr;

  ensureTouchRail();
  delay(50); // FT6336 needs settle after 3V3_S

  // Bus A: Wire / I2C1 (SDA13/SCL14) — Meshtastic path that works on TAP V1.
  Wire.setPins(PIN_WIRE_SDA, PIN_WIRE_SCL);
  Wire.begin();
  delay(5);
  if (probeAndInit(Wire, 1)) {
    _ok = true;
  }

  // Bus B: Wire1 / I2C2 (SDA24/SCL25) — WisBlock IO-slot I2C (datasheet path).
  if (!_ok) {
#if defined(PIN_WIRE1_SDA) && defined(PIN_WIRE1_SCL)
    Wire1.setPins(PIN_WIRE1_SDA, PIN_WIRE1_SCL);
    Wire1.begin();
    delay(5);
    if (probeAndInit(Wire1, 2)) {
      _ok = true;
    }
#endif
  }

  // INT is optional. SoftDevice/NFC can make WB_IO6 flaky — polling is primary.
  pinMode(_int_pin, INPUT_PULLUP);
  s_ft_irq = 0;
  attachInterrupt(digitalPinToInterrupt(_int_pin), ft_irq_isr, FALLING);

  _was_down = false;
  _last_ms = 0;
  _next_retry_ms = millis() + 2000;
  return _ok;
}

void FT6336Touch::retryIfNeeded() {
  if (_ok) return;
  if (millis() < _next_retry_ms) return;
  _next_retry_ms = millis() + 3000;
  begin(_int_pin, _addr);
}

bool FT6336Touch::readRaw(uint16_t& rx, uint16_t& ry) {
  if (!_wire) return false;

  uint8_t n = read8(0x02) & 0x0F;
  if (n == 0 || n == 0x0F) return false; // 0x0F often means read error (0xFF & 0x0F)

  _wire->beginTransmission(_addr);
  _wire->write(0x03); // TOUCH1_XH
  if (_wire->endTransmission(false) != 0) return false;
  if (_wire->requestFrom((int)_addr, 4) != 4) return false;
  uint8_t xh = _wire->read();
  uint8_t xl = _wire->read();
  uint8_t yh = _wire->read();
  uint8_t yl = _wire->read();
  rx = ((uint16_t)(xh & 0x0F) << 8) | xl;
  ry = ((uint16_t)(yh & 0x0F) << 8) | yl;
  // Sanity: reject wild coords
  if (rx > 400 || ry > 400) return false;
  return true;
}

bool FT6336Touch::pollPhysical(int16_t& x, int16_t& y) {
  retryIfNeeded();
  if (!_ok || !_wire) return false;

  // Clear IRQ latch if present (informational only).
  if (s_ft_irq) s_ft_irq = 0;

  uint16_t rx = 0, ry = 0;
  bool down = readRaw(rx, ry);

  uint32_t now = millis();
  if (!down) {
    _was_down = false;
    return false;
  }

  // Rising-edge + debounce so a held finger is one tap.
  if (_was_down || (now - _last_ms) < 160) {
    _was_down = true;
    return false;
  }
  _was_down = true;
  _last_ms = now;

  // Meshtastic RAK14014 landscape: swap axes + mirror.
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
