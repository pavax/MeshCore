#if defined(UI_HAS_TOUCH) && UI_HAS_TOUCH

#include "ChatUI.h"
#include "UITask.h"
#include <helpers/TxtDataHelpers.h>
#include <stdio.h>

// Right-edge scroll track + thumb (same affordance as Discover/Recent).
static void drawListScrollCue(DisplayDriver& display, int list_y0, int list_bottom,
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

// ----- Chats list -----

void ChatsListScreen::open() {
  _task->chatStore().seedFromMesh(_task->getMesh());
  _sel = 0;
  _scroll = 0;
}

int ChatsListScreen::render(DisplayDriver& display) {
  ChatStore& store = _task->chatStore();
  int n = store.listCount();

  display.setColor(UIColor::title_bkg);
  display.fillRect(0, 0, display.width(), UI_TITLE_H);
  display.setColor(UIColor::title_txt);
  display.setTextSize(1);
  // Left = Zurück (back), center = Chats, right = count
  char back_lbl[16];
  display.translateUTF8ToBlocks(back_lbl, "Zurück", sizeof(back_lbl));
  display.setCursor(0, 2);
  display.print(back_lbl);
  display.drawTextCentered(display.width() / 2, 2, "Chats");
  char tmp[16];
  snprintf(tmp, sizeof(tmp), "%d", n);
  display.setCursor(display.width() - display.getTextWidth(tmp) - 2, 2);
  display.print(tmp);

  if (n == 0) {
    display.setColor(UIColor::secondary_txt);
    display.drawTextCentered(display.width() / 2, 30, "No chats yet");
    display.drawTextCentered(display.width() / 2, 42, "sync via app");
    return 1000;
  }

  const int row_h = 12;
  const int visible = 4;
  const int list_y0 = UI_TITLE_H + 2;
  if (_sel < _scroll) _scroll = _sel;
  if (_sel >= _scroll + visible) _scroll = _sel - visible + 1;
  const bool scrollable = n > visible;
  const int scroll_gutter = scrollable ? 3 : 0;

  for (int row = 0; row < visible; row++) {
    int i = _scroll + row;
    if (i >= n) break;
    const ChatListEntry* e = store.listEntry(i);
    if (!e) break;
    int y = list_y0 + row * row_h;
    bool selected = (i == _sel);
    if (selected) {
      display.setColor(UIColor::title_bkg);
      display.fillRect(0, y - 1, display.width() - scroll_gutter, row_h);
      display.setColor(UIColor::title_txt);
    } else {
      display.setColor(UIColor::primary_txt);
    }

    char label[40];
    const char* tag = (e->kind == CHAT_KIND_CHANNEL) ? "#" : "";
    if (e->unread > 0) {
      snprintf(label, sizeof(label), "%s%s (%u)", tag, e->name, (unsigned)e->unread);
    } else {
      snprintf(label, sizeof(label), "%s%s", tag, e->name);
    }
    char filtered[40];
    display.translateUTF8ToBlocks(filtered, label, sizeof(filtered));
    display.drawTextEllipsized(0, y, display.width() - 1 - scroll_gutter, filtered);
  }

  drawListScrollCue(display, list_y0, list_y0 + visible * row_h, _scroll, visible, n);
  return 500;
}

bool ChatsListScreen::handleInput(char c) {
  ChatStore& store = _task->chatStore();
  int n = store.listCount();
  if (c == KEY_CANCEL || c == KEY_HOME) {
    _task->gotoHomeScreen();
    return true;
  }
  if (n <= 0) return false;
  if (c == KEY_UP) {
    if (_sel > 0) _sel--;
    return true;
  }
  if (c == KEY_DOWN) {
    if (_sel < n - 1) _sel++;
    return true;
  }
  if (c == KEY_PREV || c == KEY_LEFT) {
    _sel = (_sel + n - 1) % n;
    return true;
  }
  if (c == KEY_NEXT || c == KEY_RIGHT) {
    _sel = (_sel + 1) % n;
    return true;
  }
  if (c == KEY_ENTER || c == KEY_SELECT) {
    const ChatListEntry* e = store.listEntry(_sel);
    if (!e) return true;
    _task->openChatThread(e->kind, e->pubkey_prefix, e->channel_idx, e->name);
    return true;
  }
  return false;
}

bool ChatsListScreen::handleTap(int16_t lx, int16_t ly) {
  if (ly < UI_TITLE_H) {
    // Zurück / title bar → home
    _task->gotoHomeScreen();
    return true;
  }
  ChatStore& store = _task->chatStore();
  int n = store.listCount();
  if (n <= 0) return true;

  // Side strips: scroll selection
  if (lx < 20) return handleInput(KEY_PREV);
  if (lx > 108) return handleInput(KEY_NEXT);

  const int row_h = 12;
  const int visible = 4;
  const int list_y0 = UI_TITLE_H + 2;
  if (ly >= list_y0 && ly < list_y0 + visible * row_h) {
    int row = (ly - list_y0) / row_h;
    int i = _scroll + row;
    if (i >= 0 && i < n) {
      _sel = i;
      return handleInput(KEY_ENTER);
    }
  }
  // Bottom band → open selected
  if (ly >= 56) return handleInput(KEY_ENTER);
  return false;
}

// ----- Thread -----

void ChatThreadScreen::open(uint8_t kind, const uint8_t* pubkey8, uint8_t channel_idx, const char* name) {
  _kind = kind;
  _channel_idx = channel_idx;
  _scroll = 0;
  if (pubkey8) memcpy(_pubkey, pubkey8, 8);
  else memset(_pubkey, 0, sizeof(_pubkey));
  _name[0] = 0;
  if (name) {
    strncpy(_name, name, sizeof(_name) - 1);
    _name[sizeof(_name) - 1] = 0;
  }
  _task->chatStore().clearUnread(kind, _pubkey, channel_idx);
}

int ChatThreadScreen::render(DisplayDriver& display) {
  ChatMsg buf[UI_CHAT_HISTORY];
  int n = _task->chatStore().collectThread(_kind, _pubkey, _channel_idx, buf, UI_CHAT_HISTORY);

  display.setColor(UIColor::title_bkg);
  display.fillRect(0, 0, display.width(), UI_TITLE_H);
  display.setColor(UIColor::title_txt);
  display.setTextSize(1);
  char title[36];
  snprintf(title, sizeof(title), "%s%s", (_kind == CHAT_KIND_CHANNEL) ? "#" : "", _name);
  char filtered[36];
  display.translateUTF8ToBlocks(filtered, title, sizeof(filtered));
  display.drawTextEllipsized(0, 2, display.width() - 28, filtered);
  display.setCursor(display.width() - display.getTextWidth("write") - 2, 2);
  display.print("write");

  if (n == 0) {
    display.setColor(UIColor::secondary_txt);
    display.drawTextCentered(display.width() / 2, 28, "No messages");
    display.drawTextCentered(display.width() / 2, 40, "tap write");
    return 800;
  }

  // Show up to 4 lines oldest→newest in the window (scroll offsets from newest)
  const int visible = 4;
  const int row_h = 11;
  const int list_y0 = UI_TITLE_H + 2;
  int max_scroll = (n > visible) ? (n - visible) : 0;
  if (_scroll > max_scroll) _scroll = max_scroll;
  if (_scroll < 0) _scroll = 0;
  const bool scrollable = n > visible;
  const int scroll_gutter = scrollable ? 3 : 0;

  // buf[0] = newest. Prefer chat style: older above, newer below.
  int start = _scroll; // newest index in window bottom
  int end = start + visible;
  if (end > n) end = n;

  int y = list_y0;
  for (int i = end - 1; i >= start; i--) {
    const ChatMsg& m = buf[i];
    char line[64];
    if (m.outgoing) {
      snprintf(line, sizeof(line), ">%s", m.text);
    } else {
      snprintf(line, sizeof(line), "%s", m.text);
    }
    display.setColor(m.outgoing ? UIColor::secondary_txt : UIColor::primary_txt);
    char f[64];
    display.translateUTF8ToBlocks(f, line, sizeof(f));
    display.drawTextEllipsized(0, y, display.width() - 1 - scroll_gutter, f);
    y += row_h;
  }

  // Invert: scroll=0 is newest (thumb at bottom), higher scroll = older (thumb up).
  drawListScrollCue(display, list_y0, list_y0 + visible * row_h,
                    max_scroll - _scroll, visible, n);
  return 600;
}

bool ChatThreadScreen::handleInput(char c) {
  if (c == KEY_CANCEL || c == KEY_HOME) {
    _task->openChatsList();
    return true;
  }
  if (c == KEY_PREV || c == KEY_LEFT || c == KEY_UP) {
    _scroll++;
    return true;
  }
  if (c == KEY_NEXT || c == KEY_RIGHT || c == KEY_DOWN) {
    if (_scroll > 0) _scroll--;
    return true;
  }
  if (c == KEY_ENTER || c == KEY_SELECT) {
    _task->openChatCompose();
    return true;
  }
  return false;
}

bool ChatThreadScreen::handleTap(int16_t lx, int16_t ly) {
  if (ly < UI_TITLE_H) {
    if (lx > 90) {
      _task->openChatCompose();
      return true;
    }
    _task->openChatsList();
    return true;
  }
  if (lx < 24) return handleInput(KEY_PREV);  // older
  if (lx > 104) return handleInput(KEY_NEXT); // newer
  // Center content → compose
  if (ly >= 14 && ly <= 55) {
    _task->openChatCompose();
    return true;
  }
  return false;
}

// ----- Compose -----

void ChatComposeScreen::open(const char* peer_name) {
  char hdr[20];
  snprintf(hdr, sizeof(hdr), "To:%.12s", peer_name ? peer_name : "?");
  _kb.begin("", hdr);
}

int ChatComposeScreen::render(DisplayDriver& display) {
  _kb.draw(display);
  return 200;
}

static bool finishCompose(UITask* task, VirtualKeyboard& kb, VirtualKeyboard::Action act) {
  if (act == VirtualKeyboard::Enter) {
    if (!kb.text()[0]) {
      task->showAlert("Empty msg", 800);
      return true;
    }
    if (!task->sendChatText(kb.text())) {
      task->showAlert("Send failed", 1200);
    } else {
      task->showAlert("Sent", 800);
    }
    task->openChatThreadFromCompose();
    return true;
  }
  if (act == VirtualKeyboard::Cancel) {
    task->openChatThreadFromCompose();
    return true;
  }
  return true; // key/shift/char — keep screen, refresh
}

bool ChatComposeScreen::handleInput(char c) {
  VirtualKeyboard::Action act;
  char ch;
  if (!_kb.handleKey(c, act, ch)) return false;
  return finishCompose(_task, _kb, act);
}

bool ChatComposeScreen::handleTap(int16_t lx, int16_t ly) {
  VirtualKeyboard::Action act;
  char ch;
  if (!_kb.handleTap(lx, ly, act, ch)) return false;
  return finishCompose(_task, _kb, act);
}

#endif // UI_HAS_TOUCH
