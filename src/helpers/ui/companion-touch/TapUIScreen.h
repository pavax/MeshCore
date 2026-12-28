#pragma once

#include <helpers/ui/UIScreen.h>
#include <helpers/ui/TapST7789Display.h>

// TAP screens receive taps. Stock UIScreen does not.
class TapUIScreen : public UIScreen {
public:
  virtual bool handleTap(int16_t x, int16_t y) { (void)x; (void)y; return false; }
};

inline TapST7789Display& tapDisp(DisplayDriver& display) {
  return static_cast<TapST7789Display&>(display);
}

inline TapST7789Display* tapDisp(DisplayDriver* display) {
  return display ? static_cast<TapST7789Display*>(display) : nullptr;
}
