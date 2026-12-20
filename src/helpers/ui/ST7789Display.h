#pragma once

#include "DisplayDriver.h"
#include <Wire.h>
#include <SPI.h>
#include <Adafruit_GFX.h>
#include "ST7789Spi.h"

class ST7789Display : public DisplayDriver {
  ST7789Spi display;
  bool _isOn;
#ifdef RAK_WISMESHTAP
  bool _native = false;
#endif
  uint16_t _color;
  int _x=0, _y=0;

#ifdef RAK_WISMESHTAP
  float scaleX() const;
  float scaleY() const;
  int mapX(int x) const;
  int mapY(int y) const;
  int mapW(int w) const;
  int mapH(int h) const;
#endif

  bool i2c_probe(TwoWire& wire, uint8_t addr);
public:
#if defined(HELTEC_VISION_MASTER_T190)
  ST7789Display() : DisplayDriver(128, 64), display(&SPI, PIN_TFT_RST, PIN_TFT_DC, PIN_TFT_CS, GEOMETRY_RAWMODE, 320, 170,PIN_TFT_SDA,-1,PIN_TFT_SCL) {_isOn = false;}
#elif defined(THINKNODE_M9)
  ST7789Display() : DisplayDriver(128, 64), display(&SPI, ST7789_RESET, ST7789_RS, ST7789_CS, GEOMETRY_RAWMODE, 320, 240, ST7789_SDA, ST7789_MISO, ST7789_SCK) {_isOn = false;}
#elif defined(RAK_WISMESHTAP)
  // WisMesh TAP V1 / RAK14014: native 240x320 panel driven landscape as 320x240 full-bleed.
  // (240x135 letterboxing left uninitialized RAM noise around a centered UI.)
  ST7789Display() : DisplayDriver(128, 64), display(&SPI1, PIN_TFT_RST, PIN_TFT_DC, PIN_TFT_CS, GEOMETRY_RAWMODE, 320, 240) {_isOn = false;}
#else
  ST7789Display() : DisplayDriver(128, 64), display(&SPI1, PIN_TFT_RST, PIN_TFT_DC, PIN_TFT_CS, GEOMETRY_RAWMODE, 240, 135) {_isOn = false;}
#endif
  bool begin();

#ifdef RAK_WISMESHTAP
  void setNativePixels(bool enabled) override;
  bool usesNativePixels() const override { return _native; }
#endif

  bool isOn() override { return _isOn; }
  void turnOn() override;
  void turnOff() override;
  void clear() override;
  void startFrame(ColorVal bkg = UIColor::window_bkg) override;
  void setTextSize(int sz) override;
  void setColor(ColorVal c) override;
  void setCursor(int x, int y) override;
  void print(const char* str) override;
  void printWordWrap(const char* str, int max_width) override;
  void fillRect(int x, int y, int w, int h) override;
  void drawRect(int x, int y, int w, int h) override;
#ifdef RAK_WISMESHTAP
  void drawRoundRect(int x, int y, int w, int h, int radius) override;
  void drawCircle(int x, int y, int radius) override;
  void fillCircle(int x, int y, int radius) override;
  void fillRgbDirect(int x, int y, int w, int h, ColorVal c) override;
  void drawLine(int x0, int y0, int x1, int y1) override;
  void fillTriangle(int x0, int y0, int x1, int y1, int x2, int y2) override;
  void drawCompassRose(int cx, int cy, int radius, bool valid, float headingDeg) override;
#endif
  void drawXbm(int x, int y, const uint8_t* bits, int w, int h) override;
  uint16_t getTextWidth(const char* str) override;
#ifdef RAK_WISMESHTAP
  void translateUTF8ToBlocks(char* dest, const char* src, size_t dest_size) override;
#endif
  void endFrame() override;
#ifdef RAK_WISMESHTAP
private:
  void assertBacklightOn();
  // RGB overlays painted after the mono white flush (charging fill, idle page
  // dots, scroll tracks, etc.). Cap must cover charge green + (HomePage::Count-1)
  // gray dots + a few list chrome rects; overflow leaves those pixels stuck white.
  static const int kMaxRgbOverlay = 32;
  static const uint8_t kRgbOverlayRect = 0;
  static const uint8_t kRgbOverlayCircle = 1;
  // Rect: x,y,w,h. Circle: x,y = center, w = radius, h unused.
  struct RgbOverlay { uint8_t kind; uint16_t x, y, w, h, rgb; };
  RgbOverlay _rgb_overlay[kMaxRgbOverlay];
  uint8_t _rgb_overlay_n = 0;
#endif
};
