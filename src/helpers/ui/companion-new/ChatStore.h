#pragma once

#include <Arduino.h>
#include <string.h>
#include <helpers/BaseChatMesh.h>
#include <helpers/ContactInfo.h>
#include <helpers/ChannelDetails.h>

// RAM-aware on-device chat buffers (nRF52840 companion).
#ifndef UI_CHAT_HISTORY
  #define UI_CHAT_HISTORY 12
#endif
#ifndef UI_CHAT_MSG_LEN
  // Full mesh text is MAX_TEXT_LEN (160), including a channel "name: " prefix.
  #define UI_CHAT_MSG_LEN 161
#endif
#ifndef UI_CHAT_LIST_SIZE
  #define UI_CHAT_LIST_SIZE 8
#endif
#ifndef UI_CHAT_NAME_LEN
  #define UI_CHAT_NAME_LEN 20
#endif
#ifndef UI_CHAT_PREVIEW_LEN
  #define UI_CHAT_PREVIEW_LEN 28
#endif

enum ChatKind : uint8_t { CHAT_KIND_DM = 0, CHAT_KIND_CHANNEL = 1 };

struct ChatMsg {
  uint32_t timestamp;
  uint8_t kind;
  uint8_t channel_idx;
  uint8_t pubkey_prefix[8];
  char name[UI_CHAT_NAME_LEN];
  char text[UI_CHAT_MSG_LEN];
  bool outgoing;
};

struct ChatListEntry {
  uint8_t kind;
  uint8_t channel_idx;
  uint8_t pubkey_prefix[8];
  char name[UI_CHAT_NAME_LEN];
  char preview[UI_CHAT_PREVIEW_LEN];
  uint32_t last_ts;
  uint8_t unread;
};

/**
 * Tiny in-RAM conversation index for companion-new.
 * Not a full message DB — ring of recent lines + derived chat list.
 */
class ChatStore {
  ChatMsg _msgs[UI_CHAT_HISTORY];
  int _head;   // index of newest
  int _count;

  ChatListEntry _list[UI_CHAT_LIST_SIZE];
  int _list_count;

  static void copyTrunc(char* dest, size_t dest_sz, const char* src) {
    if (!dest_sz) return;
    if (!src) { dest[0] = 0; return; }
    size_t n = 0;
    while (src[n] && n + 1 < dest_sz) n++;
    // If the cut lands inside a UTF-8 sequence, drop the partial character.
    if (src[n] != 0) {
      size_t i = 0;
      size_t good = 0;
      while (i < n) {
        unsigned char c = (unsigned char)src[i];
        size_t need = 1;
        if (c >= 0xC0 && c < 0xE0) need = 2;
        else if (c >= 0xE0 && c < 0xF0) need = 3;
        else if (c >= 0xF0 && c < 0xF8) need = 4;
        if (i + need > n) break;
        i += need;
        good = i;
      }
      n = good;
    }
    memcpy(dest, src, n);
    dest[n] = 0;
  }

  bool sameChat(const ChatMsg& m, uint8_t kind, const uint8_t* pubkey8, uint8_t channel_idx) const {
    if (m.kind != kind) return false;
    if (kind == CHAT_KIND_CHANNEL) return m.channel_idx == channel_idx;
    return memcmp(m.pubkey_prefix, pubkey8, 8) == 0;
  }

  int findListIdx(uint8_t kind, const uint8_t* pubkey8, uint8_t channel_idx) const {
    for (int i = 0; i < _list_count; i++) {
      if (_list[i].kind != kind) continue;
      if (kind == CHAT_KIND_CHANNEL) {
        if (_list[i].channel_idx == channel_idx) return i;
      } else if (memcmp(_list[i].pubkey_prefix, pubkey8, 8) == 0) {
        return i;
      }
    }
    return -1;
  }

  void bumpList(uint8_t kind, const uint8_t* pubkey8, uint8_t channel_idx,
                const char* name, const char* text, uint32_t ts, bool incoming) {
    int idx = findListIdx(kind, pubkey8, channel_idx);
    ChatListEntry entry;
    memset(&entry, 0, sizeof(entry));
    entry.kind = kind;
    entry.channel_idx = channel_idx;
    if (kind == CHAT_KIND_DM && pubkey8) memcpy(entry.pubkey_prefix, pubkey8, 8);
    copyTrunc(entry.name, sizeof(entry.name), name);
    copyTrunc(entry.preview, sizeof(entry.preview), text);
    entry.last_ts = ts;
    entry.unread = (idx >= 0) ? _list[idx].unread : 0;
    if (incoming) {
      if (entry.unread < 255) entry.unread++;
    }

    if (idx < 0) {
      // Insert at front; drop oldest if full
      if (_list_count < UI_CHAT_LIST_SIZE) _list_count++;
      for (int i = _list_count - 1; i > 0; i--) _list[i] = _list[i - 1];
      _list[0] = entry;
    } else {
      // Move to front
      for (int i = idx; i > 0; i--) _list[i] = _list[i - 1];
      _list[0] = entry;
    }
  }

public:
  ChatStore() : _head(UI_CHAT_HISTORY - 1), _count(0), _list_count(0) {
    memset(_msgs, 0, sizeof(_msgs));
    memset(_list, 0, sizeof(_list));
  }

  void addDm(const uint8_t* pubkey, const char* name, const char* text, uint32_t ts, bool outgoing) {
    _head = (_head + 1) % UI_CHAT_HISTORY;
    if (_count < UI_CHAT_HISTORY) _count++;
    ChatMsg& m = _msgs[_head];
    memset(&m, 0, sizeof(m));
    m.timestamp = ts;
    m.kind = CHAT_KIND_DM;
    m.channel_idx = 0;
    if (pubkey) memcpy(m.pubkey_prefix, pubkey, 8);
    copyTrunc(m.name, sizeof(m.name), name);
    copyTrunc(m.text, sizeof(m.text), text);
    m.outgoing = outgoing;
    bumpList(CHAT_KIND_DM, m.pubkey_prefix, 0, name, text, ts, !outgoing);
  }

  void addChannel(uint8_t channel_idx, const char* name, const char* text, uint32_t ts, bool outgoing) {
    _head = (_head + 1) % UI_CHAT_HISTORY;
    if (_count < UI_CHAT_HISTORY) _count++;
    ChatMsg& m = _msgs[_head];
    memset(&m, 0, sizeof(m));
    m.timestamp = ts;
    m.kind = CHAT_KIND_CHANNEL;
    m.channel_idx = channel_idx;
    copyTrunc(m.name, sizeof(m.name), name);
    copyTrunc(m.text, sizeof(m.text), text);
    m.outgoing = outgoing;
    bumpList(CHAT_KIND_CHANNEL, nullptr, channel_idx, name, text, ts, !outgoing);
  }

  void clearUnread(uint8_t kind, const uint8_t* pubkey8, uint8_t channel_idx) {
    int idx = findListIdx(kind, pubkey8, channel_idx);
    if (idx >= 0) _list[idx].unread = 0;
  }

  int listCount() const { return _list_count; }
  const ChatListEntry* listEntry(int i) const {
    if (i < 0 || i >= _list_count) return nullptr;
    return &_list[i];
  }

  int msgCount() const { return _count; }

  // newest-first walk; returns false when exhausted
  bool getMsgNewestFirst(int n, ChatMsg& out) const {
    if (n < 0 || n >= _count) return false;
    int idx = (_head - n + UI_CHAT_HISTORY * 4) % UI_CHAT_HISTORY;
    out = _msgs[idx];
    return true;
  }

  // Collect thread messages newest-first into dest[0..max-1]; returns count
  int collectThread(uint8_t kind, const uint8_t* pubkey8, uint8_t channel_idx,
                    ChatMsg* dest, int max_n) const {
    int n = 0;
    for (int i = 0; i < _count && n < max_n; i++) {
      ChatMsg m;
      if (!getMsgNewestFirst(i, m)) break;
      if (!sameChat(m, kind, pubkey8, channel_idx)) continue;
      dest[n++] = m;
    }
    return n;
  }

  /**
   * Ensure list has something useful even before RX: seed channels + recent contacts.
   * Does not wipe existing conversation rows.
   */
  void seedFromMesh(BaseChatMesh* mesh) {
    if (!mesh) return;

#ifdef MAX_GROUP_CHANNELS
    // Named channels
    for (int i = 0; i < MAX_GROUP_CHANNELS && _list_count < UI_CHAT_LIST_SIZE; i++) {
      ChannelDetails ch;
      if (!mesh->getChannel(i, ch)) continue;
      if (ch.name[0] == 0) continue;
      if (findListIdx(CHAT_KIND_CHANNEL, nullptr, (uint8_t)i) >= 0) continue;
      ChatListEntry e;
      memset(&e, 0, sizeof(e));
      e.kind = CHAT_KIND_CHANNEL;
      e.channel_idx = (uint8_t)i;
      copyTrunc(e.name, sizeof(e.name), ch.name);
      copyTrunc(e.preview, sizeof(e.preview), "(channel)");
      _list[_list_count++] = e;
    }
#endif

    // Recent contacts by last_advert_timestamp
    class SeedVisitor : public ContactVisitor {
      ChatStore* store;
      BaseChatMesh* mesh;
    public:
      SeedVisitor(ChatStore* s, BaseChatMesh* m) : store(s), mesh(m) {}
      void onContactVisit(const ContactInfo& contact) override {
        (void)mesh;
        if (store->_list_count >= UI_CHAT_LIST_SIZE) return;
        if (contact.isEmptySlot() || contact.name[0] == 0) return;
        if (store->findListIdx(CHAT_KIND_DM, contact.id.pub_key, 0) >= 0) return;
        ChatListEntry e;
        memset(&e, 0, sizeof(e));
        e.kind = CHAT_KIND_DM;
        memcpy(e.pubkey_prefix, contact.id.pub_key, 8);
        copyTrunc(e.name, sizeof(e.name), contact.name);
        copyTrunc(e.preview, sizeof(e.preview), "(contact)");
        e.last_ts = contact.last_advert_timestamp;
        store->_list[store->_list_count++] = e;
      }
    } visitor(this, mesh);
    mesh->scanRecentContacts(UI_CHAT_LIST_SIZE, &visitor);
  }
};
