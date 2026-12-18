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

Default BLE PIN shown on the TFT home/status UI: **123456** (iOS MeshCore app).

## Phase 1 scope

- companion-new UI on ST7789 (status + BLE PIN)
- physical button nav (`PIN_USER_BTN=9` / WB_IO5)
- **not** included: capacitive touch, on-screen keyboard, LVGL/WADAMESH

## Untested on hardware

This bring-up was compiled in CI/cloud only. Confirm on a real TAP V1:

- TFT backlight / landscape orientation
- BLE pair + PIN visibility on iOS
- Button navigation
- SoftDevice reconnect soak (known nRF52 companion class of bugs)
