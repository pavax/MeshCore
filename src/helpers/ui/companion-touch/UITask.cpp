#include "UITask.h"
#include <helpers/TxtDataHelpers.h>
#include "target.h"
#include <helpers/sensors/TapLocationProvider.h>
#include <time.h>
#include <RTClib.h>
#ifdef ENABLE_WIFI_INTERFACE
  #include <WiFi.h>
#endif

#ifndef AUTO_OFF_MILLIS
  #define AUTO_OFF_MILLIS     15000   // 15 seconds
#endif
#define BOOT_SCREEN_MILLIS   3000   // 3 seconds

#ifdef PIN_STATUS_LED
#define LED_ON_MILLIS     20
#define LED_ON_MSG_MILLIS 200
#define LED_CYCLE_MILLIS  4000
#endif

#define LONG_PRESS_MILLIS   1200

// Used both for recent adverts and discovered nodes
#ifndef UI_RECENT_LIST_SIZE
  #define UI_RECENT_LIST_SIZE 4
#endif

#if UI_HAS_TOUCH
  #define PRESS_LABEL "tap"
#elif UI_HAS_JOYSTICK || UI_HAS_ROTARY_INPUT
  #define PRESS_LABEL "press Enter"
#else
  #define PRESS_LABEL "long press"
#endif

// Bottom bordered Aktion control labels (TAP); other boards keep Center: …
#ifdef RAK_WISMESHTAP
  #define HINT_ADVERT    "Send"
  #define HINT_OPEN      "Open"
  #define HINT_DISCOVER  "Discover"
  #define HINT_HIBERNATE "Hibernate"
  #define HINT_AGAIN     "Again"
  #define HINT_GPS_ON    "GPS on"
  #define HINT_GPS_OFF   "GPS off"
  #define HINT_BT_ON     "Bluetooth on"
  #define HINT_BT_OFF    "Bluetooth off"
#else
  #define HINT_TOGGLE   "Center: on/off"
  #define HINT_ADVERT   "Center: send"
  #define HINT_ENABLE   "Center: enable"
  #define HINT_OPEN     "Center: open"
  #define HINT_DISCOVER "Center: discover"
  #define HINT_HIBERNATE "Center: hibernate"
  #define HINT_AGAIN    "Center again"
#endif

#if UI_HAS_TOUCH
  #include <helpers/ui/FT6336Touch.h>
  #include "VirtualKeyboard.h"
  #include "ChatUI.h"
  static FT6336Touch tap_touch;
#endif

// Copied from simple_repeater
#define CTL_TYPE_NODE_DISCOVER_REQ      0x80
#define CTL_TYPE_NODE_DISCOVER_RESP     0x90

#include "icons.h"

class SplashScreen : public TapUIScreen {
  UITask* _task;
  unsigned long dismiss_after;
  char _version_info[12];
  const char* _build_date;
#ifdef RAK_WISMESHTAP
  char _compile_stamp[28];
#endif

public:
  SplashScreen(UITask* task, const char* ver, const char* build_date) : _task(task) {
    // strip off dash and commit hash by changing dash to null terminator
    // e.g: v1.2.3-abcdef -> v1.2.3
    const char *dash = strchr(ver, '-');

    int len = dash ? dash - ver : strlen(ver);
    if (len >= sizeof(_version_info)) len = sizeof(_version_info) - 1;
    memcpy(_version_info, ver, len);
    _version_info[len] = 0;

    _build_date = build_date;
#ifdef RAK_WISMESHTAP
    // Actual compile time of this binary (not the static FIRMWARE_BUILD_DATE string).
    snprintf(_compile_stamp, sizeof(_compile_stamp), "%s %s", __DATE__, __TIME__);
#endif

    dismiss_after = millis() + BOOT_SCREEN_MILLIS;
  }

  int render(DisplayDriver& display) override {
    // meshcore logo
    display.setColor(UIColor::corp_blue);
    int logoWidth = 128;
    display.drawXbm((display.width() - logoWidth) / 2, 3, meshcore_logo, logoWidth, 13);

    // meshcore website
    const char* website = "https://meshcore.io";
    display.setColor(UIColor::primary_txt);
    display.setTextSize(1);
    uint16_t websiteWidth = display.getTextWidth(website);
    display.setCursor((display.width() - websiteWidth) / 2, 22);
    display.print(website);

    // version info
    display.setColor(UIColor::primary_txt);
    display.setTextSize(1);
    display.drawTextCentered(display.width()/2, 35, _version_info);

    display.setColor(UIColor::secondary_txt);
    display.setTextSize(1);
#ifdef RAK_WISMESHTAP
    display.drawTextCentered(display.width()/2, 48, _compile_stamp);
#else
    display.drawTextCentered(display.width()/2, 48, _build_date);
#endif

    return 1000;
  }

  void poll() override {
    if (millis() >= dismiss_after) {
      _task->gotoHomeScreen();
    }
  }

#if UI_HAS_TOUCH
  bool handleTap(int16_t lx, int16_t ly) override {
    (void)lx; (void)ly;
    _task->gotoHomeScreen();
    return true;
  }
#endif
};

#if ENV_INCLUDE_GPS == 1
static TapLocationProvider* tapLocation(LocationProvider* location) {
  return location ? static_cast<TapLocationProvider*>(location) : nullptr;
}

// exact period with the largest unit that divides it: "30s", "5m", "2h"
static void formatGpsPeriod(char* buf, size_t size, uint32_t seconds) {
  if (seconds % 3600 == 0) {
    snprintf(buf, size, "%luh", (unsigned long)(seconds / 3600));
  } else if (seconds % 60 == 0) {
    snprintf(buf, size, "%lum", (unsigned long)(seconds / 60));
  } else {
    snprintf(buf, size, "%lus", (unsigned long)seconds);
  }
}

// age of the last fix, rounded down to a single unit: "45s", "12m", "3h"
static void formatFixAge(char* buf, size_t size, uint32_t seconds) {
  if (seconds < 60) {
    snprintf(buf, size, "%lus", (unsigned long)seconds);
  } else if (seconds < 3600) {
    snprintf(buf, size, "%lum", (unsigned long)(seconds / 60));
  } else {
    snprintf(buf, size, "%luh", (unsigned long)(seconds / 3600));
  }
}

#ifdef RAK_WISMESHTAP
// "Age 45s" / "Age 12m" — readable on the GPS status row.
static void formatFixAgeLabel(char* buf, size_t size, uint32_t seconds) {
  char age[12];
  formatFixAge(age, sizeof(age), seconds);
  snprintf(buf, size, "Age %s", age);
}
#endif
#endif

struct AdvertPath {
  char    name[32];
  uint32_t recv_timestamp;
};

class HomeScreen : public TapUIScreen {
  enum HomePage {
    FIRST,
    RECENT,
#if UI_HAS_TOUCH
    CHATS,
#endif
    RADIO,
#ifdef BLE_PIN_CODE
    BLUETOOTH,
#endif
    ADVERT,
#if ENV_INCLUDE_GPS == 1
    GPS,
#endif
#if UI_SENSORS_PAGE == 1
    SENSORS,
#endif
#if UI_DISCOVER_SCREEN
    DISCOVERY,
#endif
#ifndef UI_NO_HIBERNATE
    SHUTDOWN,
#endif
    Count    // keep as last
  };

  UITask* _task;
  mesh::RTCClock* _rtc;
  SensorManager* _sensors;
  NodePrefs* _node_prefs;
  uint8_t _page;
  bool _shutdown_init;
  bool _shutdown_armed;          // first confirm tap received; need second
  uint32_t _shutdown_armed_ms;   // when armed (auto-cancel after timeout)
  int recent_next_idx;
  AdvertPath recent[UI_RECENT_LIST_SIZE];
  int recent_scroll = 0;
  int recent_visible = 4;
#if UI_DISCOVER_SCREEN
  DiscoveredNode discovered[DISCOVERED_NODES_TABLE_SIZE]; // not circular, latest discovered nodes are not kept
  uint32_t disc_node_req_tag = 0;
  uint32_t disc_nodes_count = 0;
  uint32_t discovery_req_time = 0;
  int disc_scroll = 0;
  int disc_visible = 3;
#endif

  // Last drawn Aktion button hit box (logical coords); tapping it = KEY_ENTER.
  bool _aktion_hit = false;
  int16_t _aktion_x0 = 0, _aktion_y0 = 0, _aktion_x1 = 0, _aktion_y1 = 0;

#ifdef RAK_WISMESHTAP
  // Battery fill geom from last full render — charge breath patches via fillRgbDirect
  // so Home's heavy mono content (clock/date/% ) is not flushed every tick.
  bool _batt_fill_ok = false;
  int16_t _batt_fx = 0, _batt_fy = 0, _batt_fh = 0, _batt_fmax = 0, _batt_fill = -1;
  uint32_t _next_charge_breath_ms = 0;
  static constexpr ColorVal kChargeGreen = (ColorVal)0x2D6B;
#endif

  // Single-line Aktion control — flush to the bottom edge, horizontally centered.
  static constexpr int AKTION_H = 8;  // compact one-line control + outline
  void drawAktionButton(DisplayDriver& display, const char* label) {
    display.setTextSize(1);
    const int tw = display.getTextWidth(label);
    const int pad_x = 3;
    const int bw = tw + pad_x * 2;
    const int bh = AKTION_H;
    const int mid_x = display.width() / 2;
    const int by = display.height() - bh;  // flush bottom
    // ST7789 size-1 = ArialMT_Plain_16 (16 px). Logical height ≈ 16/SCALE_Y (~4 on TAP).
#ifdef DISPLAY_SCALE_Y
    const int text_h = (int)((16.f / DISPLAY_SCALE_Y) + 0.5f);
#else
    const int text_h = 8;
#endif
    int y = by + (bh - (text_h > 0 ? text_h : 1)) / 2;
    if (y < by) y = by;
    const int bx = mid_x - bw / 2;
    display.drawRect(bx, by, bw, bh);
    display.drawTextCentered(mid_x, y, label);
    // Inflate hit box for fat-finger; used by handleTap as the activate target.
    const int inflate = 3;
    _aktion_x0 = (int16_t)(bx - inflate);
    _aktion_y0 = (int16_t)(by - inflate);
    _aktion_x1 = (int16_t)(bx + bw + inflate);
    _aktion_y1 = (int16_t)(by + bh + inflate);
    _aktion_hit = true;
  }

  // Max Y for page body content (1px gap above one-line Aktion).
  int aktionContentCeiling(DisplayDriver& display) const {
    return display.height() - AKTION_H - 1;
  }

  // Right-edge scroll track + thumb when a list overflows the visible window.
  void drawListScrollCue(DisplayDriver& display, int list_y0, int list_bottom,
                         int scroll, int visible, int count) {
    if (count <= visible || list_bottom <= list_y0 + 4) return;
    const int track_x = display.width() - 2;
    const int track_h = list_bottom - list_y0;
    display.setColor(UIColor::secondary_txt);
    display.fillRect(track_x, list_y0, 1, track_h);
    int maxs = count - visible;
    int thumb_h = (track_h * visible) / count;
    if (thumb_h < 3) thumb_h = 3;
    if (thumb_h > track_h) thumb_h = track_h;
    int thumb_y = list_y0 + ((track_h - thumb_h) * scroll) / maxs;
    display.setColor(UIColor::primary_txt);
    display.fillRect(track_x, thumb_y, 2, thumb_h);
  }

  void renderBatteryIndicator(DisplayDriver& display, uint16_t batteryMilliVolts) {
    // Convert millivolts to percentage
#ifndef BATT_MIN_MILLIVOLTS
  #define BATT_MIN_MILLIVOLTS 3000
#endif
#ifndef BATT_MAX_MILLIVOLTS
  #define BATT_MAX_MILLIVOLTS 4200
#endif
    const int minMilliVolts = BATT_MIN_MILLIVOLTS;
    const int maxMilliVolts = BATT_MAX_MILLIVOLTS;
    int batteryPercentage = ((batteryMilliVolts - minMilliVolts) * 100) / (maxMilliVolts - minMilliVolts);
    if (batteryPercentage < 0) batteryPercentage = 0; // Clamp to 0%
    if (batteryPercentage > 100) batteryPercentage = 100; // Clamp to 100%

#ifdef RAK_WISMESHTAP
    // Match GPS/BT chrome height and title-text midline (y=2, 16px font).
#ifndef DISPLAY_STATUS_ICON_SCALE
  #define DISPLAY_STATUS_ICON_SCALE 2.25f
#endif
#ifndef DISPLAY_SCALE_Y
  #define DISPLAY_SCALE_Y 3.75f
#endif
    const int iconWidth = 12;
    const int iconHeight = (int)((8.f * DISPLAY_STATUS_ICON_SCALE) / DISPLAY_SCALE_Y + 0.5f); // ~5
    const int glyphGap = 5;
    const float text_mid_phys = 2.f * DISPLAY_SCALE_Y + 8.f;
    const float batt_h_phys = iconHeight * DISPLAY_SCALE_Y;
    int iconY = (int)((text_mid_phys - batt_h_phys * 0.5f) / DISPLAY_SCALE_Y + 0.5f);
    if (iconY < 1) iconY = 1;
    int iconX = display.width() - iconWidth - 4;
#else
    const int iconWidth = 24;
    const int iconHeight = 10;
    const int glyphGap = 9;
    const int iconY = 0;
    int iconX = display.width() - iconWidth - 5;
#endif
    display.setColor(UIColor::title_txt);

    bool charging = board.isExternalPowered();

#ifdef RAK_WISMESHTAP
    // Fill first, then outline + cap so borders always stay complete.
    // Charging: soft muted-green breath (true level ↔ +2 px), not a full sweep.
    const int maxFill = iconWidth - 2;
    int fillWidth = (batteryPercentage * maxFill) / 100;
    if (fillWidth < 0) fillWidth = 0;
    if (fillWidth > maxFill) fillWidth = maxFill;
    const int BATT_FULL_PCT = 95;
    // Soft green (less neon than ST77XX_GREEN 0x07E0); RGB overlay after mono flush.
    ColorVal fill_color = UIColor::title_txt;
    if (charging) {
      fill_color = kChargeGreen;
      if (batteryPercentage >= BATT_FULL_PCT) {
        fillWidth = maxFill;  // docked + full: solid soft green
      } else {
        // Slow triangle breath (~2.8s): grow at most +2 logical px past true level.
        const uint32_t period = 2800;
        const int soft_span = 2;
        int peak = fillWidth + soft_span;
        if (peak > maxFill) peak = maxFill;
        uint32_t t = millis() % period;
        uint32_t half = period / 2;
        int span = peak - fillWidth;
        if (span < 1) {
          // Already at/near full width — gentle hold.
        } else if (t < half) {
          fillWidth = fillWidth + (int)((span * t) / half);
        } else {
          fillWidth = peak - (int)((span * (t - half)) / half);
        }
      }
    }
    if (fillWidth > 0) {
      display.setColor(fill_color);
      display.fillRect(iconX + 1, iconY + 1, fillWidth, iconHeight - 2);
      display.setColor(UIColor::title_txt);
    }
    display.drawRect(iconX, iconY, iconWidth, iconHeight);
    const int cap_h = (iconHeight >= 4) ? (iconHeight - 2) : 1;
    const int cap_y = iconY + (iconHeight - cap_h) / 2;
    display.fillRect(iconX + iconWidth, cap_y, 1, cap_h);
    // Remember fill rect for overlay-only breath ticks (no full Home mono flush).
    _batt_fx = (int16_t)(iconX + 1);
    _batt_fy = (int16_t)(iconY + 1);
    _batt_fh = (int16_t)(iconHeight - 2);
    _batt_fmax = (int16_t)maxFill;
    _batt_fill = (int16_t)fillWidth;
    _batt_fill_ok = (_batt_fh > 0 && _batt_fmax > 0);
#else
    // battery outline
    display.drawRect(iconX, iconY, iconWidth, iconHeight);

    // battery "cap"
    display.fillRect(iconX + iconWidth, iconY + (iconHeight / 4), 3, iconHeight / 2);

    // fill the battery based on the percentage
    int fillWidth = (batteryPercentage * (iconWidth - 4)) / 100;
    display.fillRect(iconX + 2, iconY + 2, fillWidth, iconHeight - 4);

    // while charging, show a bolt (or a plug once full) just left of the battery
    if (charging) {
      const int BATT_FULL_PCT = 95;
      const uint8_t* symbol = (batteryPercentage >= BATT_FULL_PCT) ? plug_icon : charging_icon;
      display.setColor(UIColor::title_txt);
      display.drawXbm(iconX - glyphGap, iconY, symbol, 8, 8);
    }
#endif

#ifdef RAK_WISMESHTAP
    // GPS globe / BT rune only while that radio is active (no dimmed off-state).
    // y=0: ST7789 centers 8x8 chrome in the title strip (avoids tip clipping).
    {
      // ~8 logical ≈ glyph visual width plus a small pad before the battery.
      const int icon_gap = 8;
      int ix = iconX - 1;
#ifdef BLE_PIN_CODE
      if (_task->isBluetoothEnabled() || _task->hasConnection()) {
        ix -= icon_gap;
        display.setColor(_task->hasConnection() ? UIColor::warning_txt : UIColor::title_txt);
        display.drawXbm(ix, 0, bluetooth_rune, 8, 8);
      }
#endif
#if ENV_INCLUDE_GPS == 1
      if (_task->getGPSState()) {
        ix -= icon_gap + 2;  // nudge globe 2px left of BT/battery cluster
        display.setColor(UIColor::title_txt);
        display.drawXbm(ix, 0, globe_icon, 8, 8);
      }
#endif
    }
#endif

    // show muted icon if buzzer is muted (shifted further left when a separate
    // charging glyph occupies the slot immediately left of the battery)
#ifdef PIN_BUZZER
    if (_task->isBuzzerQuiet()) {
      display.setColor(UIColor::warning_txt);
#ifdef RAK_WISMESHTAP
      display.drawXbm(iconX - glyphGap, iconY, muted_icon, 8, 8);
#else
      display.drawXbm(iconX - (charging ? glyphGap * 2 : glyphGap), iconY, muted_icon, 8, 8);
#endif
    }
#endif

#if UI_HAS_JOYSTICK
    // show lock icon left of the other icons when buttons are locked
    if (_task->isLocked()) {
#ifdef RAK_WISMESHTAP
      int x = iconX - glyphGap;
#else
      int x = iconX - (charging ? glyphGap * 2 : glyphGap);
#endif
  #ifdef PIN_BUZZER
      if (_task->isBuzzerQuiet()) x -= glyphGap;
  #endif
      display.setColor(UIColor::title_txt);
      display.drawXbm(x, iconY, lock_icon, 8, 8);
    }
#endif
  }

  CayenneLPP sensors_lpp;
  int sensors_nb = 0;
  bool sensors_scroll = false;
  int sensors_scroll_offset = 0;
  int next_sensors_refresh = 0;

  void refresh_sensors() {
    if (millis() > next_sensors_refresh) {
      sensors_lpp.reset();
      sensors_nb = 0;
      sensors_lpp.addVoltage(TELEM_CHANNEL_SELF, (float)board.getBattMilliVolts() / 1000.0f);
      sensors.querySensors(0xFF, sensors_lpp);
      LPPReader reader (sensors_lpp.getBuffer(), sensors_lpp.getSize());
      uint8_t channel, type;
      while(reader.readHeader(channel, type)) {
        reader.skipData(type);
        sensors_nb ++;
      }
      sensors_scroll = sensors_nb > UI_RECENT_LIST_SIZE;
      if (display.isEink()) // preserve eink displays
        next_sensors_refresh = millis() + 60000; // refresh sensor values every 1 min
      else
        next_sensors_refresh = millis() + 5000; // refresh sensor values every 5 sec
    }
  }

public:
  HomeScreen(UITask* task, mesh::RTCClock* rtc, SensorManager* sensors, NodePrefs* node_prefs)
     : _task(task), _rtc(rtc), _sensors(sensors), _node_prefs(node_prefs), _page(0),
       _shutdown_init(false), _shutdown_armed(false), _shutdown_armed_ms(0), sensors_lpp(200)
  {
    memset(recent, 0, sizeof(recent));
    recent_next_idx = 0;
    recent_scroll = 0;
  }

#ifdef RAK_WISMESHTAP
  // Patch charge-green fill without startFrame/display() — Home's clock/date/% and
  // page-dot overlays stay put. Fast full-frame charge ticks made the rightmost
  // dots blink (wide mono dirty region restored overlays left→right).
  void pulseChargeBreath(DisplayDriver& display) {
    if (!_batt_fill_ok || !board.isExternalPowered()) return;
#ifndef BATT_MIN_MILLIVOLTS
  #define BATT_MIN_MILLIVOLTS 3000
#endif
#ifndef BATT_MAX_MILLIVOLTS
  #define BATT_MAX_MILLIVOLTS 4200
#endif
    uint16_t mv = _task->getBattMilliVolts();
    int pct = ((int)mv - BATT_MIN_MILLIVOLTS) * 100 /
              (BATT_MAX_MILLIVOLTS - BATT_MIN_MILLIVOLTS);
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    int fillWidth = (pct * _batt_fmax) / 100;
    if (fillWidth < 0) fillWidth = 0;
    if (fillWidth > _batt_fmax) fillWidth = _batt_fmax;
    const int BATT_FULL_PCT = 95;
    if (pct >= BATT_FULL_PCT) {
      fillWidth = _batt_fmax;
    } else {
      const uint32_t period = 2800;
      const int soft_span = 2;
      int peak = fillWidth + soft_span;
      if (peak > _batt_fmax) peak = _batt_fmax;
      uint32_t t = millis() % period;
      uint32_t half = period / 2;
      int span = peak - fillWidth;
      if (span >= 1) {
        if (t < half) fillWidth = fillWidth + (int)((span * t) / half);
        else fillWidth = peak - (int)((span * (t - half)) / half);
      }
    }
    if (fillWidth == _batt_fill) return;
    if (fillWidth < _batt_fill) {
      tapDisp(display).fillRgbDirect(_batt_fx + fillWidth, _batt_fy,
                            _batt_fill - fillWidth, _batt_fh,
                            UIColor::window_bkg);
    } else {
      tapDisp(display).fillRgbDirect(_batt_fx + _batt_fill, _batt_fy,
                            fillWidth - _batt_fill, _batt_fh, kChargeGreen);
    }
    _batt_fill = (int16_t)fillWidth;
  }

  bool chargeBreathDue() const {
    return _batt_fill_ok && board.isExternalPowered() &&
           (int32_t)(millis() - _next_charge_breath_ms) >= 0;
  }

  void scheduleNextChargeBreath() {
    // ~2.8s breath / ≤2px → ~700–900ms is enough; avoid Home-wide mono flushes.
    _next_charge_breath_ms = millis() + 800;
  }
#endif

  int countRecent() const {
    int n = 0;
    for (int i = 0; i < UI_RECENT_LIST_SIZE; i++) {
      if (recent[i].name[0] != 0) n++;
    }
    return n;
  }

  static int clampScroll(int scroll, int count, int visible) {
    int maxs = (count > visible) ? (count - visible) : 0;
    if (scroll < 0) return 0;
    if (scroll > maxs) return maxs;
    return scroll;
  }

  bool handleListScroll(int dir) {
    if (_page == HomePage::RECENT) {
      recent_scroll = clampScroll(recent_scroll + dir, countRecent(), recent_visible);
      return true;
    }
#if UI_SENSORS_PAGE == 1
    if (_page == HomePage::SENSORS) {
      int vis = UI_RECENT_LIST_SIZE;
      sensors_scroll_offset = clampScroll(sensors_scroll_offset + dir, sensors_nb, vis);
      return true;
    }
#endif
#if UI_DISCOVER_SCREEN
    if (_page == HomePage::DISCOVERY) {
      disc_scroll = clampScroll(disc_scroll + dir, (int)disc_nodes_count, disc_visible);
      return true;
    }
#endif
    return false;
  }

  void clearShutdownArmed() {
    _shutdown_armed = false;
    _shutdown_armed_ms = 0;
  }

  const char* currentPageName() const {
    switch (_page) {
      case HomePage::FIRST: return "Home";
      case HomePage::RECENT: return "Recent";
#if UI_HAS_TOUCH
      case HomePage::CHATS: return "Chats";
#endif
      case HomePage::RADIO: return "Radio";
#ifdef BLE_PIN_CODE
      case HomePage::BLUETOOTH: return "Bluetooth";
#endif
      case HomePage::ADVERT: return "Advert";
#if ENV_INCLUDE_GPS == 1
      case HomePage::GPS: return "GPS";
#endif
#if UI_SENSORS_PAGE == 1
      case HomePage::SENSORS: return "Sensors";
#endif
#if UI_DISCOVER_SCREEN
      case HomePage::DISCOVERY: return "Discover";
#endif
#ifndef UI_NO_HIBERNATE
      case HomePage::SHUTDOWN: return "Hibernate";
#endif
      default: return "";
    }
  }

  void addToRecents(ContactInfo &contact) {
    auto p = &recent[recent_next_idx];
    recent_next_idx = (recent_next_idx + 1) % UI_RECENT_LIST_SIZE;

    StrHelper::strncpy(p->name, contact.name, sizeof(p->name));
    p->recv_timestamp = _rtc->getCurrentTime();
  }

#if UI_DISCOVER_SCREEN
  bool sendDiscoverRequest() {
    uint8_t cmd_bytes[6];
    cmd_bytes[0] = CTL_TYPE_NODE_DISCOVER_REQ | 1; // DISCOVER_REQ | prefix only
    cmd_bytes[1] = 0xFF;     // Repeaters
    _task->getMesh()->getRNG()->random((uint8_t *) &disc_node_req_tag, 4);  // generate random tag
    memcpy(&cmd_bytes[2], &disc_node_req_tag, 4);
    disc_nodes_count = 0;
    disc_scroll = 0;
    mesh::Packet* req = _task->getMesh()->createControlData(cmd_bytes, sizeof(cmd_bytes));
    if (req) {
      _task->getMesh()->sendZeroHop(req);
      discovery_req_time = millis();
      return true;
    }
    return false;
  }

  void handleDiscoverResponse(const mesh::Packet* packet) {
    if (disc_nodes_count < DISCOVERED_NODES_TABLE_SIZE && memcmp(&packet->payload[2], &disc_node_req_tag, 4) == 0) {
      auto d = &discovered[disc_nodes_count++];
      memcpy(d->pubkey_prefix, &packet->payload[6], 8);
      d->type = packet->payload[0] & 0xF;
      d->snr_out = ((int8_t)packet->payload[1]) / 4.0;
      d->snr_in = radio_driver.getLastSNR();
      ContactInfo* c = _task->getMesh()->lookupContactByPubKey(&packet->payload[6], 8);
      if (c != NULL) {
        strncpy(d->name, c->name, 32);
      } else {
        d->name[0] = 0;
      }
    }
  }
#endif

  void poll() override {
#ifndef UI_NO_HIBERNATE
    // Auto-cancel confirm if user waits too long
    if (_shutdown_armed && !_shutdown_init &&
        (millis() - _shutdown_armed_ms) > 5000) {
      clearShutdownArmed();
    }
#endif
    if (_shutdown_init && !_task->isButtonPressed()) {  // must wait for USR button to be released
      _task->shutdown();
    }
  }

  int render(DisplayDriver& display) override {
    _aktion_hit = false;  // redraw will re-register if this page has an Aktion button
    display.setColor(UIColor::title_bkg);
    display.fillRect(0, 0, display.width(), UI_TITLE_H);
    char tmp[80];
    display.setTextSize(1);
    display.setColor(UIColor::title_txt);

#ifdef RAK_WISMESHTAP
    // Title bar: left label | centered page name | G/B + battery.
    // Draw right chrome first so we know how much left room remains.
    renderBatteryIndicator(display, _task->getBattMilliVolts());

    const char* page_name = currentPageName();
    display.setColor(UIColor::title_txt);
    display.drawTextCentered(display.width() / 2, 2, page_name);

    // Keep left label from colliding with centered page title.
    int page_w = display.getTextWidth(page_name);
    int max_left = display.width() / 2 - page_w / 2 - 3;
    if (max_left < 8) max_left = 8;
#if UI_HAS_TOUCH
    if (_page == HomePage::CHATS) {
      char back_lbl[16];
      display.translateUTF8ToBlocks(back_lbl, "Back", sizeof(back_lbl));
      display.drawTextEllipsized(0, 2, max_left, back_lbl);
    } else
#endif
    {
      char filtered_name[sizeof(_node_prefs->node_name) * 2];
      display.translateUTF8ToBlocks(filtered_name, _node_prefs->node_name, sizeof(filtered_name));
      display.drawTextEllipsized(0, 2, max_left, filtered_name);
    }
#else
    // node name
    char filtered_name[sizeof(_node_prefs->node_name) * 2];
    display.translateUTF8ToBlocks(filtered_name, _node_prefs->node_name, sizeof(filtered_name));
    display.setCursor(0, 2);
    display.print(filtered_name);

    // battery voltage
    renderBatteryIndicator(display, _task->getBattMilliVolts());
#endif

    // Page dots just under the title strip (TAP: UI_TITLE_H=9 / UI_DOTS_Y=10).
    // Real circular dots (fillCircle); selected white/larger, idle lighter gray.
    const ColorVal selected_dot =
        (UIColor::title_bkg == UIColor::window_bkg) ? UIColor::title_txt : UIColor::title_bkg;
#ifdef RAK_WISMESHTAP
    // Dimmer than secondary_txt (0xAD55 / ~#A8A8) so idle dots recede vs white selected.
    const ColorVal idle_dot = (ColorVal)0x6B4D;  // RGB565 ~#6B6B6B
#else
    const ColorVal idle_dot = selected_dot;
#endif
    int y = UI_DOTS_Y;
    int x = display.width() / 2 - 5 * (HomePage::Count-1);
    for (uint8_t i = 0; i < HomePage::Count; i++, x += 10) {
      // Centers match the old 2x2 / 4x4 rect midpoints at (x+1, y+1).
      const int cx = x + 1;
      const int cy = y + 1;
      if (i == _page) {
        display.setColor(selected_dot);
        tapDisp(display).fillCircle(cx, cy, 2);
      } else {
        display.setColor(idle_dot);
        tapDisp(display).fillCircle(cx, cy, 1);
      }
    }

    if (_page == HomePage::FIRST) {
      static constexpr uint32_t MIN_VALID_RTC_EPOCH = 1735689600UL; // 2025-01-01 00:00:00 UTC
      uint32_t raw_now = _rtc->getCurrentTime();
      bool rtc_valid = (raw_now >= MIN_VALID_RTC_EPOCH);
      const bool compact_screen = (display.height() < 120);

      char time_str[8] = "--:--";
      char date_str[12] = "";
      if (_node_prefs->ui_show_clock) {
        if (rtc_valid) {
          uint32_t local_now = (uint32_t)((int64_t)raw_now + (int64_t)(_node_prefs->tz_offset * 3600.0f));
          DateTime dt (local_now);
          snprintf(time_str, sizeof(time_str), "%02d:%02d", dt.hour(), dt.minute());
          if (compact_screen) {
            snprintf(date_str, sizeof(date_str), "%02d/%02d/%02d", dt.day(), dt.month(), dt.year() % 100);
          } else {
            snprintf(date_str, sizeof(date_str), "%02d/%02d/%d", dt.day(), dt.month(), dt.year());
          }
        } else {
          strcpy(date_str, compact_screen ? "--/--/--" : "--/--/----");
        }
      }

      if (_node_prefs->ui_show_clock && compact_screen) {
        display.setColor(UIColor::primary_txt);
        display.setTextSize(1);
        snprintf(tmp, sizeof(tmp), "MSG:%d", _task->getMsgCount());
        display.drawTextLeftAlign(0, UI_DOTS_Y + 5, tmp);
        display.setColor(UIColor::secondary_txt);
        display.drawTextRightAlign(display.width() - 1, UI_DOTS_Y + 5, date_str);

        display.setColor(UIColor::primary_txt);
        #ifdef ENABLE_WIFI_INTERFACE
        display.setTextSize(1);
        display.drawTextCentered(display.width() / 2, 29, time_str);
        IPAddress ip = WiFi.localIP();
        snprintf(tmp, sizeof(tmp), "IP: %d.%d.%d.%d", ip[0], ip[1], ip[2], ip[3]);
        display.drawTextCentered(display.width() / 2, 40, tmp);
        #else
        display.setTextSize(2);
        display.drawTextCentered(display.width() / 2, 30, time_str);
        #endif

#ifdef RAK_WISMESHTAP
        // Battery capacity under the clock, e.g. "4.2V (100%)".
        {
          uint16_t mv = _task->getBattMilliVolts();
#ifndef BATT_MIN_MILLIVOLTS
  #define BATT_MIN_MILLIVOLTS 3000
#endif
#ifndef BATT_MAX_MILLIVOLTS
  #define BATT_MAX_MILLIVOLTS 4200
#endif
          int pct = ((int)mv - BATT_MIN_MILLIVOLTS) * 100 /
                    (BATT_MAX_MILLIVOLTS - BATT_MIN_MILLIVOLTS);
          if (pct < 0) pct = 0;
          if (pct > 100) pct = 100;
          display.setColor(UIColor::primary_txt);
          display.setTextSize(1);
          snprintf(tmp, sizeof(tmp), "%u.%uV (%d%%)",
                   (unsigned)(mv / 1000),
                   (unsigned)((mv % 1000) / 100),
                   pct);
          display.drawTextCentered(display.width() / 2, 42, tmp);
        }
#endif

        if (_task->hasConnection()) {
#ifdef RAK_WISMESHTAP
          // Buffered text shares one flush color on ST7789; keep body white (see endFrame).
          display.setColor(UIColor::primary_txt);
#else
          display.setColor(UIColor::warning_txt);
#endif
          display.setTextSize(1);
          display.drawTextCentered(display.width() / 2, 51, "< Connected >");
        } else if (_task->getBLEPin() != 0) { // BT pin
#ifdef RAK_WISMESHTAP
          display.setColor(UIColor::primary_txt);
#else
          display.setColor(UIColor::warning_txt);
#endif
          display.setTextSize(1);
          snprintf(tmp, sizeof(tmp), "Pin:%lu", (unsigned long)_task->getBLEPin());
          display.drawTextCentered(display.width() / 2, 51, tmp);
        }
      } else {
        display.setColor(UIColor::primary_txt);
        #ifdef ENABLE_WIFI_INTERFACE
        // smaller unread message ui for wifi variants
        display.setTextSize(1);
        sprintf(tmp, "Unread Msg: %d", _task->getMsgCount());
        display.drawTextCentered(display.width() / 2, 22, tmp);
        #else
        // larger unread message ui for non wifi variants
        display.setTextSize(2);
        sprintf(tmp, "MSG: %d", _task->getMsgCount());
        display.drawTextCentered(display.width() / 2, 22, tmp);
        #endif
        if (_node_prefs->ui_show_clock) {
          display.setTextSize(3);
          display.drawTextCentered(display.width() / 2, 60, time_str);
          display.setTextSize(1);
          display.drawTextCentered(display.width() / 2, 80, date_str);
        }
        #ifdef ENABLE_WIFI_INTERFACE
          IPAddress ip = WiFi.localIP();
          snprintf(tmp, sizeof(tmp), "IP: %d.%d.%d.%d", ip[0], ip[1], ip[2], ip[3]);
          display.setTextSize(1);
          display.drawTextCentered(display.width() / 2, 32, tmp);
        #endif
        if (_task->hasConnection()) {
#ifdef RAK_WISMESHTAP
          display.setColor(UIColor::primary_txt);
#else
          display.setColor(UIColor::warning_txt);
#endif
          display.setTextSize(1);
          if (_node_prefs->ui_show_clock)
            display.drawTextCentered(display.width() / 2, 110, "< Connected >");
          else
            display.drawTextCentered(display.width() / 2, 43, "< Connected >");
        } else if (_task->getBLEPin() != 0) { // BT pin
#ifdef RAK_WISMESHTAP
          display.setColor(UIColor::primary_txt);
#else
          display.setColor(UIColor::warning_txt);
#endif
          sprintf(tmp, "Pin:%lu", (unsigned long)_task->getBLEPin());
          if (_node_prefs->ui_show_clock) {
            display.setTextSize(1);
            display.drawTextCentered(display.width() / 2, 110, tmp);
          } else {
            display.setTextSize(2);
            display.drawTextCentered(display.width() / 2, 43, tmp);
          }
        }
      }
    } else if (_page == HomePage::RECENT) {
      display.setColor(UIColor::primary_txt);
      const int row_h = 9;
      const int list_y0 = UI_DOTS_Y + 5;  // clear page dots
      const int list_bottom = display.height() - 1;
      recent_visible = (list_bottom - list_y0) / row_h;
      if (recent_visible < 1) recent_visible = 1;
      int n = countRecent();
      recent_scroll = clampScroll(recent_scroll, n, recent_visible);
      const bool scrollable = n > recent_visible;
      const int scroll_gutter = scrollable ? 3 : 0;
      int y = list_y0;
      int shown = 0;
      int skipped = 0;
      for (int i = 0, k = recent_next_idx; i < UI_RECENT_LIST_SIZE; i++, k = (k + 1) % UI_RECENT_LIST_SIZE) {
        auto a = &recent[k];
        if (a->name[0] == 0) continue;  // empty slot
        if (skipped < recent_scroll) {
          skipped++;
          continue;
        }
        if (shown >= recent_visible) break;
        shown++;
        int secs = _rtc->getCurrentTime() - a->recv_timestamp;
        if (secs < 60) {
          sprintf(tmp, "%ds", secs);
        } else if (secs < 60*60) {
          sprintf(tmp, "%dm", secs / 60);
        } else {
          sprintf(tmp, "%dh", secs / (60*60));
        }

        int timestamp_width = display.getTextWidth(tmp);
        int max_name_width = display.width() - timestamp_width - 1 - scroll_gutter;

        char filtered_recent_name[sizeof(a->name) * 2];
        display.translateUTF8ToBlocks(filtered_recent_name, a->name, sizeof(filtered_recent_name));
        display.drawTextEllipsized(0, y, max_name_width, filtered_recent_name);
        display.setCursor(display.width() - timestamp_width - 1 - scroll_gutter, y);
        display.print(tmp);
        y += row_h;
      }
      if (n == 0) {
        display.drawTextCentered(display.width() / 2, 32, "No recent adverts");
      } else {
        drawListScrollCue(display, list_y0, list_y0 + recent_visible * row_h,
                          recent_scroll, recent_visible, n);
      }
#if UI_HAS_TOUCH
    } else if (_page == HomePage::CHATS) {
      // Page name already in status bar — body is unread count + Aktion only.
      display.setTextSize(1);
      display.setColor(UIColor::primary_txt);
      sprintf(tmp, "unread:%d", _task->getMsgCount());
      display.drawTextCentered(display.width() / 2, 28, tmp);
      display.setColor(UIColor::title_txt);
      drawAktionButton(display, HINT_OPEN);
#endif
    } else if (_page == HomePage::RADIO) {
      display.setColor(UIColor::primary_txt);
      display.setTextSize(1);
      // freq / sf
      display.setCursor(0, 20);
      sprintf(tmp, "FQ: %06.3f   SF: %d", _node_prefs->freq, _node_prefs->sf);
      display.print(tmp);

      display.setCursor(0, 31);
      sprintf(tmp, "BW: %03.2f     CR: %d", _node_prefs->bw, _node_prefs->cr);
      display.print(tmp);

      // tx power,  noise floor
      display.setCursor(0, 42);
      sprintf(tmp, "TX: %ddBm", _node_prefs->tx_power_dbm);
      display.print(tmp);
      display.setCursor(0, 53);
      sprintf(tmp, "Noise floor: %d", radio_driver.getNoiseFloor());
      display.print(tmp);
#ifdef BLE_PIN_CODE
    } else if (_page == HomePage::BLUETOOTH) {
#ifdef RAK_WISMESHTAP
      // No center toggle icon — bottom Aktion button is the control.
      const bool bt_on = _task->isBluetoothEnabled();
      display.setTextSize(1);
      display.setColor(UIColor::secondary_txt);
      display.drawTextCentered(display.width() / 2, 28, bt_on ? "Bluetooth: ON" : "Bluetooth: OFF");
      display.setColor(UIColor::title_txt);
      drawAktionButton(display, bt_on ? HINT_BT_OFF : HINT_BT_ON);
#else
      display.setColor(UIColor::corp_blue);
      display.drawXbm((display.width() - 32) / 2, 14,
          _task->isBluetoothEnabled() ? bluetooth_on : bluetooth_off,
          32, 32);
#endif
#endif
    } else if (_page == HomePage::ADVERT) {
#ifdef RAK_WISMESHTAP
      // Title already in status bar; Aktion sends flood advert.
      display.setColor(UIColor::title_txt);
      drawAktionButton(display, HINT_ADVERT);
#else
      display.setColor(UIColor::corp_blue);
      display.drawXbm((display.width() - 32) / 2, 14, advert_icon, 32, 32);
#endif
#if ENV_INCLUDE_GPS == 1
    } else if (_page == HomePage::GPS) {
      LocationProvider* nmea = sensors.getLocationProvider();
      char buf[50];
      bool gps_state = _task->getGPSState();
      bool hasFix = false;
      char age_buf[20] = "";
      if (nmea != NULL) {
        uint32_t fix_age = nmea->getLastFixAge();
        if (fix_age == UINT32_MAX) {
#ifdef RAK_WISMESHTAP
          strcpy(age_buf, "no fix");
#else
          strcpy(age_buf, "no fix");
#endif
        } else {
#ifdef RAK_WISMESHTAP
          formatFixAgeLabel(age_buf, sizeof(age_buf), fix_age);
#else
          formatFixAge(age_buf, sizeof(age_buf), fix_age);
#endif
          hasFix = true;
        }
      }

#ifdef RAK_WISMESHTAP
      // Status rows left + Meshtastic-style COG rose right (u-blox headMot only when moving).
      int y = 18;
      display.setTextSize(1);
      bool cog_valid = false;
      float cog_deg = 0.0f;
      if (nmea == NULL) {
        display.setColor(UIColor::secondary_txt);
        display.drawTextCentered(display.width() / 2, y, "GPS unreachable");
      } else if (!gps_state) {
        display.setColor(UIColor::secondary_txt);
        display.drawTextCentered(display.width() / 2, 28, "GPS: OFF");
      } else {
        const int compass_r = 16;
        const int compass_cx = display.width() - compass_r - 3;
        const int compass_cy = 29;
        const int text_right = compass_cx - compass_r - 2;

        if (TapLocationProvider* tap_nmea = tapLocation(nmea)) {
          cog_valid = tap_nmea->getCourseOverGroundDeg(cog_deg);
        }

        display.setColor(UIColor::secondary_txt);
        display.drawTextLeftAlign(0, y, "Sat");
        display.setColor(UIColor::primary_txt);
        sprintf(buf, "%d", nmea->satellitesCount());
        display.drawTextRightAlign(text_right, y, buf);
        y += 9;
        display.setColor(UIColor::secondary_txt);
        display.drawTextLeftAlign(0, y, "Age");
        display.setColor(UIColor::primary_txt);
        if (strncmp(age_buf, "Age ", 4) == 0)
          display.drawTextRightAlign(text_right, y, age_buf + 4);
        else
          display.drawTextRightAlign(text_right, y, age_buf);
        if (hasFix) {
          y += 9;
          display.setColor(UIColor::secondary_txt);
          display.drawTextLeftAlign(0, y, "Pos");
          display.setColor(UIColor::primary_txt);
          sprintf(buf, "%.3f %.3f",
              nmea->getLatitude() / 1000000., nmea->getLongitude() / 1000000.);
          display.drawTextRightAlign(text_right, y, buf);
          y += 9;
          if (y + 9 < aktionContentCeiling(display)) {
            display.setColor(UIColor::secondary_txt);
            display.drawTextLeftAlign(0, y, "Alt");
            display.setColor(UIColor::primary_txt);
            sprintf(buf, "%.0fm", nmea->getAltitude() / 1000.);
            display.drawTextRightAlign(text_right, y, buf);
          }
        }
        if (cog_valid && y + 9 < aktionContentCeiling(display)) {
          y += 9;
          display.setColor(UIColor::secondary_txt);
          display.drawTextLeftAlign(0, y, "Course");
          display.setColor(UIColor::primary_txt);
          sprintf(buf, "%d", (int)(cog_deg + 0.5f));
          display.drawTextRightAlign(text_right, y, buf);
        }

        display.setColor(UIColor::primary_txt);
        tapDisp(display).drawCompassRose(compass_cx, compass_cy, compass_r, cog_valid, cog_deg);
        if (!cog_valid) {
          display.setColor(UIColor::secondary_txt);
          display.drawTextCentered(compass_cx, compass_cy - 6, "No");
          display.drawTextCentered(compass_cx, compass_cy + 2, "Course");
        }
      }
      display.setColor(UIColor::title_txt);
      drawAktionButton(display, gps_state ? HINT_GPS_OFF : HINT_GPS_ON);
      if (!gps_state) return 5000;
      return cog_valid ? 500 : 1000;
#else
      display.setColor(gps_state ? UIColor::corp_blue : UIColor::secondary_txt);
      display.drawXbm((display.width() - 32) / 2, 14,
          gps_state ? gps_on : gps_off, 32, 32);

      int y = 47;
      display.setTextSize(1);
      if (nmea == NULL) {
        display.setColor(UIColor::secondary_txt);
        display.drawTextCentered(display.width() / 2, y, "Can't access GPS");
      } else if (!gps_state) {
        display.setColor(UIColor::secondary_txt);
        display.drawTextCentered(display.width() / 2, y, "OFF");
      } else {
        display.setColor(UIColor::secondary_txt);
        display.drawTextLeftAlign(0, y, "Sats");
        display.setColor(UIColor::primary_txt);
        sprintf(buf, "%d", nmea->satellitesCount());
        display.drawTextRightAlign(display.width() - 1, y, buf);
        y += 9;
        display.setColor(UIColor::secondary_txt);
        display.drawTextLeftAlign(0, y, "Age");
        display.setColor(UIColor::primary_txt);
        display.drawTextRightAlign(display.width() - 1, y, age_buf);
        if (hasFix) {
          y += 9;
          display.setColor(UIColor::secondary_txt);
          display.drawTextLeftAlign(0, y, "Pos");
          display.setColor(UIColor::primary_txt);
          sprintf(buf, "%.4f %.4f",
              nmea->getLatitude() / 1000000., nmea->getLongitude() / 1000000.);
          display.drawTextRightAlign(display.width() - 1, y, buf);
          y += 9;
          if (y <= 58) {
            display.setColor(UIColor::secondary_txt);
            display.drawTextLeftAlign(0, y, "Alt");
            display.setColor(UIColor::primary_txt);
            sprintf(buf, "%.1fm", nmea->getAltitude() / 1000.);
            display.drawTextRightAlign(display.width() - 1, y, buf);
          }
        }
        return 2000;
      }
#endif
#endif
#if UI_SENSORS_PAGE == 1
    } else if (_page == HomePage::SENSORS) {
      int y = 18;
      refresh_sensors();
      if (sensors_nb == 0) {
        display.setColor(UIColor::primary_txt);
        display.drawTextCentered(display.width() / 2, 32, "No sensor readings");
        return 5000;
      }
      char buf[30];
      char name[30];
      LPPReader r(sensors_lpp.getBuffer(), sensors_lpp.getSize());

      for (int i = 0; i < sensors_scroll_offset; i++) {
        uint8_t channel, type;
        r.readHeader(channel, type);
        r.skipData(type);
      }

      for (int i = 0; i < (sensors_scroll?UI_RECENT_LIST_SIZE:sensors_nb); i++) {
        if (y > display.height() - 8) break;
        uint8_t channel, type;
        if (!r.readHeader(channel, type)) { // reached end, reset
          r.reset();
          r.readHeader(channel, type);
        }

        display.setCursor(0, y);
        float v;
        switch (type) {
          case LPP_GPS: // GPS
            float lat, lon, alt;
            r.readGPS(lat, lon, alt);
            strcpy(name, "gps"); sprintf(buf, "%.4f %.4f", lat, lon);
            break;
          case LPP_VOLTAGE:
            r.readVoltage(v);
            strcpy(name, "voltage"); sprintf(buf, "%6.2f", v);
            break;
          case LPP_CURRENT:
            r.readCurrent(v);
            strcpy(name, "current"); sprintf(buf, "%.3f", v);
            break;
          case LPP_TEMPERATURE:
            r.readTemperature(v);
            strcpy(name, "temperature"); sprintf(buf, "%.2f", v);
            break;
          case LPP_RELATIVE_HUMIDITY:
            r.readRelativeHumidity(v);
            strcpy(name, "humidity"); sprintf(buf, "%.2f", v);
            break;
          case LPP_BAROMETRIC_PRESSURE:
            r.readPressure(v);
            strcpy(name, "pressure"); sprintf(buf, "%.2f", v);
            break;
          case LPP_ALTITUDE:
            r.readAltitude(v);
            strcpy(name, "altitude"); sprintf(buf, "%.0f", v);
            break;
          case LPP_POWER:
            r.readPower(v);
            strcpy(name, "power"); sprintf(buf, "%6.2f", v);
            break;
          default:
            r.skipData(type);
            strcpy(name, "unk"); sprintf(buf, "");
        }
        display.setCursor(0, y);
        display.setColor(UIColor::secondary_txt);
        display.print(name);
        display.setColor(UIColor::primary_txt);
        display.setCursor(
          display.width()-display.getTextWidth(buf)-1, y
        );
        display.print(buf);
        y = y + 12;
      }
#ifdef RAK_WISMESHTAP
      // TAP: vertical drag owns sensors list scroll (no auto-tick).
      sensors_scroll_offset = clampScroll(sensors_scroll_offset, sensors_nb,
          sensors_scroll ? UI_RECENT_LIST_SIZE : sensors_nb);
#else
      if (sensors_scroll) sensors_scroll_offset = (sensors_scroll_offset+1)%sensors_nb;
      else sensors_scroll_offset = 0;
#endif
#endif
#if UI_DISCOVER_SCREEN
    } else if (_page == HomePage::DISCOVERY) {
      int count = disc_nodes_count;
      const bool searching = millis() < discovery_req_time + 5000;
      display.setColor(UIColor::primary_txt);
      // Dense rows + one-line bottom Aktion → ~4 visible entries on 128×64.
      const int row_h = 9;
      const int list_y0 = UI_DOTS_Y + 5;  // clear page dots
      const int list_bottom = searching ? (display.height() - 1) : aktionContentCeiling(display);
      disc_visible = (list_bottom - list_y0) / row_h;
      if (disc_visible < 1) disc_visible = 1;
      disc_scroll = clampScroll(disc_scroll, count, disc_visible);
      const bool scrollable = count > disc_visible;
      const int scroll_gutter = scrollable ? 3 : 0;
      int y = list_y0;
      int end = disc_scroll + disc_visible;
      if (end > count) end = count;
      for (int i = disc_scroll; i < end; i++, y += row_h) {
        char name[32];
        auto a = &discovered[i];
        if ((a->name[0] == 0) || !_node_prefs->ui_nd_name) {
          mesh::Utils::toHex(name, a->pubkey_prefix, 4);
        } else {
          strncpy(name, a->name, 32);
        }
        char filtered_name[sizeof(name) * 2];
        char snr_s[12];
        if (strlen(name) <= 8) { // display snr_o
          sprintf(snr_s, "%02.1f>%02.1f", a->snr_out, a->snr_in);
        } else {
          sprintf(snr_s, "%02.1f", a->snr_in);
        }
        int snr_width = display.getTextWidth(snr_s);
        int max_name_width = display.width() - snr_width - 1 - scroll_gutter;
        display.translateUTF8ToBlocks(filtered_name, name, sizeof(filtered_name));
        display.drawTextEllipsized(0, y, max_name_width, filtered_name);
        display.setCursor(display.width() - snr_width - 1 - scroll_gutter, y);
        display.print(snr_s);
      }
      if (count == 0 && !searching) {
        display.setColor(UIColor::secondary_txt);
        display.drawTextCentered(display.width() / 2, 28, "No nodes yet");
      } else {
        drawListScrollCue(display, list_y0, list_y0 + disc_visible * row_h,
                          disc_scroll, disc_visible, count);
      }
      if (searching) {
        return 1000; // more frequent updates just after req
      } else {
#ifdef RAK_WISMESHTAP
        display.setColor(UIColor::title_txt);
        drawAktionButton(display, HINT_DISCOVER);
#else
        if (count < DISCOVERED_NODES_TABLE_SIZE - 1) {
          y = 10 + 11 * DISCOVERED_NODES_TABLE_SIZE;
          display.setColor(UIColor::secondary_txt);
          display.drawTextCentered(display.width() / 2, y, HINT_DISCOVER);
        }
#endif
      }
#endif
#ifndef UI_NO_HIBERNATE
    } else if (_page == HomePage::SHUTDOWN) {
      display.setColor(UIColor::corp_blue);
      display.setTextSize(1);
      if (_shutdown_init) {
        display.setColor(UIColor::warning_txt);
        display.drawTextCentered(display.width() / 2, 34, "hibernating...");
#ifdef RAK_WISMESHTAP
      } else if (_shutdown_armed) {
        // Center power icon between page-dots and bottom Aktion button.
        // 32px XBM uses isotropic min-scale (2.5) vs layout Y (3.75) → ~21 logical tall.
        const int icon_sz = 32;
        const int band_top = 18;  // clear of dots at y=14
        const int band_bot = aktionContentCeiling(display);
        const int vis_h = (icon_sz * 2) / 3;
        int y_icon = band_top + (band_bot - band_top - vis_h) / 2;
        if (y_icon < band_top) y_icon = band_top;
        display.setColor(UIColor::warning_txt);
        display.drawXbm((display.width() - icon_sz) / 2, y_icon, power_icon, icon_sz, icon_sz);
        display.setColor(UIColor::title_txt);
        drawAktionButton(display, HINT_AGAIN);
        return 500;
      } else {
        // Title already in status bar ("Hibernate"); icon vertically centered in body.
        const int icon_sz = 32;
        const int band_top = 18;  // clear of dots at y=14
        const int band_bot = aktionContentCeiling(display);
        const int vis_h = (icon_sz * 2) / 3;
        int y_icon = band_top + (band_bot - band_top - vis_h) / 2;
        if (y_icon < band_top) y_icon = band_top;
        display.setColor(UIColor::corp_blue);
        display.drawXbm((display.width() - icon_sz) / 2, y_icon, power_icon, icon_sz, icon_sz);
        display.setColor(UIColor::title_txt);
        drawAktionButton(display, HINT_HIBERNATE);
#else
      } else if (_shutdown_armed) {
        display.setColor(UIColor::warning_txt);
        display.drawXbm((display.width() - 32) / 2, 14, power_icon, 32, 32);
        display.drawTextCentered(display.width() / 2, 48, "CONFIRM?");
        display.setColor(UIColor::secondary_txt);
        display.drawTextCentered(display.width() / 2, 58, HINT_AGAIN);
        return 500;
      } else {
        display.setColor(UIColor::secondary_txt);
        display.drawXbm((display.width() - 32) / 2, 18, power_icon, 32, 32);
        display.drawTextCentered(display.width() / 2, 64 - 11, HINT_HIBERNATE);
#endif
      }
#endif
    }
    // Charge breath is overlay-only (pulseChargeBreath) while docked — do not
    // force a 400ms full Home redraw (clock/date/% + dots wipe/restore flicker).
    return 5000;   // next render after 5000 ms
  }

  bool handleInput(char c) override {
    if (c == KEY_LEFT || c == KEY_PREV) {
#ifndef UI_NO_HIBERNATE
      clearShutdownArmed();
#endif
      _page = (_page + HomePage::Count - 1) % HomePage::Count;
      return true;
    }
    if (c == KEY_NEXT || c == KEY_RIGHT) {
#ifndef UI_NO_HIBERNATE
      clearShutdownArmed();
#endif
      _page = (_page + 1) % HomePage::Count;
      // No page-entry alert splash — open directly into content.
      return true;
    }
    if (c == KEY_UP) return handleListScroll(-1);
    if (c == KEY_DOWN) return handleListScroll(1);
#if UI_HAS_TOUCH
    // Title/select = rename; center on home MSG = open chats
    if (c == KEY_SELECT && _page == HomePage::FIRST) {
      _task->openNameEditor();
      return true;
    }
    if (c == KEY_ENTER && _page == HomePage::FIRST) {
      _task->openChatsList();
      return true;
    }
    if (c == KEY_ENTER && _page == HomePage::CHATS) {
      _task->openChatsList();
      return true;
    }
#endif
#ifdef BLE_PIN_CODE
    if (c == KEY_ENTER && _page == HomePage::BLUETOOTH) {
      if (_task->isBluetoothEnabled()) {  // toggle Bluetooth on/off
        _task->disableBluetooth();
      } else {
        _task->enableBluetooth();
      }
      return true;
    }
#endif
    if (c == KEY_ENTER && _page == HomePage::ADVERT) {
      _task->notify(UIEventType::ack);

      mesh::Packet* pkt;
      if (_node_prefs->advert_loc_policy == ADVERT_LOC_NONE) {
        pkt = _task->getMesh()->createSelfAdvert(_node_prefs->node_name);
      } else {
        pkt = _task->getMesh()->createSelfAdvert(_node_prefs->node_name, sensors.node_lat, sensors.node_lon);
      }
      if (pkt) {
        _task->getMesh()->sendZeroHop(pkt);
        _task->showAlert("Advert sent!", 1000);
      } else {
        _task->showAlert("Advert failed..", 1000);
      }
      return true;
    }
#if ENV_INCLUDE_GPS == 1
    if (c == KEY_ENTER && _page == HomePage::GPS) {
      if (_node_prefs->ui_gps_action == 1) _task->triggerGPS(); else _task->toggleGPS();
      return true;
    }
#endif
#if UI_SENSORS_PAGE == 1
    if (c == KEY_ENTER && _page == HomePage::SENSORS) {
      _task->toggleGPS();
      next_sensors_refresh=0;
      return true;
    }
#endif
#if UI_DISCOVER_SCREEN
    if (c == KEY_ENTER && _page == HomePage::DISCOVERY) {
      if (millis() > discovery_req_time + 5000) { // rate limiter
        sendDiscoverRequest();
      }
      return true;
    }
    if (c == KEY_SELECT && _page == HomePage::DISCOVERY) {
      _node_prefs->ui_nd_name = !_node_prefs->ui_nd_name;
      return true;
    }
#endif
#ifndef UI_NO_HIBERNATE
    if (c == KEY_ENTER && _page == HomePage::SHUTDOWN) {
      // Two-step confirm: first arms, second actually hibernates (avoids
      // accidental power-off from a single center tap / button press).
      if (!_shutdown_armed) {
        _shutdown_armed = true;
        _shutdown_armed_ms = millis();
        _task->showAlert("Confirm again", 2000);
        return true;
      }
      if ((millis() - _shutdown_armed_ms) < 250) {
        // Ignore bounce / same-gesture double fire (keep 2-tap protect)
        return true;
      }
      _shutdown_init = true;  // need to wait for button to be released
      return true;
    }
#endif
    return false;
  }

#if UI_HAS_TOUCH
  bool handleTap(int16_t lx, int16_t ly) override {
    // L/R: driver fires on edge release / horiz swipe (hold=0). Center/title: short release hold.
    // Hibernate still needs a second center tap (2-tap confirm), not a longer hold.
    const uint16_t CENTER_HOLD_MS = 5;
    const bool long_enough = tap_touch.lastHoldMs() >= CENTER_HOLD_MS;

    // Title → name editor (treat like activate — needs deliberate hold)
    if (ly < UI_TITLE_H && lx < 92) {
      if (!long_enough) return false;
      _task->openNameEditor();
      return true;
    }

    // L/R always leave any page (including Hibernate) — never gate behind confirm.
    // Skip L/R steal when the tap is on the Aktion button (often near bottom center).
    const bool on_aktion = _aktion_hit && lx >= _aktion_x0 && lx <= _aktion_x1
        && ly >= _aktion_y0 && ly <= _aktion_y1;
    if (!on_aktion && ly >= UI_DOTS_Y + 2 && ly <= 58) {
      if (lx < 36) return handleInput(KEY_PREV);
      if (lx > 92) return handleInput(KEY_NEXT);
    }

    // Bordered Aktion control is the page-action tap target (same as KEY_ENTER).
    if (on_aktion && long_enough)
      return handleInput(KEY_ENTER);

#ifdef RAK_WISMESHTAP
    // TAP: no center-icon activate — only Aktion button (plus Home MSG strip below).
#ifndef UI_NO_HIBERNATE
    if (_page == HomePage::SHUTDOWN)
      return false;
#endif
#if ENV_INCLUDE_GPS == 1
    if (_page == HomePage::GPS) return false;
#endif
#ifdef BLE_PIN_CODE
    if (_page == HomePage::BLUETOOTH) return false;
#endif
    if (_page == HomePage::ADVERT) return false;
#if UI_HAS_TOUCH
    if (_page == HomePage::CHATS) return false;
#endif
#if UI_DISCOVER_SCREEN
    if (_page == HomePage::DISCOVERY) return false;
#endif
#endif

#ifndef UI_NO_HIBERNATE
    if (_page == HomePage::SHUTDOWN) {
      if (lx >= 52 && lx <= 76 && ly >= 16 && ly <= 52 && long_enough)
        return handleInput(KEY_ENTER);
      return false;
    }
#endif
    if (ly >= UI_DOTS_Y + 2 && ly <= 58) {
#ifndef RAK_WISMESHTAP
      bool icon_page = false;
#ifdef BLE_PIN_CODE
      if (_page == HomePage::BLUETOOTH) icon_page = true;
#endif
      if (_page == HomePage::ADVERT) icon_page = true;
#if ENV_INCLUDE_GPS == 1
      if (_page == HomePage::GPS) icon_page = true;
#endif
      const int clo = icon_page ? 40 : 52;
      const int chi = icon_page ? 88 : 76;
      const int yhi = icon_page ? 50 : 58;
      if (lx >= clo && lx <= chi && ly <= yhi && long_enough)
        return handleInput(KEY_ENTER);
#else
      // Home / Recent / Radio: keep narrow center activate (e.g. open chats).
      if (lx >= 52 && lx <= 76 && ly <= 50 && long_enough)
        return handleInput(KEY_ENTER);
#endif
    }
    return false; // dead zone / too-short center — ignore
  }
#endif
};

#if UI_HAS_TOUCH
class NameEditScreen : public TapUIScreen {
  UITask* _task;
  VirtualKeyboard _kb;
  bool _dirty;

public:
  NameEditScreen(UITask* task) : _task(task), _dirty(false) {}

  void open() {
    NodePrefs* prefs = _task->getNodePrefs();
    _kb.begin(prefs ? prefs->node_name : "", "Name (OK=save)");
    _dirty = false;
  }

  int render(DisplayDriver& display) override {
    _kb.draw(display);
    return 200;
  }

  bool handleInput(char c) override {
    VirtualKeyboard::Action act;
    char ch;
    if (!_kb.handleKey(c, act, ch)) return false;
    if (act == VirtualKeyboard::Enter) {
      NodePrefs* prefs = _task->getNodePrefs();
      if (prefs) {
        strncpy(prefs->node_name, _kb.text(), sizeof(prefs->node_name) - 1);
        prefs->node_name[sizeof(prefs->node_name) - 1] = 0;
        _task->getMesh()->savePrefs();
        _task->showAlert("Name saved", 800);
      }
      _task->gotoHomeScreen();
      return true;
    }
    if (act == VirtualKeyboard::Cancel) {
      _task->gotoHomeScreen();
      return true;
    }
    _dirty = true;
    return true;
  }

  bool handleTap(int16_t lx, int16_t ly) override {
    VirtualKeyboard::Action act;
    char ch;
    if (!_kb.handleTap(lx, ly, act, ch)) return false;
    if (act == VirtualKeyboard::Enter) {
      NodePrefs* prefs = _task->getNodePrefs();
      if (prefs) {
        strncpy(prefs->node_name, _kb.text(), sizeof(prefs->node_name) - 1);
        prefs->node_name[sizeof(prefs->node_name) - 1] = 0;
        _task->getMesh()->savePrefs();
        _task->showAlert("Name saved", 800);
      }
      _task->gotoHomeScreen();
      return true;
    }
    if (act == VirtualKeyboard::Cancel) {
      _task->gotoHomeScreen();
      return true;
    }
    _dirty = true;
    return true;
  }
};
#endif

#ifndef UI_MSG_PREVIEW_SIZE
  #define UI_MSG_PREVIEW_SIZE 78
#endif

class MsgPreviewScreen : public TapUIScreen {
  UITask* _task;
  mesh::RTCClock* _rtc;

  struct MsgEntry {
    uint32_t timestamp;
    char origin[62];
    char msg[UI_MSG_PREVIEW_SIZE];
  };
  #define MAX_UNREAD_MSGS   32
  int num_unread;
  int head = MAX_UNREAD_MSGS - 1; // index of latest unread message
  MsgEntry unread[MAX_UNREAD_MSGS];

public:
  MsgPreviewScreen(UITask* task, mesh::RTCClock* rtc) : _task(task), _rtc(rtc) { num_unread = 0; }

  void addPreview(uint8_t path_count, const char* from_name, const char* msg) {
    head = (head + 1) % MAX_UNREAD_MSGS;
    if (num_unread < MAX_UNREAD_MSGS) num_unread++;

    auto p = &unread[head];
    p->timestamp = _rtc->getCurrentTime();
    if (path_count == 0xFF) {
      snprintf(p->origin, sizeof(p->origin), "(D) %s:", from_name);
    } else {
      snprintf(p->origin, sizeof(p->origin), "(%d) %s:", (uint32_t) path_count, from_name);
    }
    StrHelper::strncpy(p->msg, msg, sizeof(p->msg));
  }

  int render(DisplayDriver& display) override {
    char tmp[16];
    display.setCursor(0, 0);
    display.setTextSize(1);
    display.setColor(UIColor::corp_blue);
    sprintf(tmp, "Unread: %d", num_unread);
    display.print(tmp);

    auto p = &unread[head];

    int secs = _rtc->getCurrentTime() - p->timestamp;
    if (secs < 60) {
      sprintf(tmp, "%ds", secs);
    } else if (secs < 60*60) {
      sprintf(tmp, "%dm", secs / 60);
    } else {
      sprintf(tmp, "%dh", secs / (60*60));
    }
    display.setCursor(display.width() - display.getTextWidth(tmp) - 2, 0);
    display.print(tmp);

    display.drawRect(0, 11, display.width(), 1);  // horiz line

    display.setCursor(0, 14);
    display.setColor(UIColor::secondary_txt);
    char filtered_origin[sizeof(p->origin) * 2];
    display.translateUTF8ToBlocks(filtered_origin, p->origin, sizeof(filtered_origin));
    display.print(filtered_origin);

    display.setCursor(0, 25);
    display.setColor(UIColor::primary_txt);
    char filtered_msg[sizeof(p->msg) * 2];
    display.translateUTF8ToBlocks(filtered_msg, p->msg, sizeof(filtered_msg));
    display.printWordWrap(filtered_msg, display.width());

    return display.isEink() ? 10000 : 1000; // 10 s for eink
  }

  bool handleInput(char c) override {
    if (c == KEY_UP) {
      if (num_unread > 1) {
        head = (head + 1) % MAX_UNREAD_MSGS;
      }
      return true;
    }
    if (c == KEY_DOWN) {
      if (num_unread > 1) {
        head = (head + MAX_UNREAD_MSGS - 1) % MAX_UNREAD_MSGS;
      }
      return true;
    }
    if (c == KEY_NEXT || c == KEY_RIGHT) {
      head = (head + MAX_UNREAD_MSGS - 1) % MAX_UNREAD_MSGS;
      num_unread--;
      if (num_unread == 0) {
        _task->gotoHomeScreen();
      }
      return true;
    }
    if (c == KEY_ENTER) {
      num_unread = 0;  // clear unread queue
      _task->gotoHomeScreen();
      return true;
    }
    return false;
  }

#if UI_HAS_TOUCH
  bool handleTap(int16_t lx, int16_t ly) override {
    (void)lx; (void)ly;
    // Tap opens chats list (history kept in ChatStore); button NEXT still cycles.
    _task->openChatsList();
    return true;
  }
#endif
};

void UITask::begin(DisplayDriver* display, SensorManager* sensors, NodePrefs* node_prefs, MultiSerialInterface* serial,
                   BaseChatMesh* mesh, uint32_t ble_pin, const char* ver, const char* build_date)
{
  _display = display;
  _sensors = sensors;
  _interfaceManager = serial;
  the_mesh = mesh;
  _ble_pin = ble_pin;

#if defined(PIN_USER_BTN)
  user_btn.begin();
#endif
#if defined(PIN_USER_BTN_ANA)
  analog_btn.begin();
#endif
#if defined(BACKLIGHT_BTN)
  backlight_btn.begin();
#endif

  _node_prefs = node_prefs;
  _auto_off = millis() + _node_prefs->ui_auto_off_delay * 1000;
  _backlight_off = millis() + _node_prefs->ui_backlight_delay * 1000;

  if (_display != NULL) {
    _display->turnOn(_node_prefs->ui_max_partial);
  }

#ifdef PIN_BUZZER
  buzzer.begin();
  buzzer.quiet(_node_prefs->buzzer_quiet);
  buzzer.startup();
#endif

#ifdef PIN_VIBRATION
  vibration.begin();
#endif

  ui_started_at = millis();
  _alert_expiry = 0;

  splash = new SplashScreen(this, ver, build_date);
  home = new HomeScreen(this, &rtc_clock, sensors, node_prefs);
  msg_preview = new MsgPreviewScreen(this, &rtc_clock);
#if UI_HAS_TOUCH
  name_edit = new NameEditScreen(this);
  chats_list = new ChatsListScreen(this);
  chat_thread = new ChatThreadScreen(this);
  chat_compose = new ChatComposeScreen(this);
  // FT6336U: lock to one bus; rate-limited poll (no INT — SoftDevice/NFC pin).
  if (!tap_touch.begin(SCREEN_TOUCH_INT, FT6336_I2C_ADDR)) {
    showAlert("Touch not found", 1500);
  }
#else
  name_edit = NULL;
#endif
  setCurrScreen(splash);
}

void UITask::openNameEditor() {
#if UI_HAS_TOUCH
  if (name_edit) {
    ((NameEditScreen*)name_edit)->open();
    setCurrScreen(name_edit);
    _next_refresh = 0;
  }
#endif
}

#if UI_HAS_TOUCH
void UITask::openChatsList() {
  if (chats_list) {
    ((ChatsListScreen*)chats_list)->open();
    setCurrScreen(chats_list);
    _next_refresh = 0;
  }
}

void UITask::openChatThread(uint8_t kind, const uint8_t* pubkey8, uint8_t channel_idx, const char* name) {
  if (chat_thread) {
    ((ChatThreadScreen*)chat_thread)->open(kind, pubkey8, channel_idx, name);
    setCurrScreen(chat_thread);
    _next_refresh = 0;
  }
}

void UITask::openChatCompose() {
  if (!chat_compose || !chat_thread) return;
  auto* thr = (ChatThreadScreen*)chat_thread;
  ((ChatComposeScreen*)chat_compose)->open(thr->name());
  setCurrScreen(chat_compose);
  _next_refresh = 0;
}

void UITask::openChatThreadFromCompose() {
  if (chat_thread) {
    setCurrScreen(chat_thread);
    _next_refresh = 0;
  }
}

bool UITask::sendChatText(const char* text) {
  if (!text || !text[0] || !the_mesh || !chat_thread || !_node_prefs) return false;
  auto* thr = (ChatThreadScreen*)chat_thread;
  uint32_t ts = rtc_clock.getCurrentTime();

  if (thr->kind() == CHAT_KIND_DM) {
    ContactInfo* c = the_mesh->lookupContactByPubKey(thr->pubkey(), 8);
    if (!c) {
      showAlert("Unknown contact", 1200);
      return false;
    }
    uint32_t expected_ack = 0, est_timeout = 0;
    int r = the_mesh->sendMessage(*c, ts, 0, text, expected_ack, est_timeout);
    if (r == MSG_SEND_FAILED) return false;
    _chat.addDm(c->id.pub_key, c->name, text, ts, true);
    notify(UIEventType::ack);
    return true;
  }

  ChannelDetails ch;
  if (!the_mesh->getChannel(thr->channelIdx(), ch) || ch.name[0] == 0) {
    showAlert("Unknown channel", 1200);
    return false;
  }
  int text_len = (int)strlen(text);
  if (!the_mesh->sendGroupMessage(ts, ch.channel, _node_prefs->node_name, text, text_len)) {
    return false;
  }
  _chat.addChannel(thr->channelIdx(), ch.name, text, ts, true);
  notify(UIEventType::ack);
  return true;
}
#endif

void UITask::showAlert(const char* text, int duration_millis) {
  strcpy(_alert, text);
  _alert_expiry = millis() + duration_millis;
}

void UITask::notify(UIEventType t) {
#if defined(PIN_BUZZER)
switch(t){
  case UIEventType::contactMessage:
    // contact message tone
    buzzer.play("MsgRcv3:d=4,o=6,b=200:32e,32g,32b,16c7");
    break;
  case UIEventType::channelMessage:
    buzzer.play("kerplop:d=16,o=6,b=120:32g#,32c#");
    break;
  case UIEventType::ack:
    buzzer.play("ack:d=32,o=8,b=120:c");
    break;
  case UIEventType::roomMessage:
  case UIEventType::newContactMessage:
  case UIEventType::none:
  default:
    break;
}
#endif

#ifdef PIN_VIBRATION
  // Trigger vibration for all UI events except none
  if (t != UIEventType::none) {
    vibration.trigger();
  }
#endif
}

void UITask::onMessageRecv(mesh::Packet *pkt, const ContactInfo &from, uint8_t txt_type, uint32_t sender_timestamp, const char* text) {
  // we only want to show text messages on display, not cli data
  if (!(txt_type == TXT_TYPE_PLAIN || txt_type == TXT_TYPE_SIGNED_PLAIN)) return;

#if UI_HAS_TOUCH
  _chat.addDm(from.id.pub_key, from.name, text, sender_timestamp ? sender_timestamp : rtc_clock.getCurrentTime(), false);
  // Stay in thread/compose if already viewing chats
  bool in_chat_ui = (curr == chats_list || curr == chat_thread || curr == chat_compose);
#else
  bool in_chat_ui = false;
#endif

  uint8_t path_count = pkt->isRouteFlood() ? pkt->getPathHashCount() : 0xFF;
  ((MsgPreviewScreen *) msg_preview)->addPreview(path_count, from.name, text);
  if (!in_chat_ui) {
    setCurrScreen(msg_preview);
  } else {
    _next_refresh = 0;
  }

  if (_display != NULL) {
    if (!_display->isOn() && !hasConnection()) {
      _display->turnOn(_node_prefs->ui_max_partial);
    }
    if (_display->isOn()) {
      _auto_off = millis() + _node_prefs->ui_auto_off_delay * 1000;  // extend the auto-off timer
      _next_refresh = 100;  // trigger refresh
      if (_node_prefs->ui_backlight_on_msgs) {
        _backlight_off = millis() + _node_prefs->ui_backlight_delay * 1000;
      }
    }
  }

  if (!hasConnection()) {
    notify(UIEventType::contactMessage);
  }
}

void UITask::onChannelMessageRecv(mesh::Packet *pkt, ChannelDetails& channel_details, const char* text) {
#if UI_HAS_TOUCH
  {
    int cidx = the_mesh ? the_mesh->findChannelIdx(channel_details.channel) : -1;
    if (cidx < 0) cidx = 0;
    _chat.addChannel((uint8_t)cidx, channel_details.name, text, rtc_clock.getCurrentTime(), false);
  }
  bool in_chat_ui = (curr == chats_list || curr == chat_thread || curr == chat_compose);
#else
  bool in_chat_ui = false;
#endif

  uint8_t path_count = pkt->isRouteFlood() ? pkt->getPathHashCount() : 0xFF;
  ((MsgPreviewScreen *) msg_preview)->addPreview(path_count, channel_details.name, text);
  if (!in_chat_ui) {
    setCurrScreen(msg_preview);
  } else {
    _next_refresh = 0;
  }

  if (_display != NULL) {
    if (!_display->isOn() && !hasConnection()) {
      _display->turnOn(_node_prefs->ui_max_partial);
    }
    if (_display->isOn()) {
    _auto_off = millis() + _node_prefs->ui_auto_off_delay * 1000;  // extend the auto-off timer
    _next_refresh = 100;  // trigger refresh
    }
  }

  if (!hasConnection()) {
    notify(UIEventType::channelMessage);
  }
}

void UITask::onQueueSizeChanged(int msgcount) {
  _msgcount = msgcount;
  if (msgcount == 0) {
#if UI_HAS_TOUCH
    // Companion app drained offline queue — don't yank on-device chat UI
    if (curr == chats_list || curr == chat_thread || curr == chat_compose || curr == name_edit) {
      return;
    }
#endif
    gotoHomeScreen();
  }
}

void UITask::onDiscoveredContact(ContactInfo &contact, bool is_new, uint8_t path_len, const uint8_t* path) {
  if (!hasConnection()) {
    notify(UIEventType::newContactMessage);
  }

  ((HomeScreen *) home)->addToRecents(contact);
}

void UITask::onControlDataRecv(const mesh::Packet* packet) {
#if UI_DISCOVER_SCREEN
  if (packet->payload_len >= 14 && (packet->payload[0] & 0xF0) == CTL_TYPE_NODE_DISCOVER_RESP) {
    ((HomeScreen *) home)->handleDiscoverResponse(packet);
  }
#endif
}

void UITask::userLedHandler() {
#ifdef PIN_STATUS_LED
  int cur_time = millis();
  if (cur_time > next_led_change) {
    if (led_state == 0) {
      led_state = 1;
      if (_msgcount > 0) {
        last_led_increment = LED_ON_MSG_MILLIS;
      } else {
        last_led_increment = LED_ON_MILLIS;
      }
      next_led_change = cur_time + last_led_increment;
    } else {
      led_state = 0;
      next_led_change = cur_time + LED_CYCLE_MILLIS - last_led_increment;
    }
    digitalWrite(PIN_STATUS_LED, led_state == LED_STATE_ON);
  }
#endif
}

void UITask::setCurrScreen(TapUIScreen* c) {
  curr = c;
  _next_refresh = 100;
}

/*
  hardware-agnostic pre-shutdown activity should be done here
*/
void UITask::shutdown(bool restart){

  #ifdef PIN_BUZZER
  /* note: we have a choice here -
     we can do a blocking buzzer.loop() with non-deterministic consequences
     or we can set a flag and delay the shutdown for a couple of seconds
     while a non-blocking buzzer.loop() plays out in UITask::loop()
  */
  buzzer.shutdown();
  uint32_t buzzer_timer = millis(); // fail-safe shutdown
  while (buzzer.isPlaying() && (millis() - 2500) < buzzer_timer)
    buzzer.loop();

  #endif // PIN_BUZZER

  if (restart) {
    _board->reboot();
  } else {
    if (_display != NULL && _display->isEink()) {
      _display->turnOff(true);
#ifdef RAK_WISMESHTAP
    } else if (_display != NULL) {
      _display->turnOff(true);
#endif
    }
    // Power off board including radio, display, GPS and components
    _board->powerOff();
  }
}

bool UITask::isButtonPressed() const {
#ifdef PIN_USER_BTN
  return user_btn.isPressed();
#else
  return false;
#endif
}

void UITask::loop() {
  char c = 0;
#if UI_HAS_JOYSTICK
  int ev = user_btn.check();
  if (_locked) ev = handleLocked(ev, KEY_ENTER);
  if (ev == BUTTON_EVENT_CLICK) {
    c = checkDisplayOn(KEY_ENTER);
  } else if (ev == BUTTON_EVENT_LONG_PRESS) {
    c = handleLongPress(KEY_ENTER);  // REVISIT: could be mapped to different key code
  }
  ev = joystick_left.check();
  if (_locked) ev = handleLocked(ev, KEY_LEFT);
  if (ev == BUTTON_EVENT_CLICK) {
    c = checkDisplayOn(KEY_LEFT);
  } else if (ev == BUTTON_EVENT_LONG_PRESS) {
    c = handleLongPress(KEY_LEFT);
  }
  ev = joystick_right.check();
  if (_locked) ev = handleLocked(ev, KEY_RIGHT);
  if (ev == BUTTON_EVENT_CLICK) {
    c = checkDisplayOn(KEY_RIGHT);
  } else if (ev == BUTTON_EVENT_LONG_PRESS) {
    c = handleLongPress(KEY_RIGHT);
  }
  ev = back_btn.check();
  if (_locked && ev != BUTTON_EVENT_NONE
      && ev != BUTTON_EVENT_TRIPLE_CLICK) {   // buzzer toggle still works while locked
    checkDisplayOn(0);
    if (ev == BUTTON_EVENT_DOUBLE_CLICK) {   // unlock needs a joystick press within 3 sec
      _unlock_until = millis() + 3000;
      showAlert("Now press joystick", 3000);
    } else {
      showAlert("Locked: Menu x2", 1200);
    }
  } else if (ev == BUTTON_EVENT_DOUBLE_CLICK) {
    lockButtons(true);
  } else if (ev == BUTTON_EVENT_TRIPLE_CLICK) {
    c = handleTripleClick(KEY_SELECT);
  }
#elif defined(PIN_USER_BTN)
  int ev = user_btn.check();
  #ifdef UI_HAS_NAV_INPUT
  if (ev == BUTTON_EVENT_CLICK) {
    c = checkDisplayOn(KEY_ENTER);
  } else if (ev == BUTTON_EVENT_LONG_PRESS) {
    display.turnOff(true);
  } else if (ev == BUTTON_EVENT_DOUBLE_CLICK) {
    c = handleDoubleClick(KEY_SELECT);
  } else if (ev == BUTTON_EVENT_TRIPLE_CLICK) {
    c = handleTripleClick(KEY_SELECT);
  }
  #else
  if (ev == BUTTON_EVENT_CLICK) {
#if defined(RAK_WISMESHTAP) && defined(UI_HAS_TOUCH) && UI_HAS_TOUCH
    // Chats list: one press opens the highlighted chat. Elsewhere it stays next page.
    if (curr == chats_list) {
      c = checkDisplayOn(KEY_ENTER);
    } else
#endif
    {
      c = checkDisplayOn(KEY_NEXT);
    }
  } else if (ev == BUTTON_EVENT_LONG_PRESS) {
#ifdef RAK_WISMESHTAP
    // First 8 s: keep CLI/rescue. Later: long-press hibernates from any page.
    // Short click stays KEY_NEXT and must not shut down.
    if (millis() - ui_started_at < 8000) {
      c = handleLongPress(KEY_ENTER);
    } else {
      shutdown(false);
      c = 0;
    }
#else
    c = handleLongPress(KEY_ENTER);
#endif
  } else if (ev == BUTTON_EVENT_DOUBLE_CLICK) {
#if defined(RAK_WISMESHTAP) && defined(UI_HAS_TOUCH) && UI_HAS_TOUCH
    // Chats list: double press moves the highlight to the next chat.
    if (curr == chats_list) {
      c = handleDoubleClick(KEY_NEXT);
    } else
#endif
    {
      c = handleDoubleClick(KEY_PREV);
    }
  } else if (ev == BUTTON_EVENT_TRIPLE_CLICK) {
    c = handleTripleClick(KEY_SELECT);
  }
  #endif  
#endif
#if defined(UI_HAS_ROTARY_INPUT)
  RotaryInputEvent rotaryEv = rotary_input.poll();
  if (c == 0 && _display != NULL) {
    if (rotaryEv == RotaryInputEvent::Next) {
      c = checkDisplayOn(KEY_NEXT);
    } else if (rotaryEv == RotaryInputEvent::Prev) {
      c = checkDisplayOn(KEY_PREV);
    }
  }
#endif
#if defined(PIN_USER_BTN_ANA)
  if (abs(millis() - _analogue_pin_read_millis) > 10) {
    int ev = analog_btn.check();
    if (ev == BUTTON_EVENT_CLICK) {
      c = checkDisplayOn(KEY_NEXT);
    } else if (ev == BUTTON_EVENT_LONG_PRESS) {
      c = handleLongPress(KEY_ENTER);
    } else if (ev == BUTTON_EVENT_DOUBLE_CLICK) {
      c = handleDoubleClick(KEY_PREV);
    } else if (ev == BUTTON_EVENT_TRIPLE_CLICK) {
      c = handleTripleClick(KEY_SELECT);
    }
    _analogue_pin_read_millis = millis();
  }
#endif
#if UI_HAS_TOUCH
  // Always poll (retryIfNeeded inside). Do not gate on isReady — begin can race the rail.
  if (c == 0 && _display != NULL) {
    int16_t lx, ly;
#ifdef RAK_WISMESHTAP
    // Chat list/thread/keyboard (and name edit) use native 320×240 pixels.
    const bool native_ui = (curr == chats_list || curr == chat_thread ||
                            curr == chat_compose || curr == name_edit);
    const bool tapped = native_ui ? tap_touch.pollPhysical(lx, ly)
                                  : tap_touch.pollLogical(lx, ly);
#else
    const bool tapped = tap_touch.pollLogical(lx, ly);
#endif
    if (tapped) {
      if (!_display->isOn()) {
        _display->turnOn(_node_prefs->ui_max_partial);
        _next_refresh = 0;
      }
      _auto_off = millis() + _node_prefs->ui_auto_off_delay * 1000;
      // Vertical drag → scroll lists (never page nav). Keyboard screens keep KEY_UP/DOWN.
      int8_t scroll = tap_touch.consumeScrollDir();
      if (scroll != 0) {
        const bool keyboard = (curr == chat_compose || curr == name_edit);
        if (!keyboard && curr && curr->handleInput(scroll < 0 ? KEY_UP : KEY_DOWN)) {
          _next_refresh = 0;
        }
      } else if (curr && curr->handleTap(lx, ly)) {
        _next_refresh = 0;
      }
    }
  }
#endif
#if defined(DISP_BACKLIGHT) || defined(EXP_PIN_BACKLIGHT)
#if defined(BACKLIGHT_BTN)
  if (millis() > next_backlight_btn_check) {
    if (backlight_btn.isPressed()) {
      if (!_display->isOn()) {
        _display->turnOn(_node_prefs->ui_max_partial);
        _next_refresh = 0;
      }
      _auto_off = millis() + _node_prefs->ui_auto_off_delay * 1000;   // extend auto-off timer
      _backlight_off = millis() + _node_prefs->ui_backlight_delay * 1000; // extend auto_off for backlight
    }
    next_backlight_btn_check = millis() + 100;
  }
  int bev = backlight_btn.check();
  if (bev == BUTTON_EVENT_DOUBLE_CLICK) {
    _display->forceFullRefresh();
  } else if (bev == BUTTON_EVENT_TRIPLE_CLICK) {
    _display->turnOff(true);
    _backlight_off = 0;
  }
#endif

  bool backlight_state;
  if (_node_prefs->ui_backlight_delay == -1) {
    backlight_state = true;
  } else if (_node_prefs->ui_backlight_delay < -1) {
    backlight_state = false;
  } else if (_node_prefs->ui_backlight_delay == 0) {
    backlight_state = false;
    #ifdef BACKLIGHT_BTN
      backlight_state = backlight_btn.isPressed();
    #endif
  } else {
    backlight_state = (millis() < _backlight_off);
  }

#if defined(DISP_BACKLIGHT)
  digitalWrite(DISP_BACKLIGHT, backlight_state);
#elif defined(EXP_PIN_BACKLIGHT)
  expander.digitalWrite(EXP_PIN_BACKLIGHT, backlight_state);
#endif
#endif

  if (c != 0 && curr) {
    curr->handleInput(c);
    _auto_off = millis() + _node_prefs->ui_auto_off_delay * 1000;   // extend auto-off timer
    _next_refresh = 100;  // trigger refresh
  }

  userLedHandler();

#ifdef PIN_BUZZER
  if (buzzer.isQuiet() != (bool)_node_prefs->buzzer_quiet) buzzer.quiet(_node_prefs->buzzer_quiet);
  if (buzzer.isPlaying())  buzzer.loop();
#endif

  if (curr) curr->poll();

  if (_display != NULL && _display->isOn()) {
    if (millis() >= _next_refresh && curr) {
#if defined(RAK_WISMESHTAP) && defined(UI_HAS_TOUCH) && UI_HAS_TOUCH
      const bool native_ui = (curr == chats_list || curr == chat_thread ||
                              curr == chat_compose || curr == name_edit);
      tapDisp(_display)->setNativePixels(native_ui);
#endif
      _display->startFrame();
      int delay_millis = curr->render(*_display);
      if (millis() < _alert_expiry) {  // render alert popup
        _display->setTextSize(1);
        int y = _display->height() / 3;
        int p = _display->height() / 32;
        _display->setColor(UIColor::popup_bkg);
        _display->fillRect(p, y, _display->width() - p*2, y);
        _display->setColor(UIColor::popup_txt);  // draw box border
        _display->drawRect(p, y, _display->width() - p*2, y);
        _display->drawTextCentered(_display->width() / 2, y + p*3, _alert);
        _next_refresh = _alert_expiry;   // will need refresh when alert is dismissed
      } else {
        _next_refresh = millis() + delay_millis;
      }
      _display->endFrame();
#ifdef RAK_WISMESHTAP
      tapDisp(_display)->setNativePixels(false);
#endif
#ifdef RAK_WISMESHTAP
      if (curr == home) {
        ((HomeScreen*)home)->scheduleNextChargeBreath();
      }
#endif
    }
#ifdef RAK_WISMESHTAP
    // Home while charging: animate battery fill without re-flushing clock/date/dots.
    else if (curr == home && ((HomeScreen*)home)->chargeBreathDue()) {
      ((HomeScreen*)home)->pulseChargeBreath(*_display);
      ((HomeScreen*)home)->scheduleNextChargeBreath();
    }
#endif
    if (_node_prefs->ui_auto_off_delay > 0) {
#ifdef KEEP_DISPLAY_ON_USB
      // Opt-in: refresh the auto-off deadline while externally powered, so the
      // timer counts from the moment external power is removed. Off by default
      // because OLED panels burn in quickly; only enable for LCD targets or
      // where the display is replaceable.
      if (board.isExternalPowered()) {
        _auto_off = millis() + _node_prefs->ui_auto_off_delay * 1000;
      }
#endif
      if (millis() > _auto_off) {
        if (_node_prefs->ui_auto_off_blank &&
              !(_node_prefs->ui_auto_off_keep_msgs 
                          && curr == msg_preview)) { 
            // don't blank if messages are waiting
            _display->turnOff(true);
        } else {
          _display->turnOff();
        }
      }
    }
  }

#ifdef PIN_VIBRATION
  vibration.loop();
#endif

#ifdef AUTO_SHUTDOWN_MILLIVOLTS
  if (millis() > next_batt_chck) {
    uint16_t milliVolts = getBattMilliVolts();
    if (milliVolts > 0 && milliVolts < AUTO_SHUTDOWN_MILLIVOLTS) {
      if(!board.isExternalPowered()) {
        if (_display != NULL) {
#ifdef RAK_WISMESHTAP
          tapDisp(_display)->setNativePixels(false);
#endif
          _display->startFrame();
          _display->setTextSize(2);
          _display->setColor(UIColor::warning_txt);
          _display->drawTextCentered(_display->width() / 2, 20, "Low Battery.");
          _display->drawTextCentered(_display->width() / 2, 40, "Shutting Down!");
          _display->endFrame();
          if (_display->isEink() == false) { delay(3000); }
        }
        shutdown();
      }
    }
    next_batt_chck = millis() + 8000;
  }
#endif
}

char UITask::checkDisplayOn(char c) {
  if (_display != NULL) {
    if (!_display->isOn()) {
      _display->turnOn(_node_prefs->ui_max_partial);   // turn display on and consume event
      c = 0;
    }
    _auto_off = millis() + _node_prefs->ui_auto_off_delay * 1000;   // extend auto-off timer
    if (_node_prefs->ui_backlight_on_keys) {
      _backlight_off = millis() + _node_prefs->ui_backlight_delay * 1000;
    }
    _next_refresh = 0;  // trigger refresh
  }
  return c;
}

char UITask::handleLongPress(char c) {
  if (millis() - ui_started_at < 8000) {   // long press in first 8 seconds since startup -> CLI/rescue
    the_mesh->enterCLIRescue();
    c = 0;   // consume event
  }
  return c;
}

char UITask::handleDoubleClick(char c) {
  MESH_DEBUG_PRINTLN("UITask: double-click triggered");
  checkDisplayOn(c);
  return c;
}

char UITask::handleTripleClick(char c) {
  MESH_DEBUG_PRINTLN("UITask: triple click triggered");
  checkDisplayOn(c);
  toggleBuzzer();
  c = 0;
  return c;
}

#if UI_HAS_JOYSTICK
// buttons locked: ignore the joystick, except a press just after Menu double-click (unlock)
int UITask::handleLocked(int ev, char key) {
  if (ev == BUTTON_EVENT_NONE) return ev;
  if (ev == BUTTON_EVENT_LONG_PRESS && millis() - ui_started_at < 8000) return ev;  // keep CLI/rescue

  if (_display != NULL && _display->isOn()) {   // if screen is off, leave it off
    if (key == KEY_ENTER && ev == BUTTON_EVENT_CLICK && millis() < _unlock_until) {
      lockButtons(false);
    } else {
      checkDisplayOn(0);
      showAlert("Locked: Menu x2", 1200);
    }
  }
  return BUTTON_EVENT_NONE;
}

void UITask::lockButtons(bool lock) {
  _locked = lock;
  _unlock_until = 0;
  checkDisplayOn(0);
  showAlert(lock ? "Keys locked" : "Unlocked", 800);
}
#endif

bool UITask::getGPSState() {
  if (_sensors != NULL) {
    int num = _sensors->getNumSettings();
    for (int i = 0; i < num; i++) {
      if (strcmp(_sensors->getSettingName(i), "gps") == 0) {
        return !strcmp(_sensors->getSettingValue(i), "1");
      }
    }
  }
  return false;
}

void UITask::toggleGPS() {
    if (_sensors != NULL) {
    // toggle GPS on/off
    int num = _sensors->getNumSettings();
    for (int i = 0; i < num; i++) {
      if (strcmp(_sensors->getSettingName(i), "gps") == 0) {
        if (strcmp(_sensors->getSettingValue(i), "1") == 0) {
          _node_prefs->getGpsPrefs()->setGpsEnabled(*_sensors, false);
          notify(UIEventType::ack);
        } else {
          _node_prefs->getGpsPrefs()->setGpsEnabled(*_sensors, true);
          notify(UIEventType::ack);
        }
#ifdef RAK_WISMESHTAP
        // GPS soft-off must never drop 3V3_S (TFT + FT6336 share WB_IO2).
        // Re-assert rail + backlight after every toggle so a bad power path cannot hard-lock.
#ifdef PIN_3V3_EN
        pinMode(PIN_3V3_EN, OUTPUT);
        digitalWrite(PIN_3V3_EN, HIGH);
#endif
#if PIN_TFT_LEDA_CTL != -1
        pinMode(PIN_TFT_LEDA_CTL, OUTPUT);
#ifdef PIN_TFT_LEDA_CTL_ACTIVE
        digitalWrite(PIN_TFT_LEDA_CTL, PIN_TFT_LEDA_CTL_ACTIVE);
#else
        digitalWrite(PIN_TFT_LEDA_CTL, HIGH);
#endif
#endif
        if (_display != NULL) {
          _display->turnOn();
        }
#endif
        the_mesh->savePrefs();
        showAlert(_node_prefs->getGpsPrefs()->isGpsEnabled() ? "GPS: Enabled" : "GPS: Disabled", 800);
        _next_refresh = 0;
        break;
      }
    }
  }
}

void UITask::triggerGPS() {
  LocationProvider* location = _sensors != NULL ? _sensors->getLocationProvider() : NULL;
  if (location != NULL && !(location->hasHardwareEnableState() && !location->isHardwareEnabled())
      && location->startOnce()) {
    notify(UIEventType::ack);
  }
  _next_refresh = 0;
}

void UITask::toggleBuzzer() {
    // Toggle buzzer quiet mode
  #ifdef PIN_BUZZER
    if (buzzer.isQuiet()) {
      buzzer.quiet(false);
      notify(UIEventType::ack);
    } else {
      buzzer.quiet(true);
    }
    _node_prefs->buzzer_quiet = buzzer.isQuiet();
    the_mesh->savePrefs();
    showAlert(buzzer.isQuiet() ? "Buzzer: OFF" : "Buzzer: ON", 800);
    _next_refresh = 0;  // trigger refresh
  #endif
}
