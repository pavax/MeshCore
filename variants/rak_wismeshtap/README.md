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

BLE PIN: stock MeshCore path with display — **random 6-digit** each session when prefs have no saved pin (fallback define `BLE_PIN_CODE=123456` only when not randomizing). Home screen shows `Pin:######` until paired.

Clock: RTC is UTC; TFT applies the saved `tz_offset`. A fresh device starts at `TZ_OFFSET_HOURS` (1). A saved offset of 0 stays UTC. Change it with `set tz.offset` or the app setting.

Display: home and status pages stay on the 128×64 grid mapped full-bleed onto 320×240 (`SCALE` 2.5×3.75). Chats list, thread, and the virtual keyboard draw in native 320×240 pixels. Status XBMs are drawn with a separate isotropic scale so charge/battery chrome stays round and small; layout uses the full panel (no letterbox).

Flash custom build via https://flasher.meshcore.io → RAK4631 → **Custom Firmware** → select the OTA **`.zip`** (not UF2).

## Scope

**Phase 1 (kept):** companion-touch on ST7789, random BLE PIN on display (shown on home), saved timezone, full-panel scale, modest battery chrome, button nav, TFT stay-lit.

**Phase 2:** FT6336U touch + lightweight virtual keyboard (node-name edit). Tap left/right to change home pages, center to activate, title bar to edit name. GPS page shows clear ON/OFF + enable hint. No LVGL.

**Phase 3:** On-device chats MVP — CHATS home page + list/thread/compose. Reuses Phase 2 keyboard. RAM-light ring (`UI_CHAT_HISTORY=12`, list 8). Received lines are stored up to the mesh text limit (160 bytes) and wrapped in the thread. On-device compose stays 48 characters. Not full Meshtastic parity (no persistent DB, no channel join UI).

**Touch:** Single locked I2C bus; ~50 Hz poll; no INT on WB_IO6. **L/R on release** + **horizontal swipe** page nav (also leave Hibernate); **center/activate on release** (hold ≥5 ms); **vertical drag** scrolls lists (Chats, thread, Recent, Discover, unread preview) and never changes pages. **Hibernate (Ruhemodus):** L/R exits; only Aktion double-confirm hibernates. Enters nRF52 SYSTEMOFF with **housing power button** (`PIN_USER_BTN` / pin 9) armed as GPIO wake — press to start again (Meshtastic-like). Soft UI `turnOff` kills **backlight** (dark) but keeps 3V3_S for touch-wake / GPS rail safety; hibernate hard-kills 3V3_S + backlight + LoRa rail. Loading/splash show `FIRMWARE_VERSION` + `__DATE__ __TIME__`. Title bar: **thin globe (GPS) + BT rune** + battery (soft green charge breath while docked). Boot: no Touch-OK alert (failure still shows `Touch not found`).

**GPS off (critical):** RAK12500 shares **WB_IO2 / 3V3_S** with the TFT + FT6336. GPS disable is **soft-off only** (stop polling; keep rail HIGH). Never drive WB_IO2 LOW from the I2C GPS driver — that blacks out the display and can hard-lock until reset.

**GPS COG compass:** GPS page shows a Meshtastic-style rose (circle + north arrow + **N**) from u-blox **headMot** / ground speed — only while moving (≥0.5 m/s, heading acc ≤25°). Not a magnetometer; stationary → ring with “No Kurs”.

**Status icons:** Bold 8×8 globe + BT rune at `DISPLAY_STATUS_ICON_SCALE=2.5`; RGB565 gray (off) / white (on) / amber (BT connected).

## Touch / keyboard / chats

| Action | Result |
|--------|--------|
| Touch left / right (release) | Prev / next home page |
| Horizontal swipe | Prev / next page (finger-left = next) |
| Vertical drag | Scroll lists: Chats, thread, Recent, Discover, unread |
| Center release (≥5 ms) | Activate (toggle GPS/BT, advert, …) |
| Aktion button | One-line control, flush to bottom edge |
| Home MSG center / CHATS page | Open chats list |
| Chats row tap | Open only the highlighted chat; a tap on another row does nothing |
| Chats Zurück | Return home |
| Button single press on Chats list | Open the highlighted chat |
| Button double press on Chats list | Move highlight to the next chat |
| Thread Zurück | Return to the chats list |
| Thread Schreiben | Compose + send via keyboard |
| Tap title bar (longer hold) | Open name keyboard (OK saves, X cancels) |
| Physical button short press | Next home page, or open the highlighted chat while the Chats list is open (does not shut down) |
| Physical button hold 5 s | Hibernate / SYSTEMOFF from any page (power button wakes) |

## Untested on hardware

- Touch coordinate orientation on every unit (transform matches Meshtastic RAK14014)
- Keyboard usability / SoftDevice + I2C contention
- BLE reconnect soak with touch enabled
- On-device send against live mesh peers / channels
