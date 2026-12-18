#pragma once

#ifdef RAK_WISMESHTAP

#include <Arduino.h>
#include <Wire.h>

/**
 * Thin FT6336U (RAK14014) touch reader for WisMesh TAP V1.
 * Pin provenance: Meshtastic rak_wismeshtap (I2C2 / WB_IO6 INT).
 * Coordinate transform matches Meshtastic landscape ST7789 rotation.
 */
class FT6336Touch {
public:
  bool begin(TwoWire& wire = Wire1, uint8_t int_pin = 10, uint8_t addr = 0x38);
  // Returns true on a new press edge. x/y are physical landscape pixels (0..319, 0..239).
  bool pollPhysical(int16_t& x, int16_t& y);
  // Same, mapped into companion logical 128x64 using DISPLAY_SCALE_*.
  bool pollLogical(int16_t& lx, int16_t& ly);
  bool isReady() const { return _ok; }

private:
  TwoWire* _wire = nullptr;
  uint8_t _addr = 0x38;
  uint8_t _int_pin = 10;
  bool _ok = false;
  bool _was_down = false;
  uint32_t _last_ms = 0;

  bool readRaw(uint16_t& rx, uint16_t& ry);
  uint8_t read8(uint8_t reg);
};

#endif
