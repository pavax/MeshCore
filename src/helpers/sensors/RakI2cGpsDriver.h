#pragma once

#include "GpsDriver.h"

#include <SparkFun_u-blox_GNSS_Arduino_Library.h>
#include "GpsGuard.h"   // epochFromFields()

// Driver for the RAK12500 (u-blox, I2C). Serial NMEA modules are handled by NmeaGpsDriver.
class RakI2cGpsDriver : public GpsDriver {
    TwoWire& _wire;
    SFE_UBLOX_GNSS _gnss;
    uint8_t _powerPin = 0;
    bool _detected = false;
    bool _started = false;
    bool _pvtSeen = false;   // a NAV-PVT has been received since boot
#if defined(RAK_WISMESHTAP)
    // When true, _powerPin is the shared WisBlock 3V3_S rail (WB_IO2) — also feeds TFT,
    // touch, and other slot modules. Never drive it LOW or the display blacks out / I2C hangs.
    bool _sharedRail = false;
#endif

    static bool isSharedSlotRail(uint8_t powerPin) {
#if defined(RAK_WISMESHTAP)
        return powerPin == WB_IO2;
#else
        (void)powerPin;
        return false;
#endif
    }

    // WisMesh TAP: these GPIOs are display/touch/button — never use as GPS power.
    static bool isForbiddenPowerPin(uint8_t powerPin) {
#if defined(RAK_WISMESHTAP)
        return powerPin == WB_IO3   // TFT backlight
            || powerPin == WB_IO4   // TFT DC
            || powerPin == WB_IO5   // user button (PIN_USER_BTN)
            || powerPin == WB_IO6;  // touch INT
#else
        (void)powerPin;
        return false;
#endif
    }

    bool probeRak12500(uint8_t powerPin) {
#if defined(ETHERNET_ENABLED) && defined(RAK_BOARD)
        if (powerPin == WB_IO2) return false;
#endif
        if (isForbiddenPowerPin(powerPin)) return false;

        const bool shared = isSharedSlotRail(powerPin);

#ifdef RAK_WISMESHTAP
#ifndef RAK_3401
        pinMode(powerPin, OUTPUT);
        if (shared) {
            // 3V3_S already held HIGH by board begin (TFT/touch live here). Power-cycling
            // would black out the display for ~500 ms and risk SoftDevice I2C hangs.
            digitalWrite(powerPin, HIGH);
            delay(50);
        } else {
            digitalWrite(powerPin, LOW);
            delay(500);
            digitalWrite(powerPin, HIGH);
            delay(500);
        }
#else
        delay(500);
#endif
#else
#ifndef RAK_3401
        pinMode(powerPin, OUTPUT);
        digitalWrite(powerPin, LOW);
        delay(500);
        digitalWrite(powerPin, HIGH);
#endif
        delay(500);
#endif

        if (_gnss.begin(_wire)) {
            _gnss.setI2COutput(COM_TYPE_UBX);
            _gnss.enableGNSS(true, SFE_UBLOX_GNSS_ID_GPS);
            _gnss.enableGNSS(true, SFE_UBLOX_GNSS_ID_GALILEO);
            _gnss.enableGNSS(true, SFE_UBLOX_GNSS_ID_GLONASS);
            _gnss.enableGNSS(true, SFE_UBLOX_GNSS_ID_SBAS);
            _gnss.enableGNSS(true, SFE_UBLOX_GNSS_ID_BEIDOU);
            _gnss.enableGNSS(true, SFE_UBLOX_GNSS_ID_IMES);
            _gnss.enableGNSS(true, SFE_UBLOX_GNSS_ID_QZSS);
            _gnss.setMeasurementRate(1000);
            _gnss.saveConfigSelective(VAL_CFG_SUBSEC_IOPORT);
            _powerPin = powerPin;
#if defined(RAK_WISMESHTAP)
            _sharedRail = shared;
#endif
            return true;
        }

#ifndef RAK_3401
        if (powerPin == WB_IO2) {
            // WB_IO2 switches the 3V3_S slot rail, which also powers a serial GPS and the other
            // slot modules. Left as an input, the rail follows whatever the base board pulls it
            // to: some keep it on, others switch it off, and the serial GPS loses power (#3830).
            // Keep it driven HIGH, as before the probe; a GPS power pin re-claims it later.
            digitalWrite(powerPin, HIGH);
        } else {
            pinMode(powerPin, INPUT);
        }
#endif
        return false;
    }

public:
    RakI2cGpsDriver(TwoWire& wire = Wire) : _wire(wire) {}

    void begin() override {
        if (!_detected) return;
#ifndef RAK_3401
        pinMode(_powerPin, OUTPUT);
        digitalWrite(_powerPin, HIGH);
#endif
        _started = true;
#if defined(RAK_WISMESHTAP)
        _pvtSeen = false;
#endif
    }

    void reset() override {}

    void stop() override {
        if (_detected) {
#ifndef RAK_3401
#if defined(RAK_WISMESHTAP)
            if (_sharedRail) {
                // Soft-off only: leave 3V3_S HIGH so TFT + FT6336 stay alive.
                pinMode(_powerPin, OUTPUT);
                digitalWrite(_powerPin, HIGH);
            } else {
                pinMode(_powerPin, OUTPUT);
                digitalWrite(_powerPin, LOW);
            }
#else
            pinMode(_powerPin, OUTPUT);
            digitalWrite(_powerPin, LOW);
#endif
#endif
        }
        _started = false;
    }

    bool isActive() const override {
        return _started;
    }

    // Probes the I2C module on the possible power pins; the module is left powered.
    bool detect(uint32_t) override {
        if (_detected) return true;

#if defined(RAK_WISMESHTAP)
        // TAP: only the shared slot rail is valid for RAK12500; other WB_IOx are display/button.
        if (probeRak12500(WB_IO2)) {
            _detected = true;
            _started = true;
        }
#else
        if (probeRak12500(WB_IO2) || probeRak12500(WB_IO4) || probeRak12500(WB_IO5)) {
            _detected = true;
            _started = true;
        }
#endif
        return _detected;
    }

    bool isDetected() const { return _detected; }

    bool hasFix() {
        if (!_started) return false;
        // The library allocates its NAV-PVT record without clearing it: until the first reply has
        // arrived, the fix flag and every other field are whatever was on the heap.
        if (!_pvtSeen) {
            if (!_gnss.getPVT(8)) return false;
            _pvtSeen = true;
        }
        return _gnss.getGnssFixOk(8);
    }
    long getLatitude() { return _gnss.getLatitude(2) / 10; }
    long getLongitude() { return _gnss.getLongitude(2) / 10; }
    long getAltitude() { return _gnss.getAltitude(2); }
    long getSatellites() { return _gnss.getSIV(2); }
    // NAV-PVT headMot: heading of motion (COG), degrees × 1e−5. Not magnetometer / vehicle heading.
    long getHeadingE5() { return _gnss.getHeading(2); }
    // NAV-PVT gSpeed: 2-D ground speed, mm/s.
    long getGroundSpeedMmS() { return _gnss.getGroundSpeed(2); }
    // NAV-PVT headAcc: heading accuracy estimate, degrees × 1e−5.
    unsigned long getHeadingAccE5() { return _gnss.getHeadingAccEst(2); }
    // Not getUnixEpoch(): it indexes its day tables with the module's year and month unchecked.
    // 0 (no time; RakLocationProvider then leaves the clock alone) for a date or time out of range.
    long getTimestamp() {
        return GpsGuard::epochFromFields(_gnss.getYear(2), _gnss.getMonth(2), _gnss.getDay(2),
                                         _gnss.getHour(2), _gnss.getMinute(2), _gnss.getSecond(2));
    }
};
