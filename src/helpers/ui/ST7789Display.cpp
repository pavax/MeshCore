#ifdef ST7789

#ifdef RAK_WISMESHTAP

#include "ST7789Display.h"
#include <math.h>
#include <string.h>

#ifndef X_OFFSET
#define X_OFFSET 0  // No offset needed for landscape
#endif

#ifndef Y_OFFSET
#define Y_OFFSET 1  // Vertical offset to prevent top row cutoff
#endif

#ifdef HELTEC_VISION_MASTER_T190
  #define SCALE_X  2.5f        // 320 / 128
  #define SCALE_Y  2.65625f    // 170 / 64
#else
  #define SCALE_X  1.875f      // 240 / 128
  #define SCALE_Y  2.109375f   // 135 / 64
#endif

#ifdef DISPLAY_SCALE_X
  #define SCALE_X DISPLAY_SCALE_X
#endif

#ifdef DISPLAY_SCALE_Y
  #define SCALE_Y DISPLAY_SCALE_Y
#endif

float ST7789Display::scaleX() const { return _native ? 1.f : (float)SCALE_X; }
float ST7789Display::scaleY() const { return _native ? 1.f : (float)SCALE_Y; }
int ST7789Display::mapX(int x) const { return (int)(x * scaleX() + X_OFFSET); }
int ST7789Display::mapY(int y) const { return (int)(y * scaleY() + Y_OFFSET); }
int ST7789Display::mapW(int w) const { return _native ? w : (int)(w * SCALE_X); }
int ST7789Display::mapH(int h) const { return _native ? h : (int)(h * SCALE_Y); }

void ST7789Display::setNativePixels(bool enabled) {
  _native = enabled;
#ifdef RAK_WISMESHTAP
  setLogicalSize(enabled ? 320 : 128, enabled ? 240 : 64);
#else
  if (enabled) setLogicalSize(display.getWidth(), display.getHeight());
  else setLogicalSize(128, 64);
#endif
}

// Color scheme
ColorVal UIColor::window_bkg = OLEDDISPLAY_COLOR::BLACK;
ColorVal UIColor::title_bkg = OLEDDISPLAY_COLOR::BLACK;
ColorVal UIColor::title_txt = OLEDDISPLAY_COLOR::WHITE;
ColorVal UIColor::primary_txt = OLEDDISPLAY_COLOR::WHITE;
#ifdef RAK_WISMESHTAP
// Real RGB565 for status chrome contrast (OLED enum WHITE/BLACK alone was unreadable).
ColorVal UIColor::secondary_txt = 0xAD55;   // light gray — off-state icons still visible
ColorVal UIColor::warning_txt = 0xFE60;     // amber — BT connected
ColorVal UIColor::corp_blue = 0x5D7F;       // sky blue — accent icons
#else
ColorVal UIColor::secondary_txt = OLEDDISPLAY_COLOR::WHITE;
ColorVal UIColor::warning_txt = OLEDDISPLAY_COLOR::WHITE;
ColorVal UIColor::corp_blue = OLEDDISPLAY_COLOR::WHITE;
#endif
ColorVal UIColor::popup_bkg = OLEDDISPLAY_COLOR::BLACK;
ColorVal UIColor::popup_txt = OLEDDISPLAY_COLOR::WHITE;

#ifdef RAK_WISMESHTAP
void ST7789Display::assertBacklightOn() {
#if PIN_TFT_LEDA_CTL != -1
  pinMode(PIN_TFT_LEDA_CTL, OUTPUT);
  #ifdef PIN_TFT_LEDA_CTL_ACTIVE
  digitalWrite(PIN_TFT_LEDA_CTL, PIN_TFT_LEDA_CTL_ACTIVE);
  #else
  digitalWrite(PIN_TFT_LEDA_CTL, HIGH);
  #endif
#endif
#ifdef PIN_3V3_EN
  pinMode(PIN_3V3_EN, OUTPUT);
  digitalWrite(PIN_3V3_EN, HIGH);
#endif
}
#endif

bool ST7789Display::begin() {
  if(!_isOn) {
#ifdef RAK_WISMESHTAP
    // Ensure SPI1 uses WisBlock IO SPI pins before ST7789 init (LoRa uses SPI0).
    SPI1.setPins(PIN_SPI1_MISO, PIN_SPI1_SCK, PIN_SPI1_MOSI);
#ifdef PIN_3V3_EN
    pinMode(PIN_3V3_EN, OUTPUT);
    digitalWrite(PIN_3V3_EN, HIGH);
    delay(20);
#endif
#endif
#if PIN_TFT_VDD_CTL != -1
    pinMode(PIN_TFT_VDD_CTL, OUTPUT);
    digitalWrite(PIN_TFT_VDD_CTL, LOW);
#endif
#if PIN_TFT_LEDA_CTL != -1
    pinMode(PIN_TFT_LEDA_CTL, OUTPUT);
  #ifdef PIN_TFT_LEDA_CTL_ACTIVE
    digitalWrite(PIN_TFT_LEDA_CTL, PIN_TFT_LEDA_CTL_ACTIVE);
  #else
    digitalWrite(PIN_TFT_LEDA_CTL, LOW);
  #endif
#endif
#if PIN_TFT_RST != -1
    digitalWrite(PIN_TFT_RST, HIGH);
#endif

    display.init();
    display.landscapeScreen();
    #ifdef DISPLAY_FLIP_VERTICALLY
    display.flipScreenVertically();
    #endif
    display.displayOn();
    // Wipe full GRAM so unused borders are not leftover noise
    display.clear();
    display.display();
    setCursor(0,0);
#ifdef RAK_WISMESHTAP
    assertBacklightOn();
#endif

    _isOn = true;
  }
  return true;
}

void ST7789Display::turnOn() {
  if (!_isOn) {
    // Restore power to the display but keep backlight off
#if PIN_TFT_VDD_CTL != -1
    digitalWrite(PIN_TFT_VDD_CTL, LOW);
#endif
#if PIN_TFT_RST != -1
    digitalWrite(PIN_TFT_RST, HIGH);
#endif
#ifdef RAK_WISMESHTAP
#ifdef PIN_3V3_EN
    pinMode(PIN_3V3_EN, OUTPUT);
    digitalWrite(PIN_3V3_EN, HIGH);
#endif
    SPI1.setPins(PIN_SPI1_MISO, PIN_SPI1_SCK, PIN_SPI1_MOSI);
#endif
    
    // Re-initialize the display
    display.init();
    display.displayOn();
    #ifdef DISPLAY_FLIP_VERTICALLY
    display.flipScreenVertically();
    #endif
    delay(20);

    // Now turn on the backlight
#if PIN_TFT_LEDA_CTL != -1
  #ifdef PIN_TFT_LEDA_CTL_ACTIVE
    digitalWrite(PIN_TFT_LEDA_CTL, PIN_TFT_LEDA_CTL_ACTIVE);
  #else
    digitalWrite(PIN_TFT_LEDA_CTL, LOW);
  #endif
#endif
#ifdef RAK_WISMESHTAP
    assertBacklightOn();
#endif
    _isOn = true;
  }
#ifdef RAK_WISMESHTAP
  else {
    // Already on — still re-assert rail + backlight (auto-off / prefs must not leave TFT dark).
    assertBacklightOn();
  }
#endif
}

void ST7789Display::turnOff() {
#ifdef RAK_WISMESHTAP
  // Soft off: black frame + backlight off. Keep PIN_3V3_EN (WB_IO2) HIGH so the
  // FT6336 / shared rail stay up for touch-wake and GPS soft-off safety.
  // Hibernate hard-kills the rail later in RAK4631Board::shutdownPeripherals().
  display.clear();
  display.display();
#if PIN_TFT_LEDA_CTL != -1
  pinMode(PIN_TFT_LEDA_CTL, OUTPUT);
#ifdef PIN_TFT_LEDA_CTL_ACTIVE
  digitalWrite(PIN_TFT_LEDA_CTL, !PIN_TFT_LEDA_CTL_ACTIVE);
#else
  digitalWrite(PIN_TFT_LEDA_CTL, LOW);
#endif
#endif
  _isOn = false;
  return;
#endif
#if PIN_TFT_VDD_CTL != -1
  digitalWrite(PIN_TFT_VDD_CTL, HIGH);
#endif
#if PIN_TFT_LEDA_CTL != -1
#ifdef PIN_TFT_LEDA_CTL_ACTIVE
  digitalWrite(PIN_TFT_LEDA_CTL, !PIN_TFT_LEDA_CTL_ACTIVE);
#else
  digitalWrite(PIN_TFT_LEDA_CTL, HIGH);
#endif
#endif
#if PIN_TFT_RST != -1
  digitalWrite(PIN_TFT_RST, LOW);
#endif
  _isOn = false;
}

void ST7789Display::clear() {
  display.clear();
}

void ST7789Display::startFrame(ColorVal bkg) {
  display.clear();  // TODO: use bkg
  setColor(UIColor::primary_txt);
  display.setFont(ArialMT_Plain_16);
#ifdef RAK_WISMESHTAP
  _rgb_overlay_n = 0;
#endif
}

void ST7789Display::setTextSize(int sz) {
  switch(sz) {
    case 0 :
      display.setFont(ArialMT_Plain_10);
      break;
    case 1 :
      display.setFont(ArialMT_Plain_16);
      break;
    case 2 :
      display.setFont(ArialMT_Plain_24);
      break;
    default:
      display.setFont(ArialMT_Plain_16);
  }
}

void ST7789Display::setColor(ColorVal c) {
  _color = c;
#ifdef RAK_WISMESHTAP
  // Pass-through RGB565 for secondary/warning/corp colors; keep OLED enum for B/W text.
  if (c == (ColorVal)OLEDDISPLAY_COLOR::BLACK) {
    display.setColor(OLEDDISPLAY_COLOR::BLACK);
    display.setRGB(ST77XX_BLACK);
  } else if (c == (ColorVal)OLEDDISPLAY_COLOR::WHITE) {
    display.setColor(OLEDDISPLAY_COLOR::WHITE);
    display.setRGB(ST77XX_WHITE);
  } else {
    display.setColor(OLEDDISPLAY_COLOR::WHITE);
    display.setRGB(c);
  }
#else
  display.setColor((OLEDDISPLAY_COLOR)_color);
  display.setRGB(_color == OLEDDISPLAY_COLOR::WHITE ? ST77XX_WHITE : ST77XX_BLACK);
#endif
}

void ST7789Display::setCursor(int x, int y) {
  _x = mapX(x);
  _y = mapY(y);
}

#ifdef RAK_WISMESHTAP
// ArialMT fonts cover 0x21-0x7E and 0xA1-0xFF. Space has a width but no bitmap.
static bool tapGlyphDrawable(uint8_t code) {
  if (code == 0x20 || code == 0x0A) return true;
  if (code >= 0x21 && code <= 0x7E) return true;
  if (code >= 0xA1 && code <= 0xFF) return true;
  return false;
}

static bool tapAppend(char* dest, size_t dest_sz, size_t& j, const char* bytes, size_t n) {
  if (j + n >= dest_sz) return false;
  memcpy(dest + j, bytes, n);
  j += n;
  return true;
}

// Keep drawable UTF-8, including umlauts. One '?' replaces each missing glyph
// or broken sequence. Stored and radio text stay unchanged.
static void tapPrepareUtf8(char* dest, size_t dest_sz, const char* src) {
  if (!dest || dest_sz == 0) return;
  dest[0] = 0;
  if (!src) return;
  size_t j = 0;
  for (size_t i = 0; src[i] != 0; ) {
    const unsigned char c = (unsigned char)src[i];
    uint32_t cp = 0;
    size_t n = 1;
    bool ok = true;
    if (c < 0x80) {
      cp = c;
    } else if ((c & 0xE0) == 0xC0 && src[i + 1] != 0 && ((unsigned char)src[i + 1] & 0xC0) == 0x80) {
      cp = ((uint32_t)(c & 0x1F) << 6) | ((unsigned char)src[i + 1] & 0x3F);
      n = 2;
      if (cp < 0x80) ok = false;
    } else if ((c & 0xF0) == 0xE0 && src[i + 1] && src[i + 2]
               && ((unsigned char)src[i + 1] & 0xC0) == 0x80
               && ((unsigned char)src[i + 2] & 0xC0) == 0x80) {
      cp = ((uint32_t)(c & 0x0F) << 12) | (((unsigned char)src[i + 1] & 0x3F) << 6)
           | ((unsigned char)src[i + 2] & 0x3F);
      n = 3;
    } else if ((c & 0xF8) == 0xF0 && src[i + 1] && src[i + 2] && src[i + 3]
               && ((unsigned char)src[i + 1] & 0xC0) == 0x80
               && ((unsigned char)src[i + 2] & 0xC0) == 0x80
               && ((unsigned char)src[i + 3] & 0xC0) == 0x80) {
      cp = ((uint32_t)(c & 0x07) << 18) | (((unsigned char)src[i + 1] & 0x3F) << 12)
           | (((unsigned char)src[i + 2] & 0x3F) << 6) | ((unsigned char)src[i + 3] & 0x3F);
      n = 4;
    } else if (c >= 0xA1) {
      // Lone Latin-1 byte: emit UTF-8 so the font lookup can draw it.
      char u[2] = { (char)(0xC0 | (c >> 6)), (char)(0x80 | (c & 0x3F)) };
      if (!tapGlyphDrawable(c) || !tapAppend(dest, dest_sz, j, u, 2)) {
        if (!tapAppend(dest, dest_sz, j, "?", 1)) break;
      }
      i++;
      continue;
    } else {
      ok = false;
    }

    if (ok && cp <= 0xFF && tapGlyphDrawable((uint8_t)cp)) {
      if (!tapAppend(dest, dest_sz, j, src + i, n)) break;
    } else if (c == '\n' || c == '\r' || c == '\t') {
      if (!tapAppend(dest, dest_sz, j, src + i, 1)) break;
    } else {
      if (!tapAppend(dest, dest_sz, j, "?", 1)) break;
    }
    i += ok ? n : 1;
  }
  dest[j] = 0;
}
#endif

void ST7789Display::print(const char* str) {
#ifdef RAK_WISMESHTAP
  // Latin-1 bytes expand to two UTF-8 bytes. A full 160-byte mesh line needs room past 192.
  char prepared[384];
  tapPrepareUtf8(prepared, sizeof(prepared), str);
  display.drawString(_x, _y, prepared);
#else
  display.drawString(_x, _y, str);
#endif
}

void ST7789Display::printWordWrap(const char* str, int max_width) {
#ifdef RAK_WISMESHTAP
  char prepared[384];
  tapPrepareUtf8(prepared, sizeof(prepared), str);
  display.drawStringMaxWidth(_x, _y, mapW(max_width), prepared);
#else
  display.drawStringMaxWidth(_x, _y, mapW(max_width), str);
#endif
}

void ST7789Display::fillRect(int x, int y, int w, int h) {
  const int px = mapX(x);
  const int py = mapY(y);
  const int pw = mapW(w);
  const int ph = mapH(h);
  display.fillRect(px, py, pw, ph);
#ifdef RAK_WISMESHTAP
  // Non-B/W colors: queue an RGB overlay so they survive the mono white flush.
  if (_color != (ColorVal)OLEDDISPLAY_COLOR::BLACK &&
      _color != (ColorVal)OLEDDISPLAY_COLOR::WHITE &&
      _rgb_overlay_n < kMaxRgbOverlay && pw > 0 && ph > 0) {
    _rgb_overlay[_rgb_overlay_n++] = {
      kRgbOverlayRect, (uint16_t)px, (uint16_t)py, (uint16_t)pw, (uint16_t)ph, (uint16_t)_color
    };
  }
#endif
}

void ST7789Display::drawRect(int x, int y, int w, int h) {
  display.drawRect(mapX(x), mapY(y), mapW(w), mapH(h));
}

void ST7789Display::drawRoundRect(int x, int y, int w, int h, int radius) {
  if (w <= 2 || h <= 2) return;
  if (radius < 1) {
    drawRect(x, y, w, h);
    return;
  }
  if (radius * 2 > w) radius = w / 2;
  if (radius * 2 > h) radius = h / 2;
  const int px = mapX(x);
  const int py = mapY(y);
  const int pw = mapW(w);
  const int ph = mapH(h);
  // 1-bit buffer: lines plus corner arcs. Flush paints the set pixels white.
  display.drawHorizontalLine(px + radius, py, pw - radius * 2);
  display.drawHorizontalLine(px + radius, py + ph - 1, pw - radius * 2);
  display.drawVerticalLine(px, py + radius, ph - radius * 2);
  display.drawVerticalLine(px + pw - 1, py + radius, ph - radius * 2);
  display.drawCircleQuads(px + radius, py + radius, radius, 0x2);
  display.drawCircleQuads(px + pw - radius - 1, py + radius, radius, 0x1);
  display.drawCircleQuads(px + radius, py + ph - radius - 1, radius, 0x4);
  display.drawCircleQuads(px + pw - radius - 1, py + ph - radius - 1, radius, 0x8);
}

void ST7789Display::drawCircle(int x, int y, int radius) {
  // Keep circles round when SCALE_X != SCALE_Y (TAP 2.5×3.75).
  const float sx = scaleX();
  const float sy = scaleY();
  const float iso = (sx < sy) ? sx : sy;
  display.drawCircle((int16_t)mapX(x), (int16_t)mapY(y),
                     (int16_t)(radius * iso + 0.5f));
}

void ST7789Display::fillCircle(int x, int y, int radius) {
  // Isotropic radius so page dots stay round on the TAP's non-square scale.
  const float sx = scaleX();
  const float sy = scaleY();
  const float iso = (sx < sy) ? sx : sy;
  const int16_t px = (int16_t)(mapX(x) + 0.5f);
  const int16_t py = (int16_t)(mapY(y) + 0.5f);
  int16_t pr = (int16_t)(radius * iso + 0.5f);
  if (pr < 1) pr = 1;
#ifdef RAK_WISMESHTAP
  // Non-B/W: RGB overlay only. Colored setColor() still stamps WHITE into the mono
  // buffer, and OLEDDisplay::fillCircle is left-biased (width 2x from x0-x) vs the
  // symmetric fillRgbCircle disk — leftover mono white shows as a bright left fringe.
  if (_color != (ColorVal)OLEDDISPLAY_COLOR::BLACK &&
      _color != (ColorVal)OLEDDISPLAY_COLOR::WHITE) {
    if (_rgb_overlay_n < kMaxRgbOverlay) {
      _rgb_overlay[_rgb_overlay_n++] = {
        kRgbOverlayCircle, (uint16_t)px, (uint16_t)py, (uint16_t)pr, 0, (uint16_t)_color
      };
    }
    return;
  }
#endif
  display.fillCircle(px, py, pr);
}

void ST7789Display::fillRgbDirect(int x, int y, int w, int h, ColorVal c) {
#ifdef RAK_WISMESHTAP
  if (w <= 0 || h <= 0) return;
  const int px = mapX(x);
  const int py = mapY(y);
  const int pw = mapW(w);
  const int ph = mapH(h);
  if (pw <= 0 || ph <= 0) return;
  display.fillRgbRect((uint16_t)px, (uint16_t)py, (uint16_t)pw, (uint16_t)ph, (uint16_t)c);
#else
  (void)x; (void)y; (void)w; (void)h; (void)c;
#endif
}

void ST7789Display::drawLine(int x0, int y0, int x1, int y1) {
  display.drawLine((int16_t)mapX(x0), (int16_t)mapY(y0),
                   (int16_t)mapX(x1), (int16_t)mapY(y1));
}

void ST7789Display::fillTriangle(int x0, int y0, int x1, int y1, int x2, int y2) {
  display.fillTriangle((int16_t)mapX(x0), (int16_t)mapY(y0),
                       (int16_t)mapX(x1), (int16_t)mapY(y1),
                       (int16_t)mapX(x2), (int16_t)mapY(y2));
}

void ST7789Display::drawCompassRose(int cx, int cy, int radius, bool valid, float headingDeg) {
  // Physical isotropic rose so the dial stays round on SCALE_X != SCALE_Y panels.
  const float sx = scaleX();
  const float sy = scaleY();
  const float iso = (sx < sy) ? sx : sy;
  const int16_t px = (int16_t)mapX(cx);
  const int16_t py = (int16_t)mapY(cy);
  const int16_t pr = (int16_t)(radius * iso + 0.5f);
  display.drawCircle(px, py, pr);
  if (!valid || pr < 6) return;

  // Meshtastic CompassRenderer::drawNodeHeading(-heading) + rim "N".
  const float rad = -headingDeg * 0.01745329252f;  // deg → rad
  const float sinA = sinf(rad);
  const float cosA = cosf(rad);
  const float size = (float)pr * 1.2f;  // 0.6 * diameter
  const float tipHalf = size * 0.5f;
  const float lx = -(size / 6.0f);
  const float ly = size / 4.0f;
  const float rx = (size / 6.0f);
  const float ry = size / 4.0f;
  const float tx = 0.0f;
  const float ty = size / 4.5f;

  const int16_t tipX = (int16_t)(px + tipHalf * sinA);
  const int16_t tipY = (int16_t)(py - tipHalf * cosA);
  const int16_t leftX = (int16_t)(px + (lx * cosA) - (ly * sinA));
  const int16_t leftY = (int16_t)(py + (lx * sinA) + (ly * cosA));
  const int16_t rightX = (int16_t)(px + (rx * cosA) - (ry * sinA));
  const int16_t rightY = (int16_t)(py + (rx * sinA) + (ry * cosA));
  const int16_t tailX = (int16_t)(px + (tx * cosA) - (ty * sinA));
  const int16_t tailY = (int16_t)(py + (tx * sinA) + (ty * cosA));
  display.fillTriangle(tipX, tipY, leftX, leftY, tailX, tailY);
  display.fillTriangle(tipX, tipY, rightX, rightY, tailX, tailY);

  const int16_t nX = (int16_t)(px + (pr - 1) * sinA);
  const int16_t nY = (int16_t)(py - (pr - 1) * cosA);
  const int16_t nw = display.getStringWidth("N");
  const int16_t nh = 12;
  display.setColor(OLEDDISPLAY_COLOR::BLACK);
  display.setRGB(ST77XX_BLACK);
  display.fillRect(nX - nw / 2 - 1, nY - nh / 2, nw + 2, nh);
  display.setColor(OLEDDISPLAY_COLOR::WHITE);
  display.setRGB(ST77XX_WHITE);
  display.setFont(ArialMT_Plain_10);
  display.setTextAlignment(TEXT_ALIGN_CENTER);
  display.drawString(nX, nY - 5, "N");
  display.setTextAlignment(TEXT_ALIGN_LEFT);
  display.setFont(ArialMT_Plain_16);
  setColor(_color);
}

void ST7789Display::drawXbm(int x, int y, const uint8_t* bits, int w, int h) {
  // Position with layout scales (full panel), but expand bits isotropically so
  // circles stay circular even when SCALE_X != SCALE_Y.
  float icon_sx = (scaleX() < scaleY()) ? scaleX() : scaleY();
  float icon_sy = icon_sx;
#ifdef RAK_WISMESHTAP
  // 8x8 status chrome (globe/BT/mute/lock) must stay small in the title bar.
  // Larger XBMs (power/advert 32x32) keep the panel min-scale.
  bool status_chrome = (w <= 8 && h <= 8);
  if (status_chrome) {
#ifdef DISPLAY_STATUS_ICON_SCALE
    icon_sx = DISPLAY_STATUS_ICON_SCALE;
    icon_sy = DISPLAY_STATUS_ICON_SCALE;
#else
    icon_sx = 1.25f;
    icon_sy = 1.25f;
#endif
  }
#endif
  uint16_t startX = (uint16_t)mapX(x);
  uint16_t startY = (uint16_t)mapY(y);
#ifdef RAK_WISMESHTAP
  // Status icons: share the title-text midline (logical y=2, ArialMT_Plain_16).
  // Centering in the full 12-row strip sat too low vs "Home"/"Chats"/node name.
  if (status_chrome) {
    const float text_top = 2.f * scaleY();
    const float text_mid = text_top + 8.f;  // half of 16px title font
    const float icon_h = h * icon_sy;
    float top = text_mid - icon_h * 0.5f;
    if (top < 1.f) top = 1.f;  // keep tip on-panel
    startY = (uint16_t)(top + Y_OFFSET);
    startX = (uint16_t)mapX(x);
  }
#endif

  uint16_t widthInBytes = (w + 7) / 8;

  for (uint16_t by = 0; by < h; by++) {
    int y1 = startY + (int)(by * icon_sy);
    int y2 = startY + (int)((by + 1) * icon_sy);
    int block_h = y2 - y1;
    if (block_h < 1) block_h = 1;

    for (uint16_t bx = 0; bx < w; bx++) {
      int x1 = startX + (int)(bx * icon_sx);
      int x2 = startX + (int)((bx + 1) * icon_sx);
      int block_w = x2 - x1;
      if (block_w < 1) block_w = 1;

      uint16_t byteOffset = (by * widthInBytes) + (bx / 8);
      uint8_t bitMask = 0x80 >> (bx & 7);
      bool bitSet = pgm_read_byte(bits + byteOffset) & bitMask;

      if (bitSet) {
        display.fillRect(x1, y1, block_w, block_h);
      }
    }
  }
}

uint16_t ST7789Display::getTextWidth(const char* str) {
#ifdef RAK_WISMESHTAP
  char prepared[384];
  tapPrepareUtf8(prepared, sizeof(prepared), str);
  const float sx = scaleX();
  const uint16_t px = display.getStringWidth(prepared, (uint16_t)strlen(prepared), true);
  if (sx <= 0.f) return px;
  return (uint16_t)(px / sx);
#else
  const float sx = scaleX();
  if (sx <= 0.f) return display.getStringWidth(str);
  return (uint16_t)(display.getStringWidth(str) / sx);
#endif
}

void ST7789Display::translateUTF8ToBlocks(char* dest, const char* src, size_t dest_size) {
#ifdef RAK_WISMESHTAP
  tapPrepareUtf8(dest, dest_size, src);
#else
  DisplayDriver::translateUTF8ToBlocks(dest, src, dest_size);
#endif
}

void ST7789Display::endFrame() {
#ifdef RAK_WISMESHTAP
  // Mono text buffer is flushed with a single _RGB. Any last setColor(warning/corp)
  // would tint the entire page (e.g. amber Pin → all Home text yellow). Force white
  // for buffered glyphs; RGB overlays (e.g. green charge fill) paint afterwards.
  display.setRGB(ST77XX_WHITE);
#endif
  display.display();
#ifdef RAK_WISMESHTAP
  // Mono display() rewrites the full panel and wipes prior RGB overlays to black.
  // Paint every overlay in one SPI pass so gray page-dots / charge fill return
  // quickly (per-scanline fillRgbCircle used to open SPI ~7× per idle dot).
  if (_rgb_overlay_n > 0) {
    display.beginRgbPass();
    for (uint8_t i = 0; i < _rgb_overlay_n; i++) {
      const RgbOverlay& o = _rgb_overlay[i];
      if (o.kind == kRgbOverlayCircle) {
        display.fillRgbCircleInPass((int16_t)o.x, (int16_t)o.y, (int16_t)o.w, o.rgb);
      } else {
        display.fillRgbRectInPass(o.x, o.y, o.w, o.h, o.rgb);
      }
    }
    display.endRgbPass();
  }
  _rgb_overlay_n = 0;
  assertBacklightOn();
#endif
}

#else

#include "ST7789Display.h"

#ifndef X_OFFSET
#define X_OFFSET 0  // No offset needed for landscape
#endif

#ifndef Y_OFFSET
#define Y_OFFSET 1  // Vertical offset to prevent top row cutoff
#endif

#ifdef HELTEC_VISION_MASTER_T190
  #define SCALE_X  2.5f        // 320 / 128
  #define SCALE_Y  2.65625f    // 170 / 64
#else
  #define SCALE_X  1.875f      // 240 / 128
  #define SCALE_Y  2.109375f   // 135 / 64
#endif

#ifdef DISPLAY_SCALE_X
  #define SCALE_X DISPLAY_SCALE_X
#endif

#ifdef DISPLAY_SCALE_Y
  #define SCALE_Y DISPLAY_SCALE_Y
#endif

// Color scheme
ColorVal UIColor::window_bkg = OLEDDISPLAY_COLOR::BLACK;
ColorVal UIColor::title_bkg = OLEDDISPLAY_COLOR::BLACK;
ColorVal UIColor::title_txt = OLEDDISPLAY_COLOR::WHITE;
ColorVal UIColor::primary_txt = OLEDDISPLAY_COLOR::WHITE;
ColorVal UIColor::secondary_txt = OLEDDISPLAY_COLOR::WHITE;
ColorVal UIColor::warning_txt = OLEDDISPLAY_COLOR::WHITE;
ColorVal UIColor::popup_bkg = OLEDDISPLAY_COLOR::BLACK;
ColorVal UIColor::popup_txt = OLEDDISPLAY_COLOR::WHITE;
ColorVal UIColor::corp_blue = OLEDDISPLAY_COLOR::WHITE;

bool ST7789Display::begin() {
  if(!_isOn) {
    pinMode(PIN_TFT_VDD_CTL, OUTPUT);
    pinMode(PIN_TFT_LEDA_CTL, OUTPUT);
    digitalWrite(PIN_TFT_VDD_CTL, LOW);
  #ifdef PIN_TFT_LEDA_CTL_ACTIVE
    digitalWrite(PIN_TFT_LEDA_CTL, PIN_TFT_LEDA_CTL_ACTIVE);
  #else
    digitalWrite(PIN_TFT_LEDA_CTL, LOW);
  #endif
    digitalWrite(PIN_TFT_RST, HIGH);

    display.init();
    display.landscapeScreen();
    #ifdef DISPLAY_FLIP_VERTICALLY
    display.flipScreenVertically();
    #endif
    display.displayOn();
    setCursor(0,0);

    _isOn = true;
  }
  return true;
}

void ST7789Display::turnOn() {
  if (!_isOn) {
    // Restore power to the display but keep backlight off
    digitalWrite(PIN_TFT_VDD_CTL, LOW);
    digitalWrite(PIN_TFT_RST, HIGH);
    
    // Re-initialize the display
    display.init();
    display.displayOn();
    #ifdef DISPLAY_FLIP_VERTICALLY
    display.flipScreenVertically();
    #endif
    delay(20);

    // Now turn on the backlight
  #ifdef PIN_TFT_LEDA_CTL_ACTIVE
    digitalWrite(PIN_TFT_LEDA_CTL, PIN_TFT_LEDA_CTL_ACTIVE);
  #else
    digitalWrite(PIN_TFT_LEDA_CTL, LOW);
  #endif    
    _isOn = true;
  }
}

void ST7789Display::turnOff() {
  digitalWrite(PIN_TFT_VDD_CTL, HIGH);
#ifdef PIN_TFT_LEDA_CTL_ACTIVE
  digitalWrite(PIN_TFT_LEDA_CTL, !PIN_TFT_LEDA_CTL_ACTIVE);
#else
  digitalWrite(PIN_TFT_LEDA_CTL, HIGH);
#endif
  digitalWrite(PIN_TFT_RST, LOW);
  _isOn = false;
}

void ST7789Display::clear() {
  display.clear();
}

void ST7789Display::startFrame(ColorVal bkg) {
  display.clear();  // TODO: use bkg
  setColor(UIColor::primary_txt);
  display.setFont(ArialMT_Plain_16);
}

void ST7789Display::setTextSize(int sz) {
  switch(sz) {
    case 1 :
      display.setFont(ArialMT_Plain_16);
      break;
    case 2 :
      display.setFont(ArialMT_Plain_24);
      break;
    default:
      display.setFont(ArialMT_Plain_16);
  }
}

void ST7789Display::setColor(ColorVal c) {
  _color = c;
  display.setColor((OLEDDISPLAY_COLOR)_color);
  display.setRGB(_color == OLEDDISPLAY_COLOR::WHITE ? ST77XX_WHITE : ST77XX_BLACK);
}

void ST7789Display::setCursor(int x, int y) {
  _x = x*SCALE_X + X_OFFSET;
  _y = y*SCALE_Y + Y_OFFSET;
}

void ST7789Display::print(const char* str) {
  display.drawString(_x, _y, str);
}

void ST7789Display::printWordWrap(const char* str, int max_width) {
  display.drawStringMaxWidth(_x, _y, max_width*SCALE_X, str);
}

void ST7789Display::fillRect(int x, int y, int w, int h) {
  display.fillRect(x*SCALE_X + X_OFFSET, y*SCALE_Y + Y_OFFSET, w*SCALE_X, h*SCALE_Y);
}

void ST7789Display::drawRect(int x, int y, int w, int h) {
  display.drawRect(x*SCALE_X + X_OFFSET, y*SCALE_Y + Y_OFFSET, w*SCALE_X, h*SCALE_Y);
}

void ST7789Display::drawXbm(int x, int y, const uint8_t* bits, int w, int h) {
  // Calculate the base position in display coordinates
  uint16_t startX = x * SCALE_X + X_OFFSET;
  uint16_t startY = y * SCALE_Y + Y_OFFSET;
  
  // Width in bytes for bitmap processing
  uint16_t widthInBytes = (w + 7) / 8;
  
  // Process the bitmap row by row
  for (uint16_t by = 0; by < h; by++) {
    // Calculate the target y-coordinates for this logical row
    int y1 = startY + (int)(by * SCALE_Y);
    int y2 = startY + (int)((by + 1) * SCALE_Y);
    int block_h = y2 - y1;
    
    // Scan across the row bit by bit
    for (uint16_t bx = 0; bx < w; bx++) {
      // Calculate the target x-coordinates for this logical column
      int x1 = startX + (int)(bx * SCALE_X);
      int x2 = startX + (int)((bx + 1) * SCALE_X);
      int block_w = x2 - x1;
      
      // Get the current bit
      uint16_t byteOffset = (by * widthInBytes) + (bx / 8);
      uint8_t bitMask = 0x80 >> (bx & 7);
      bool bitSet = pgm_read_byte(bits + byteOffset) & bitMask;
      
      // If the bit is set, draw a block of pixels
      if (bitSet) {
        // Draw the block as a filled rectangle
        display.fillRect(x1, y1, block_w, block_h);
      }
    }
  }
}

uint16_t ST7789Display::getTextWidth(const char* str) {
  return display.getStringWidth(str) / SCALE_X;
}

void ST7789Display::endFrame() {
  display.display();
}
#endif

#endif
