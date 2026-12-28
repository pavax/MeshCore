#include <Arduino.h>
#include "target.h"
#include <helpers/ArduinoHelpers.h>

RAK4631Board board;

#ifndef PIN_USER_BTN
  #define PIN_USER_BTN (-1)
#endif

#ifdef DISPLAY_CLASS
  DISPLAY_CLASS display;
#if UI_HAS_TOUCH
  // companion-touch: hold 5 s to hibernate (SYSTEMOFF). companion-new has no touch input,
  // so its long press is "select" and keeps the usual 1 s.
  MomentaryButton user_btn(PIN_USER_BTN, 5000, true, true);
#else
  MomentaryButton user_btn(PIN_USER_BTN, 1000, true, true);
#endif

  #if defined(PIN_USER_BTN_ANA)
  MomentaryButton analog_btn(PIN_USER_BTN_ANA, 1000, 20);
  #endif
  UITask ui_task(&board, &display);
#endif

RADIO_CLASS radio = new Module(P_LORA_NSS, P_LORA_DIO_1, P_LORA_RESET, P_LORA_BUSY, SPI);

WRAPPER_CLASS radio_driver(radio, board);

VolatileRTCClock fallback_clock;
AutoDiscoverRTCClock rtc_clock(fallback_clock);

#if ENV_INCLUDE_GPS
  #include <helpers/sensors/TapLocationProvider.h>
  TapI2cGpsDriver gps_driver;
  TapLocationProvider location(gps_driver, &rtc_clock);
  EnvironmentSensorManager sensors(location);
#else
  EnvironmentSensorManager sensors;
#endif

bool radio_init() {
  rtc_clock.begin(Wire);
  return radio.std_init(&SPI);
}

mesh::LocalIdentity radio_new_identity() {
  RadioNoiseListener rng(radio);
  return mesh::LocalIdentity(&rng);
}
