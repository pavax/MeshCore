#pragma once

#ifdef RAK_WISMESHTAP

#include <Arduino.h>
#include <Wire.h>

/**
 * FT6336U (RAK14014) touch for WisMesh TAP V1.
 *
 * Meshtastic rak_wismeshtap uses default Wire (SDA13/SCL14) for FT6336U::begin(),
 * not Wire1 — probe both buses. Poll TD_STATUS every loop (do not rely on INT alone;
 * WB_IO6 can be soft-claimed). Init matches RAK14014-FT6336U (cipher 0xA0==0x02).
 */
class FT6336Touch {
public:
  // Prefer Wire (Meshtastic path); falls back to Wire1 (I2C2 24/25).
  bool begin(uint8_t int_pin = 10, uint8_t addr = 0x38);
  // New press edge in physical landscape pixels (0..319, 0..239).
  bool pollPhysical(int16_t& x, int16_t& y);
  // Mapped into companion logical 128x64.
  bool pollLogical(int16_t& lx, int16_t& ly);
  bool isReady() const { return _ok; }
  // 0=none, 1=Wire, 2=Wire1 — for diagnostics
  uint8_t busId() const { return _bus_id; }
  // Re-try init if begin failed (e.g. rail not ready yet).
  void retryIfNeeded();

private:
  TwoWire* _wire = nullptr;
  uint8_t _addr = 0x38;
  uint8_t _int_pin = 10;
  uint8_t _bus_id = 0;
  bool _ok = false;
  bool _was_down = false;
  uint32_t _last_ms = 0;
  uint32_t _next_retry_ms = 0;

  bool probeAndInit(TwoWire& wire, uint8_t bus_id);
  bool readRaw(uint16_t& rx, uint16_t& ry);
  uint8_t read8(uint8_t reg);
  bool write8(uint8_t reg, uint8_t val);
};

#endif
