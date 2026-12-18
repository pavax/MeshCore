#pragma once

#ifdef RAK_WISMESHTAP

#include <Arduino.h>
#include <Wire.h>

/**
 * FT6336U (RAK14014) touch for WisMesh TAP V1 — SoftDevice-safe.
 *
 * - Probe Wire then Wire1 once; lock to the bus that answered (never dual-poll).
 * - Rate-limited I2C (default 50 ms); no attachInterrupt on WB_IO6 (NFC2 /
 *   SoftDevice GPIOTE conflict → intermittent faults).
 * - Burst-read TD_STATUS+coords in one transaction; no I2C from ISRs.
 */
class FT6336Touch {
public:
  bool begin(uint8_t int_pin = 10, uint8_t addr = 0x38);
  bool pollPhysical(int16_t& x, int16_t& y);
  bool pollLogical(int16_t& lx, int16_t& ly);
  bool isReady() const { return _ok; }
  uint8_t busId() const { return _bus_id; }

private:
  TwoWire* _wire = nullptr;
  uint8_t _addr = 0x38;
  uint8_t _int_pin = 10;
  uint8_t _bus_id = 0;   // 1=Wire, 2=Wire1
  bool _ok = false;
  bool _was_down = false;
  uint32_t _last_edge_ms = 0;
  uint32_t _next_poll_ms = 0;
  uint32_t _next_retry_ms = 0;

  bool probeAndInit(TwoWire& wire, uint8_t bus_id);
  bool readTouch(uint16_t& rx, uint16_t& ry, bool& down);
  uint8_t read8(uint8_t reg);
  bool write8(uint8_t reg, uint8_t val);
  void softRetry();
};

#endif
