#include <Arduino.h>
#include <Wire.h>
#include "nrf_gpio.h"

#include "RAK4631Board.h"

#if defined(ETHERNET_ENABLED) || defined(RAK_WISMESHTAP)
// Drive WB_IO2 HIGH as early as possible using direct register access.
// WB_IO2 (P1.02, Arduino pin 34) controls the WisBlock slot power switch (3V3_S).
// TAP TFT and Ethernet both need this rail before display/SPI init.
// Priority 102 runs just after SystemInit.
static void __attribute__((constructor(102))) rak4631_early_slot_power() {
  nrf_gpio_cfg_output(NRF_GPIO_PIN_MAP(1, 2));  // WB_IO2 = P1.02
  nrf_gpio_pin_set(NRF_GPIO_PIN_MAP(1, 2));
}
#endif

#ifdef NRF52_POWER_MANAGEMENT
// Static configuration for power management
// Values set in variant.h defines
const PowerMgtConfig power_config = {
  .lpcomp_ain_channel = PWRMGT_LPCOMP_AIN,
  .lpcomp_refsel = PWRMGT_LPCOMP_REFSEL,
  .voltage_bootlock = PWRMGT_VOLTAGE_BOOTLOCK
};

void RAK4631Board::initiateShutdown(uint8_t reason) {
  // Disable LoRa module power before shutdown
  digitalWrite(SX126X_POWER_EN, LOW);

  if (reason == SHUTDOWN_REASON_LOW_VOLTAGE ||
      reason == SHUTDOWN_REASON_BOOT_PROTECT) {
    configureVoltageWake(power_config.lpcomp_ain_channel, power_config.lpcomp_refsel);
  }

  enterSystemOff(reason);
}
#endif // NRF52_POWER_MANAGEMENT

void RAK4631Board::begin() {
  NRF52BoardDCDC::begin();
  pinMode(PIN_VBAT_READ, INPUT);
#ifdef PIN_USER_BTN
  pinMode(PIN_USER_BTN, INPUT_PULLUP);
#endif

#ifdef PIN_USER_BTN_ANA
  pinMode(PIN_USER_BTN_ANA, INPUT_PULLUP);
#endif

#ifdef RAK_WISMESHTAP
  // WB_IO2 / PIN_3V3_EN switches the shared 3V3_S rail that powers the TFT module.
  pinMode(PIN_3V3_EN, OUTPUT);
  digitalWrite(PIN_3V3_EN, HIGH);
  delay(10);
#endif

#if defined(PIN_BOARD_SDA) && defined(PIN_BOARD_SCL)
  Wire.setPins(PIN_BOARD_SDA, PIN_BOARD_SCL);
#endif

  Wire.begin();

  pinMode(SX126X_POWER_EN, OUTPUT);
#ifdef NRF52_POWER_MANAGEMENT
  // Boot voltage protection check (may not return if voltage too low)
  // We need to call this after we configure SX126X_POWER_EN as output but before we pull high
  checkBootVoltage(&power_config);
#endif
  digitalWrite(SX126X_POWER_EN, HIGH);
  delay(10);   // give sx1262 some time to power up
}

void RAK4631Board::shutdownPeripherals() {
  // Base path: soft display.turnOff (TAP keeps TFT rail/backlight for pairing),
  // LoRa SPI powerOff, GPS stop. Then hard-kill rails for true SYSTEMOFF.
  NRF52Board::shutdownPeripherals();

  // Kill LoRa module power (base only talks SPI; rail would stay high).
  pinMode(SX126X_POWER_EN, OUTPUT);
  digitalWrite(SX126X_POWER_EN, LOW);

  // Kill TFT backlight + 3V3_S (WB_IO2). Soft turnOff intentionally leaves these
  // on for BLE pairing; hibernate must not latch them into SYSTEMOFF.
#if PIN_TFT_LEDA_CTL != -1
  pinMode(PIN_TFT_LEDA_CTL, OUTPUT);
#ifdef PIN_TFT_LEDA_CTL_ACTIVE
  digitalWrite(PIN_TFT_LEDA_CTL, !PIN_TFT_LEDA_CTL_ACTIVE);
#else
  digitalWrite(PIN_TFT_LEDA_CTL, LOW);
#endif
#endif
  pinMode(PIN_3V3_EN, OUTPUT);
  digitalWrite(PIN_3V3_EN, LOW);

  // Wake sense is armed in powerOff() only after the button is released.
  // SENSE_LOW while the pin is still LOW wakes SYSTEMOFF immediately.
}

#ifdef PIN_USER_BTN
static void rak_tap_wait_user_btn_released() {
  pinMode(PIN_USER_BTN, INPUT_PULLUP);
  // No timeout: a held SENSE_LOW pin wakes SYSTEMOFF at once.
  while (digitalRead(PIN_USER_BTN) == LOW) {
    delay(5);
  }
  // Debounce release so a bounce LOW is not treated as the wake press.
  uint32_t stable_high_at = millis();
  while ((millis() - stable_high_at) < 80) {
    if (digitalRead(PIN_USER_BTN) == LOW) {
      while (digitalRead(PIN_USER_BTN) == LOW) {
        delay(5);
      }
      stable_high_at = millis();
    }
    delay(5);
  }
}

static void rak_tap_arm_btn_wake() {
  uint32_t pin = g_ADigitalPinMap[PIN_USER_BTN];
  nrf_gpio_cfg_sense_input(pin, NRF_GPIO_PIN_PULLUP, NRF_GPIO_PIN_SENSE_LOW);
  nrf_gpio_pin_latch_clear(pin);
}
#endif

void RAK4631Board::powerOff() {
  // Blank at once so a 5 s hold is visible; rails die after release.
#if PIN_TFT_LEDA_CTL != -1
  pinMode(PIN_TFT_LEDA_CTL, OUTPUT);
#ifdef PIN_TFT_LEDA_CTL_ACTIVE
  digitalWrite(PIN_TFT_LEDA_CTL, !PIN_TFT_LEDA_CTL_ACTIVE);
#else
  digitalWrite(PIN_TFT_LEDA_CTL, LOW);
#endif
#endif

#ifdef PIN_USER_BTN
  rak_tap_wait_user_btn_released();
#endif
  shutdownPeripherals();
#ifdef PIN_USER_BTN
  // Shutdown work can overlap a bounce; never SYSTEMOFF with the pin LOW.
  rak_tap_wait_user_btn_released();
  rak_tap_arm_btn_wake();
#endif

  uint8_t sd_enabled = 0;
  sd_softdevice_is_enabled(&sd_enabled);
  if (sd_enabled) {
    sd_power_system_off();
  } else {
    NRF_POWER->SYSTEMOFF = POWER_SYSTEMOFF_SYSTEMOFF_Enter;
  }
}