#pragma once

#include <helpers/ui/DisplayDriver.h>
#include <Arduino.h>

/**
 * Lightweight on-screen QWERTY for companion-new (logical 128x64).
 * UX inspired by Meshtastic VirtualKeyboard; original MeshCore implementation.
 */
class VirtualKeyboard {
public:
  enum Action { None, Char, Backspace, Enter, Cancel, Space };

  void begin(const char* seed, const char* header);
  void draw(DisplayDriver& display);
  // Handle a tap in logical coords. Returns true if consumed.
  bool handleTap(int16_t lx, int16_t ly, Action& action, char& out_ch);
  // Button/nav fallback while keyboard is open.
  bool handleKey(char c, Action& action, char& out_ch);

  const char* text() const { return _buf; }
  void setText(const char* s);
  void clear();

private:
  static const int ROWS = 4;
  static const int COLS = 11;
  static const int MAX_LEN = 48;  // short on-device compose (RAM-aware)

  char _buf[MAX_LEN + 1];
  char _header[20];
  bool _shift = false;
  int _sel_r = 2, _sel_c = 5;

  char layoutChar(int r, int c) const;
  void keyRect(int r, int c, int& x, int& y, int& w, int& h) const;
  bool hitTest(int16_t lx, int16_t ly, int& r, int& c) const;
  void insert(char ch);
  void backspace();
};
