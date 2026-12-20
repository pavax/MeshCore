#if defined(UI_HAS_TOUCH) && UI_HAS_TOUCH

#include "ChatUI.h"
#include "UITask.h"
#include <helpers/TxtDataHelpers.h>
#include <stdio.h>

#ifdef RAK_WISMESHTAP
static const int CHAT_TITLE_H = 32;
static const int CHAT_LIST_ROW_H = 32;
static const int CHAT_THREAD_ROW_H = 22;
static const int CHAT_LIST_Y0 = CHAT_TITLE_H + 4;
static const int CHAT_SIDE_L = 48;
static const int CHAT_SIDE_R = 272;
// Bottom buttons stay full width. Height is shorter so the list and thread gain the space.
static const int CHAT_BTN_H = 28;
static const int CHAT_BTN_BAND = 34;
#else
static const int CHAT_TITLE_H = UI_TITLE_H;
static const int CHAT_LIST_ROW_H = 12;
static const int CHAT_THREAD_ROW_H = 11;
static const int CHAT_LIST_Y0 = UI_TITLE_H + 2;
#endif

static int chatListBottom(int height) {
#ifdef RAK_WISMESHTAP
  return height - CHAT_BTN_BAND;
#else
  return height;
#endif
}

static int chatVisibleRows(int height, int row_h) {
  int vis = (height - CHAT_LIST_Y0) / row_h;
  return vis < 1 ? 1 : vis;
}

// One # for channels. Stored names that already start with # keep that single mark.
static const char* channelTag(uint8_t kind, const char* name) {
  if (kind != CHAT_KIND_CHANNEL) return "";
  if (name && name[0] == '#') return "";
  return "#";
}

static const int CHAT_LINE_H = 19;  // ArialMT_Plain_16 body
static const int CHAT_META_H = 13;  // ArialMT_Plain_10 sender and time
static const int CHAT_BUBBLE_PAD = 5;
static const int CHAT_BUBBLE_GAP = 4;
static const int CHAT_BUBBLE_R = 6;

// Count wrapped lines for text drawn at the current font, without painting.
static int wrappedLineCount(DisplayDriver& display, const char* text, int max_w) {
  if (!text || !text[0] || max_w <= 0) return 1;
  int lines = 1;
  int line_w = 0;
  const char* p = text;
  while (*p) {
    if (*p == '\n') {
      lines++;
      line_w = 0;
      p++;
      continue;
    }
    const char* word = p;
    while (*p && *p != ' ' && *p != '\n') p++;
    char piece[UI_CHAT_MSG_LEN * 2 + 1];
    int len = (int)(p - word);
    if (len > UI_CHAT_MSG_LEN * 2) len = UI_CHAT_MSG_LEN * 2;
    memcpy(piece, word, len);
    piece[len] = 0;
    int ww = display.getTextWidth(piece);
    int space_w = (line_w > 0) ? display.getTextWidth(" ") : 0;
    // A single word wider than the panel wraps by character, matching printWordWrap.
    if (ww > max_w) {
      if (line_w > 0) {
        lines++;
        line_w = 0;
      }
      for (int i = 0; piece[i]; i++) {
        char one[2] = { piece[i], 0 };
        int cw = display.getTextWidth(one);
        if (line_w > 0 && line_w + cw > max_w) {
          lines++;
          line_w = cw;
        } else {
          line_w += cw;
        }
      }
    } else if (line_w > 0 && line_w + space_w + ww > max_w) {
      lines++;
      line_w = ww;
    } else {
      line_w += space_w + ww;
    }
    if (*p == ' ') p++;
  }
  return lines;
}

static void threadSenderAndBody(UITask* task, const ChatMsg& m,
                                char* sender, size_t sender_sz, const char*& body) {
  body = m.text;
  sender[0] = 0;
  if (m.kind == CHAT_KIND_CHANNEL) {
    const char* sep = strstr(m.text, ": ");
    if (sep && sep != m.text) {
      size_t n = (size_t)(sep - m.text);
      if (n >= sender_sz) n = sender_sz - 1;
      memcpy(sender, m.text, n);
      sender[n] = 0;
      body = sep + 2;
      return;
    }
  }
  if (m.outgoing) {
    NodePrefs* prefs = task ? task->getNodePrefs() : nullptr;
    const char* me = (prefs && prefs->node_name[0]) ? prefs->node_name : "Ich";
    strncpy(sender, me, sender_sz - 1);
    sender[sender_sz - 1] = 0;
    return;
  }
  strncpy(sender, m.name[0] ? m.name : "?", sender_sz - 1);
  sender[sender_sz - 1] = 0;
}

// Stored timestamp only. 0 means the message has no time, so the UI omits it.
static bool formatMsgTime(UITask* task, uint32_t ts, char* out, size_t out_sz) {
  if (!ts || !out || out_sz < 6) return false;
  float tz = 0;
  NodePrefs* prefs = task ? task->getNodePrefs() : nullptr;
  if (prefs) tz = prefs->tz_offset;
  uint32_t local = (uint32_t)((int64_t)ts + (int64_t)(tz * 3600.0f));
  uint32_t mins = (local / 60UL) % (24UL * 60UL);
  snprintf(out, out_sz, "%02u:%02u", (unsigned)(mins / 60UL), (unsigned)(mins % 60UL));
  return true;
}

static int threadBubbleInnerW(int bubble_w) {
  int inner = bubble_w - CHAT_BUBBLE_PAD * 2;
  return inner < 8 ? 8 : inner;
}

static int threadBlockHeight(DisplayDriver& display, UITask* task, const ChatMsg& m, int text_w) {
  char sender[32];
  const char* body = m.text;
  threadSenderAndBody(task, m, sender, sizeof(sender), body);
  char filtered[UI_CHAT_MSG_LEN * 2 + 1];
  display.setTextSize(1);
  display.translateUTF8ToBlocks(filtered, body, sizeof(filtered));
  int lines = wrappedLineCount(display, filtered, text_w);
  if (lines < 1) lines = 1;
  return CHAT_BUBBLE_PAD + CHAT_META_H + 2 + lines * CHAT_LINE_H + CHAT_BUBBLE_PAD + CHAT_BUBBLE_GAP;
}

#ifdef RAK_WISMESHTAP
struct ChatBtn {
  int x, y, w, h;
};

static void chatBottomButtons(int width, int height, ChatBtn& back, ChatBtn& action) {
  const int gap = 12;
  const int margin = 8;
  const int bw = (width - margin * 2 - gap) / 2;
  back.x = margin;
  back.y = height - CHAT_BTN_H - 4;
  back.w = bw;
  back.h = CHAT_BTN_H;
  action.x = margin + bw + gap;
  action.y = back.y;
  action.w = width - margin - action.x;
  action.h = CHAT_BTN_H;
}

static bool chatBtnHit(const ChatBtn& b, int16_t x, int16_t y) {
  return x >= b.x && x < b.x + b.w && y >= b.y && y < b.y + b.h;
}

static void drawChatBtn(DisplayDriver& display, const ChatBtn& b, const char* label) {
  display.setTextSize(1);
  display.setColor(UIColor::title_txt);
  display.drawRect(b.x, b.y, b.w, b.h);
  const int tw = display.getTextWidth(label);
  display.setCursor(b.x + (b.w - tw) / 2, b.y + (b.h - 19) / 2);
  display.print(label);
}

static void drawChatBackButton(DisplayDriver& display) {
  ChatBtn back_btn, unused;
  chatBottomButtons(display.width(), display.height(), back_btn, unused);
  back_btn.x = 8;
  back_btn.w = display.width() - 16;
  char back_lbl[16];
  display.translateUTF8ToBlocks(back_lbl, "Zurück", sizeof(back_lbl));
  drawChatBtn(display, back_btn, back_lbl);
}

static void drawChatBottomButtons(DisplayDriver& display, const char* action_label) {
  ChatBtn back_btn, action_btn;
  chatBottomButtons(display.width(), display.height(), back_btn, action_btn);
  char back_lbl[16];
  display.translateUTF8ToBlocks(back_lbl, "Zurück", sizeof(back_lbl));
  char action_lbl[16];
  display.translateUTF8ToBlocks(action_lbl, action_label, sizeof(action_lbl));
  drawChatBtn(display, back_btn, back_lbl);
  drawChatBtn(display, action_btn, action_lbl);
}
#endif

// Right-edge scroll track + thumb (same affordance as Discover/Recent).
static void drawListScrollCue(DisplayDriver& display, int list_y0, int list_bottom,
                              int scroll, int visible, int count) {
  if (count <= visible || list_bottom <= list_y0 + 4) return;
#ifdef RAK_WISMESHTAP
  const int track_w = 3;
  const int track_x = display.width() - 5;
#else
  const int track_w = 1;
  const int track_x = display.width() - 2;
#endif
  const int track_h = list_bottom - list_y0;
  display.setColor(UIColor::secondary_txt);
  display.fillRect(track_x, list_y0, track_w, track_h);
  int maxs = count - visible;
  int thumb_h = (track_h * visible) / count;
  if (thumb_h < 3) thumb_h = 3;
  if (thumb_h > track_h) thumb_h = track_h;
  int thumb_y = list_y0 + ((track_h - thumb_h) * scroll) / maxs;
  display.setColor(UIColor::primary_txt);
#ifdef RAK_WISMESHTAP
  display.fillRect(track_x, thumb_y, track_w + 1, thumb_h);
#else
  display.fillRect(track_x, thumb_y, 2, thumb_h);
#endif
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
  const int title_h = CHAT_TITLE_H;
  const int text_y = (title_h > 16) ? 8 : 2;

  display.setColor(UIColor::title_bkg);
  display.fillRect(0, 0, display.width(), title_h);
  display.setColor(UIColor::title_txt);
  display.setTextSize(1);
  display.drawTextCentered(display.width() / 2, text_y, "Chats");
  char tmp[16];
  snprintf(tmp, sizeof(tmp), "%d", n);
  display.setCursor(display.width() - display.getTextWidth(tmp) - 6, text_y);
  display.print(tmp);

#ifdef RAK_WISMESHTAP
  drawChatBackButton(display);
#endif

  if (n == 0) {
    display.setColor(UIColor::secondary_txt);
    display.drawTextCentered(display.width() / 2, display.height() / 2 - 12, "No chats yet");
    display.drawTextCentered(display.width() / 2, display.height() / 2 + 10, "sync via app");
    return 1000;
  }

  const int row_h = CHAT_LIST_ROW_H;
  const int visible = chatVisibleRows(chatListBottom(display.height()), row_h);
  const int list_y0 = CHAT_LIST_Y0;
  if (_sel < _scroll) _scroll = _sel;
  if (_sel >= _scroll + visible) _scroll = _sel - visible + 1;
  const bool scrollable = n > visible;
  const int scroll_gutter = scrollable ? 8 : 0;

  for (int row = 0; row < visible; row++) {
    int i = _scroll + row;
    if (i >= n) break;
    const ChatListEntry* e = store.listEntry(i);
    if (!e) break;
    int y = list_y0 + row * row_h;
    bool selected = (i == _sel);
    if (selected) {
      // White bar with black text so the highlighted chat is obvious on the black panel.
      display.setColor(UIColor::primary_txt);
      display.fillRect(0, y, display.width() - scroll_gutter, row_h);
      display.setColor(UIColor::window_bkg);
    } else {
      display.setColor(UIColor::primary_txt);
    }

    char label[40];
    const char* tag = channelTag(e->kind, e->name);
    if (e->unread > 0) {
      snprintf(label, sizeof(label), "%s%s (%u)", tag, e->name, (unsigned)e->unread);
    } else {
      snprintf(label, sizeof(label), "%s%s", tag, e->name);
    }
    char filtered[80];
    display.translateUTF8ToBlocks(filtered, label, sizeof(filtered));
#ifdef RAK_WISMESHTAP
    display.setTextSize(1);
    const int text_row_y = y + (row_h - 19) / 2;
#else
    const int text_row_y = y + ((row_h > 16) ? 3 : 0);
#endif
    display.drawTextEllipsized(8, text_row_y, display.width() - 16 - scroll_gutter, filtered);
  }

  display.setTextSize(1);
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
#ifdef RAK_WISMESHTAP
  ChatBtn back_btn, unused;
  chatBottomButtons(320, 240, back_btn, unused);
  back_btn.x = 8;
  back_btn.w = 320 - 16;
  if (chatBtnHit(back_btn, lx, ly)) {
    _task->gotoHomeScreen();
    return true;
  }
#endif
  if (ly < CHAT_TITLE_H) {
    _task->gotoHomeScreen();
    return true;
  }
  ChatStore& store = _task->chatStore();
  int n = store.listCount();
  if (n <= 0) return true;

#ifdef RAK_WISMESHTAP
  if (lx < CHAT_SIDE_L) return handleInput(KEY_PREV);
  if (lx > CHAT_SIDE_R) return handleInput(KEY_NEXT);
  const int screen_h = 240;
#else
  if (lx < 20) return handleInput(KEY_PREV);
  if (lx > 108) return handleInput(KEY_NEXT);
  const int screen_h = 64;
#endif

  const int row_h = CHAT_LIST_ROW_H;
  const int visible = chatVisibleRows(chatListBottom(screen_h), row_h);
  const int list_y0 = CHAT_LIST_Y0;
  if (ly >= list_y0 && ly < list_y0 + visible * row_h) {
    int row = (ly - list_y0) / row_h;
    int i = _scroll + row;
    if (i >= 0 && i < n) {
      // A tap opens only the already highlighted row. Other rows stay unselected.
      if (i != _sel) return true;
      return handleInput(KEY_ENTER);
    }
  }
  return false;
}

// ----- Thread -----

void ChatThreadScreen::open(uint8_t kind, const uint8_t* pubkey8, uint8_t channel_idx, const char* name) {
  _kind = kind;
  _channel_idx = channel_idx;
  _scroll = 0;
  _line_scroll = 0;
  _line_scroll_max = 0;
  if (pubkey8) memcpy(_pubkey, pubkey8, 8);
  else memset(_pubkey, 0, sizeof(_pubkey));
  _name[0] = 0;
  if (name) {
    strncpy(_name, name, sizeof(_name) - 1);
    _name[sizeof(_name) - 1] = 0;
  }
  _task->chatStore().clearUnread(kind, _pubkey, channel_idx);
}

// Draw wrapped body lines whose baseline sits inside [clip_top, clip_bottom).
static void drawWrappedBody(DisplayDriver& display, const char* text, int x, int y, int max_w,
                            int clip_top, int clip_bottom) {
  if (!text || !text[0] || max_w <= 0) return;
  char line[UI_CHAT_MSG_LEN * 2 + 1];
  int line_len = 0;
  int line_w = 0;
  auto flush = [&](int line_y) {
    line[line_len] = 0;
    if (line_y >= clip_top && line_y + CHAT_LINE_H <= clip_bottom) {
      display.setCursor(x, line_y);
      display.print(line);
    }
    line_len = 0;
    line_w = 0;
  };
  const char* p = text;
  int line_y = y;
  while (*p) {
    if (*p == '\n') {
      flush(line_y);
      line_y += CHAT_LINE_H;
      p++;
      continue;
    }
    const char* word = p;
    while (*p && *p != ' ' && *p != '\n') p++;
    char piece[UI_CHAT_MSG_LEN * 2 + 1];
    int len = (int)(p - word);
    if (len > UI_CHAT_MSG_LEN * 2) len = UI_CHAT_MSG_LEN * 2;
    memcpy(piece, word, len);
    piece[len] = 0;
    int ww = display.getTextWidth(piece);
    int space_w = (line_w > 0) ? display.getTextWidth(" ") : 0;
    if (ww > max_w) {
      if (line_w > 0) {
        flush(line_y);
        line_y += CHAT_LINE_H;
      }
      for (int i = 0; piece[i]; i++) {
        char one[2] = { piece[i], 0 };
        int cw = display.getTextWidth(one);
        if (line_w > 0 && line_w + cw > max_w) {
          flush(line_y);
          line_y += CHAT_LINE_H;
        }
        if (line_len + 1 < (int)sizeof(line)) line[line_len++] = piece[i];
        line_w += cw;
      }
    } else if (line_w > 0 && line_w + space_w + ww > max_w) {
      flush(line_y);
      line_y += CHAT_LINE_H;
      memcpy(line, piece, len);
      line_len = len;
      line_w = ww;
    } else {
      if (line_w > 0 && line_len + 1 < (int)sizeof(line)) line[line_len++] = ' ';
      if (line_len + len < (int)sizeof(line)) {
        memcpy(line + line_len, piece, len);
        line_len += len;
      }
      line_w += space_w + ww;
    }
    if (*p == ' ') p++;
  }
  if (line_len > 0 || line_y == y) flush(line_y);
}

int ChatThreadScreen::render(DisplayDriver& display) {
  static ChatMsg buf[UI_CHAT_HISTORY];
  int n = _task->chatStore().collectThread(_kind, _pubkey, _channel_idx, buf, UI_CHAT_HISTORY);
  const int title_h = CHAT_TITLE_H;
  const int text_y = (title_h > 16) ? 8 : 2;

  display.setColor(UIColor::title_bkg);
  display.fillRect(0, 0, display.width(), title_h);
  display.setColor(UIColor::title_txt);
  display.setTextSize(1);
  char title[36];
  snprintf(title, sizeof(title), "%s%s", channelTag(_kind, _name), _name);
  char filtered[72];
  display.translateUTF8ToBlocks(filtered, title, sizeof(filtered));
  display.drawTextEllipsized(4, text_y, display.width() - 8, filtered);

#ifdef RAK_WISMESHTAP
  drawChatBottomButtons(display, "Schreiben");
#endif

  if (n == 0) {
    display.setColor(UIColor::secondary_txt);
    display.drawTextCentered(display.width() / 2, display.height() / 2 - 8, "No messages");
    return 800;
  }

  const int list_y0 = CHAT_LIST_Y0;
  const int content_bottom = chatListBottom(display.height());
  const int content_h = content_bottom - list_y0;
  display.setTextSize(1);

  // Width is settled after we know whether the scroll cue needs a gutter.
  int bubble_w = display.width() - 8;
  int text_w = threadBubbleInnerW(bubble_w);

  int heights[UI_CHAT_HISTORY];
  for (int i = 0; i < n; i++) {
    heights[i] = threadBlockHeight(display, _task, buf[i], text_w);
  }

  if (_scroll > n - 1) _scroll = n - 1;
  if (_scroll < 0) _scroll = 0;

  // buf[0] is newest. _scroll is the newest message kept at the bottom of the window.
  int last = _scroll;  // oldest message index that still fits
  int total = 0;
  for (int i = _scroll; i < n; i++) {
    if (i > _scroll && total + heights[i] > content_h) break;
    total += heights[i];
    last = i;
  }
  const bool scrollable = (_scroll > 0) || (last < n - 1);
  if (scrollable) {
    bubble_w = display.width() - 12;
    text_w = threadBubbleInnerW(bubble_w);
    total = 0;
    last = _scroll;
    for (int i = 0; i < n; i++) {
      heights[i] = threadBlockHeight(display, _task, buf[i], text_w);
    }
    for (int i = _scroll; i < n; i++) {
      if (i > _scroll && total + heights[i] > content_h) break;
      total += heights[i];
      last = i;
    }
  }

  // A bubble taller than the thread area is shown alone and scrolled by line.
  const bool tall = heights[_scroll] > content_h;
  if (tall) {
    last = _scroll;
    total = heights[_scroll];
    int max_line = total - content_h;
    if (max_line < 0) max_line = 0;
    if (_line_scroll > max_line) _line_scroll = max_line;
    if (_line_scroll < 0) _line_scroll = 0;
    _line_scroll_max = max_line;
  } else {
    _line_scroll = 0;
    _line_scroll_max = 0;
  }

  // Start the first bubble just under the title. Short threads used to sit on
  // the bottom edge, which left a large empty gap under the title.
  int y = list_y0;
  if (tall) y = list_y0 - _line_scroll;

  // Older messages above, newer below. Full-width bubbles, not left/right aligned.
  for (int i = last; i >= _scroll; i--) {
    const ChatMsg& m = buf[i];
    char sender[32];
    const char* body = m.text;
    threadSenderAndBody(_task, m, sender, sizeof(sender), body);
    char sender_f[64];
    display.translateUTF8ToBlocks(sender_f, sender, sizeof(sender_f));
    char body_f[UI_CHAT_MSG_LEN * 2 + 1];
    display.setTextSize(1);
    display.translateUTF8ToBlocks(body_f, body, sizeof(body_f));
    int body_lines = wrappedLineCount(display, body_f, text_w);
    if (body_lines < 1) body_lines = 1;
    const int bubble_h = CHAT_BUBBLE_PAD + CHAT_META_H + 2 + body_lines * CHAT_LINE_H + CHAT_BUBBLE_PAD;

    display.setColor(UIColor::primary_txt);
    if (!tall) {
      display.drawRoundRect(4, y, bubble_w, bubble_h, CHAT_BUBBLE_R);
    } else {
      // Keep the outline inside the thread area so it does not cover the buttons.
      int top = y < list_y0 ? list_y0 : y;
      int bot = y + bubble_h;
      if (bot > content_bottom) bot = content_bottom;
      if (bot > top) display.drawRect(4, top, bubble_w, bot - top);
    }

    char time_s[8];
    const bool have_time = formatMsgTime(_task, m.timestamp, time_s, sizeof(time_s));
    display.setTextSize(0);
    int time_w = have_time ? display.getTextWidth(time_s) : 0;
    const int name_w = text_w - (have_time ? time_w + 6 : 0);
    const int meta_y = y + CHAT_BUBBLE_PAD;
    if (!tall || (meta_y >= list_y0 && meta_y + CHAT_META_H <= content_bottom)) {
      display.drawTextEllipsized(4 + CHAT_BUBBLE_PAD, meta_y, name_w > 8 ? name_w : text_w, sender_f);
      if (have_time) {
        display.setCursor(4 + bubble_w - CHAT_BUBBLE_PAD - time_w, meta_y);
        display.print(time_s);
      }
    }

    display.setTextSize(1);
    const int body_y = y + CHAT_BUBBLE_PAD + CHAT_META_H + 2;
    if (!tall) {
      display.setCursor(4 + CHAT_BUBBLE_PAD, body_y);
      display.printWordWrap(body_f, text_w);
    } else {
      drawWrappedBody(display, body_f, 4 + CHAT_BUBBLE_PAD, body_y, text_w, list_y0, content_bottom);
    }
    y += bubble_h + CHAT_BUBBLE_GAP;
  }

  int max_scroll = (n > 1) ? (n - 1) : 0;
  drawListScrollCue(display, list_y0, content_bottom,
                    max_scroll - _scroll, last - _scroll + 1, n);
  return 600;
}

bool ChatThreadScreen::handleInput(char c) {
  if (c == KEY_CANCEL || c == KEY_HOME) {
    _task->openChatsList();
    return true;
  }
  if (c == KEY_PREV || c == KEY_LEFT || c == KEY_UP) {
    if (_line_scroll < _line_scroll_max) {
      _line_scroll += CHAT_LINE_H;
      if (_line_scroll > _line_scroll_max) _line_scroll = _line_scroll_max;
      return true;
    }
    _scroll++;
    _line_scroll = 0;
    return true;
  }
  if (c == KEY_NEXT || c == KEY_RIGHT || c == KEY_DOWN) {
    if (_line_scroll > 0) {
      _line_scroll -= CHAT_LINE_H;
      if (_line_scroll < 0) _line_scroll = 0;
      return true;
    }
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
#ifdef RAK_WISMESHTAP
  ChatBtn back_btn, write_btn;
  chatBottomButtons(320, 240, back_btn, write_btn);
  if (chatBtnHit(back_btn, lx, ly)) {
    _task->openChatsList();
    return true;
  }
  if (chatBtnHit(write_btn, lx, ly)) {
    _task->openChatCompose();
    return true;
  }
#endif
  if (ly < CHAT_TITLE_H) {
    _task->openChatsList();
    return true;
  }
#ifdef RAK_WISMESHTAP
  if (ly >= chatListBottom(240)) return true;
  if (lx < CHAT_SIDE_L) return handleInput(KEY_PREV);  // older
  if (lx > CHAT_SIDE_R) return handleInput(KEY_NEXT); // newer
  return true;
#else
  if (lx < 24) return handleInput(KEY_PREV);  // older
  if (lx > 104) return handleInput(KEY_NEXT); // newer
  if (ly >= 14 && ly <= 55) {
    _task->openChatCompose();
    return true;
  }
#endif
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
