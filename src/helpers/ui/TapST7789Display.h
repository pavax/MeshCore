#pragma once

#include "DisplayDriver.h"
#include <Wire.h>
#include <SPI.h>
#include <Adafruit_GFX.h>
#include "TapST7789Spi.h"

// WisMesh TAP V1 ST7789: 320x240 SPI1, RST/VDD unwired, shared 3V3_S rail.
class TapST7789Display : public DisplayDriver {
  TapST7789Spi display;
  bool _isOn;
  bool _native = false;
  uint16_t _color;
  int _x=0, _y=0;

  float scaleX() const;
  float scaleY() const;
  int mapX(int x) const;
  int mapY(int y) const;
  int mapW(int w) const;
  int mapH(int h) const;

  bool i2c_probe(TwoWire& wire, uint8_t addr);
public:
  // WisMesh TAP V1 / RAK14014: native 240x320 panel driven landscape as 320x240 full-bleed.
  // (240x135 letterboxing left uninitialized RAM noise around a centered UI.)
  TapST7789Display() : DisplayDriver(128, 64), display(&SPI1, PIN_TFT_RST, PIN_TFT_DC, PIN_TFT_CS, GEOMETRY_RAWMODE, 320, 240) {_isOn = false;}
  bool begin();

  void setNativePixels(bool enabled);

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
  void drawRoundRect(int x, int y, int w, int h, int radius);
  void fillCircle(int x, int y, int radius);
  void fillRgbDirect(int x, int y, int w, int h, ColorVal c);
  void drawCompassRose(int cx, int cy, int radius, bool valid, float headingDeg);
  void drawXbm(int x, int y, const uint8_t* bits, int w, int h) override;
  uint16_t getTextWidth(const char* str) override;
  void translateUTF8ToBlocks(char* dest, const char* src, size_t dest_size) override;
  void endFrame() override;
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
};
