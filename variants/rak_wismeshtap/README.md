# WisMesh TAP V1 (`rak_wismeshtap`)

MeshCore companion-radio target for **WisMesh TAP V1** (nRF52840 / RAK4631 + RAK14014-class ST7789).

## Build

```bash
pio run -e RAK_wismeshtap_companion_radio_ble
```

Artifacts (after a successful build):

- `.pio/build/RAK_wismeshtap_companion_radio_ble/firmware.hex`
- UF2 via: `pio run -e RAK_wismeshtap_companion_radio_ble -t create_uf2`
  → `.pio/build/RAK_wismeshtap_companion_radio_ble/firmware.uf2`

## Flash (UF2)

1. Power off the TAP (or connect USB).
2. Double-click the **reset** button to enter the RAK4631 UF2 bootloader (USB mass-storage appears, often named `RAK4631`).
3. Copy `firmware.uf2` onto the drive; the device reboots automatically.
4. For a clean pair when BLE acts oddly: full erase first (nRF DFU / `adafruit-nrfutil` / OpenOCD), then flash again.

Default BLE PIN: **123456** (forced static via `BLE_FORCE_STATIC_PIN` — stock MeshCore would otherwise pick a random PIN when a display is present). Home screen shows `Pin:123456` until paired.

Clock: RTC is UTC; TFT applies `tz_offset` (default **+1** for Europe/Zurich winter CET). Summer CEST: `set tz.offset 2` (or app setting).

Display: companion UI is 128×64 mapped full-bleed onto 320×240 (`SCALE` 2.5×3.75). Status XBMs are drawn with a separate isotropic scale so charge/battery chrome stays round and small; layout uses the full panel (no letterbox).

Flash custom build via https://flasher.meshcore.io → RAK4631 → **Custom Firmware** → select the OTA **`.zip`** (not UF2).

## Phase 1 scope

- companion-new UI on ST7789 (status + BLE PIN)
- physical button nav (`PIN_USER_BTN=9` / WB_IO5)
- TFT stay-lit for pairing (no auto-off blanking rail/backlight)
- **not** included: capacitive touch, on-screen keyboard, LVGL/WADAMESH

## Untested on hardware

Confirm on a real TAP V1 after this fix build:

- TFT stays on after "Loading..." through splash → home PIN
- BLE pair with **123456** on iOS
- Button navigation
- SoftDevice reconnect soak (known nRF52 companion class of bugs)
