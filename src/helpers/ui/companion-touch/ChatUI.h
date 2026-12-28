#pragma once

#if defined(UI_HAS_TOUCH) && UI_HAS_TOUCH

#include "ChatStore.h"
#include "VirtualKeyboard.h"
#include "TapUIScreen.h"
#include <string.h>

class UITask;

class ChatsListScreen : public TapUIScreen {
  UITask* _task;
  int _sel;
  int _scroll;

public:
  explicit ChatsListScreen(UITask* task) : _task(task), _sel(0), _scroll(0) {}
  void open();
  int render(DisplayDriver& display) override;
  bool handleInput(char c) override;
  bool handleTap(int16_t lx, int16_t ly) override;
};

class ChatThreadScreen : public TapUIScreen {
  UITask* _task;
  uint8_t _kind;
  uint8_t _channel_idx;
  uint8_t _pubkey[8];
  char _name[UI_CHAT_NAME_LEN];
  int _scroll; // offset into newest-first thread
  int _line_scroll; // pixels into a bubble taller than the thread area
  int _line_scroll_max;

public:
  explicit ChatThreadScreen(UITask* task)
      : _task(task), _kind(CHAT_KIND_DM), _channel_idx(0), _scroll(0), _line_scroll(0), _line_scroll_max(0) {
    memset(_pubkey, 0, sizeof(_pubkey));
    _name[0] = 0;
  }
  void open(uint8_t kind, const uint8_t* pubkey8, uint8_t channel_idx, const char* name);
  uint8_t kind() const { return _kind; }
  uint8_t channelIdx() const { return _channel_idx; }
  const uint8_t* pubkey() const { return _pubkey; }
  const char* name() const { return _name; }
  int render(DisplayDriver& display) override;
  bool handleInput(char c) override;
  bool handleTap(int16_t lx, int16_t ly) override;
};

class ChatComposeScreen : public TapUIScreen {
  UITask* _task;
  VirtualKeyboard _kb;

public:
  explicit ChatComposeScreen(UITask* task) : _task(task) {}
  void open(const char* peer_name);
  int render(DisplayDriver& display) override;
  bool handleInput(char c) override;
  bool handleTap(int16_t lx, int16_t ly) override;
};

#endif // UI_HAS_TOUCH
