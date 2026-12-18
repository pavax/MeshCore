#include "VirtualKeyboard.h"
#include <helpers/ui/UIScreen.h>
#include <string.h>
#include <ctype.h>

// Compact 4x11 layout (logical OLED coords). Last column = actions.
static const char LAYOUT_LO[4][12] = {
  {'1','2','3','4','5','6','7','8','9','0','\b'},
  {'q','w','e','r','t','y','u','i','o','p','\n'},
  {'a','s','d','f','g','h','j','k','l',';',' '},
  {'z','x','c','v','b','n','m','.',',','?','\x1b'},
};
static const char LAYOUT_UP[4][12] = {
  {'!','@','#','$','%','^','&','*','(',')','\b'},
  {'Q','W','E','R','T','Y','U','I','O','P','\n'},
  {'A','S','D','F','G','H','J','K','L',':',' '},
  {'Z','X','C','V','B','N','M','-','_','/','\x1b'},
};

void VirtualKeyboard::begin(const char* seed, const char* header) {
  setText(seed ? seed : "");
  _header[0] = 0;
  if (header) {
    strncpy(_header, header, sizeof(_header) - 1);
    _header[sizeof(_header) - 1] = 0;
  }
  _shift = false;
  _sel_r = 2;
  _sel_c = 5;
}

void VirtualKeyboard::setText(const char* s) {
  _buf[0] = 0;
  if (s) {
    strncpy(_buf, s, MAX_LEN);
    _buf[MAX_LEN] = 0;
  }
}

void VirtualKeyboard::clear() { _buf[0] = 0; }

char VirtualKeyboard::layoutChar(int r, int c) const {
  if (r < 0 || r >= ROWS || c < 0 || c >= COLS) return 0;
  return _shift ? LAYOUT_UP[r][c] : LAYOUT_LO[r][c];
}

void VirtualKeyboard::keyRect(int r, int c, int& x, int& y, int& w, int& h) const {
  // Input area occupies y 0..15; keys fill remaining height.
  const int start_y = 16;
  const int key_h = (64 - start_y) / ROWS; // 12
  const int key_w = 128 / COLS;            // 11 (last col slightly wider via leftover)
  x = c * key_w;
  y = start_y + r * key_h;
  w = (c == COLS - 1) ? (128 - x) : key_w;
  h = key_h;
}

bool VirtualKeyboard::hitTest(int16_t lx, int16_t ly, int& r, int& c) const {
  for (r = 0; r < ROWS; r++) {
    for (c = 0; c < COLS; c++) {
      int x, y, w, h;
      keyRect(r, c, x, y, w, h);
      if (lx >= x && lx < x + w && ly >= y && ly < y + h) return true;
    }
  }
  return false;
}

void VirtualKeyboard::insert(char ch) {
  size_t n = strlen(_buf);
  if (n >= MAX_LEN) return;
  _buf[n] = ch;
  _buf[n + 1] = 0;
}

void VirtualKeyboard::backspace() {
  size_t n = strlen(_buf);
  if (n > 0) _buf[n - 1] = 0;
}

void VirtualKeyboard::draw(DisplayDriver& display) {
  display.setColor(UIColor::title_bkg);
  display.fillRect(0, 0, display.width(), 16);
  display.setColor(UIColor::title_txt);
  display.setTextSize(1);
  display.setCursor(0, 0);
  if (_header[0]) display.print(_header);
  display.setCursor(0, 8);
  display.print(_buf);
  // caret
  int tw = display.getTextWidth(_buf);
  display.fillRect(tw + 1, 8, 1, 7);

  for (int r = 0; r < ROWS; r++) {
    for (int c = 0; c < COLS; c++) {
      int x, y, w, h;
      keyRect(r, c, x, y, w, h);
      bool sel = (r == _sel_r && c == _sel_c);
      display.setColor(sel ? UIColor::primary_txt : UIColor::secondary_txt);
      display.drawRect(x, y, w, h);
      char ch = layoutChar(r, c);
      char label[6];
      if (ch == '\b') strcpy(label, "<");
      else if (ch == '\n') strcpy(label, "OK");
      else if (ch == '\x1b') strcpy(label, "X");
      else if (ch == ' ') strcpy(label, "_");
      else { label[0] = ch; label[1] = 0; }
      int lw = display.getTextWidth(label);
      display.setCursor(x + (w - lw) / 2, y + (h > 8 ? 2 : 1));
      display.setColor(UIColor::primary_txt);
      display.print(label);
    }
  }
}

bool VirtualKeyboard::handleTap(int16_t lx, int16_t ly, Action& action, char& out_ch) {
  action = None;
  out_ch = 0;
  // Tap header/input area toggles shift
  if (ly < 16) {
    _shift = !_shift;
    return true;
  }
  int r, c;
  if (!hitTest(lx, ly, r, c)) return false;
  _sel_r = r;
  _sel_c = c;
  char ch = layoutChar(r, c);
  if (ch == '\b') {
    backspace();
    action = Backspace;
    return true;
  }
  if (ch == '\n') {
    action = Enter;
    return true;
  }
  if (ch == '\x1b') {
    action = Cancel;
    return true;
  }
  if (ch == ' ') {
    insert(' ');
    action = Space;
    out_ch = ' ';
    return true;
  }
  insert(ch);
  action = Char;
  out_ch = ch;
  // auto-unshift after letter
  if (_shift && isalpha((unsigned char)ch)) _shift = false;
  return true;
}

bool VirtualKeyboard::handleKey(char c, Action& action, char& out_ch) {
  action = None;
  out_ch = 0;
  if (c == KEY_LEFT || c == KEY_PREV) {
    if (_sel_c > 0) _sel_c--;
    else { _sel_c = COLS - 1; if (_sel_r > 0) _sel_r--; }
    return true;
  }
  if (c == KEY_RIGHT || c == KEY_NEXT) {
    if (_sel_c < COLS - 1) _sel_c++;
    else { _sel_c = 0; if (_sel_r < ROWS - 1) _sel_r++; }
    return true;
  }
  if (c == KEY_UP) {
    if (_sel_r > 0) _sel_r--;
    return true;
  }
  if (c == KEY_DOWN) {
    if (_sel_r < ROWS - 1) _sel_r++;
    return true;
  }
  if (c == KEY_CANCEL) {
    action = Cancel;
    return true;
  }
  if (c == KEY_ENTER || c == KEY_SELECT) {
    int x, y, w, h;
    keyRect(_sel_r, _sel_c, x, y, w, h);
    return handleTap(x + w / 2, y + h / 2, action, out_ch);
  }
  return false;
}
