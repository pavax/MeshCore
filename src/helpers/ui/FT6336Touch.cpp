#ifdef RAK_WISMESHTAP

#include "FT6336Touch.h"

#ifndef DISPLAY_SCALE_X
  #define DISPLAY_SCALE_X 2.5f
#endif
#ifndef DISPLAY_SCALE_Y
  #define DISPLAY_SCALE_Y 3.75f
#endif

// Native FT6336 portrait panel size used by Meshtastic landscape transform.
static const int16_t FT_NATIVE_H = 320;

volatile static uint8_t s_ft_irq = 0;
static void ft_irq_isr() { s_ft_irq = 1; }

bool FT6336Touch::begin(TwoWire& wire, uint8_t int_pin, uint8_t addr) {
  _wire = &wire;
  _int_pin = int_pin;
  _addr = addr;

  _wire->begin();
  delay(20);

  // Probe chip id / focaltech id (0xA3 / 0xA8). Missing touch must not hang UI.
  _wire->beginTransmission(_addr);
  if (_wire->endTransmission() != 0) {
    _ok = false;
    return false;
  }

  pinMode(_int_pin, INPUT_PULLUP);
  s_ft_irq = 0;
  attachInterrupt(digitalPinToInterrupt(_int_pin), ft_irq_isr, FALLING);
  _ok = true;
  _was_down = false;
  return true;
}

uint8_t FT6336Touch::read8(uint8_t reg) {
  _wire->beginTransmission(_addr);
  _wire->write(reg);
  if (_wire->endTransmission(false) != 0) return 0;
  if (_wire->requestFrom((int)_addr, 1) != 1) return 0;
  return _wire->read();
}

bool FT6336Touch::readRaw(uint16_t& rx, uint16_t& ry) {
  // TD_STATUS (0x02): number of touch points
  uint8_t n = read8(0x02) & 0x0F;
  if (n == 0) return false;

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
  return true;
}

bool FT6336Touch::pollPhysical(int16_t& x, int16_t& y) {
  if (!_ok) return false;

  // Poll on IRQ or periodically (IRQ can be missed if SoftDevice delays ISRs).
  bool irq = s_ft_irq;
  if (irq) s_ft_irq = 0;

  uint16_t rx = 0, ry = 0;
  bool down = readRaw(rx, ry);
  if (!down && !irq) {
    _was_down = false;
    return false;
  }
  if (!down) {
    _was_down = false;
    return false;
  }

  // Edge + debounce so held finger doesn't spam keys.
  uint32_t now = millis();
  if (_was_down || (now - _last_ms) < 180) {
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
