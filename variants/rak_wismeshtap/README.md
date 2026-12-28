# WisMesh TAP V1 (`rak_wismeshtap`)

MeshCore companion-radio target for WisMesh TAP V1 (nRF52840 / RAK4631 + RAK14014-class ST7789 + FT6336U).

## Pins

| Function | Pin |
|---|---|
| I2C SDA / SCL | 13 / 14 |
| TFT SPI1 MISO / MOSI / SCK | 29 / 30 / 3 |
| TFT CS | `WB_SPI_CS` (26) |
| TFT DC | `WB_IO4` (4) |
| TFT RST | not wired (`-1`) |
| TFT backlight | `WB_IO3` (21), active HIGH |
| TFT VDD | via `WB_IO2` / `PIN_3V3_EN` (`-1`) |
| Touch INT | `WB_IO6` (10), unused (poll mode) |
| User button | `PIN_USER_BTN` (9) |
| LoRa | same SX1262 map as RAK4631 |

## Rail

`WB_IO2` / `PIN_3V3_EN` (34) switches the shared 3V3_S rail. Board begin drives it HIGH so the TFT and FT6336U have power. GPS disable is soft-off only: the RAK12500 shares that rail, so the I2C GPS driver must not drive `WB_IO2` LOW. Hibernate cuts backlight, 3V3_S, and LoRa power, then arms the housing button as SYSTEMOFF wake.

## Build

```bash
pio run -e RAK_wismeshtap_companion_radio_ble
```

USB companion env: `RAK_wismeshtap_companion_radio_usb`.

Stock UI env: `RAK_wismeshtap_stock_companion_radio_ble_`. It compiles `companion-new` without the touch driver, and the housing button drives it:

| Press | Action |
|---|---|
| Click | Next page, or next unread message. With the screen off, only wakes it |
| Double click | Previous page |
| Hold 1 s | Select: toggle Bluetooth or GPS, send advert, discover repeaters, hibernate, dismiss messages |
| Hold 1 s in the first 8 s after boot | CLI rescue on USB serial |

The screen turns off after 15 s on battery and stays on with USB power. An `auto_off` value saved by the touch firmware (0, never off) still applies; reset it with `set ui.auto_off_delay 15`. Hibernate is on the last page, and a button press wakes the TAP. Release the button right away: holding it through boot enters CLI rescue, and the phone app cannot connect until a restart.

Artifacts:

- `.pio/build/RAK_wismeshtap_companion_radio_ble/firmware.hex`
- UF2: `pio run -e RAK_wismeshtap_companion_radio_ble -t create_uf2`
- OTA zip: `.pio/build/RAK_wismeshtap_companion_radio_ble/firmware.zip`

Display scale is 2.5 × 3.75. Status icons use `DISPLAY_STATUS_ICON_SCALE=2.25`.

Clock: RTC is UTC. A fresh device starts at `tz_offset` 0. A saved offset stays as saved. Change it with `set tz.offset` or the app.

BLE PIN: stock MeshCore display path, random 6-digit PIN when prefs have no saved pin. Home shows `Pin:######` until paired.

## Flash

OTA zip (preferred for https://flasher.meshcore.io):

1. Build the BLE env.
2. Open https://flasher.meshcore.io, choose RAK4631, then Custom Firmware.
3. Select the OTA `.zip`, not the UF2.
4. Connect and flash.

UF2:

1. Power off the TAP, or connect USB.
2. Double-click reset to enter the RAK4631 UF2 bootloader.
3. Copy `firmware.uf2` onto the `RAK4631` drive.

If BLE pairing is stuck, full-erase first, then flash again.
