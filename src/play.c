// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart
//
// play.c -- Play on a room, before anything is fetched (play.h).
#include "play.h"

#include <stdio.h>
#include <string.h>

static int lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }

static bool ends_with(const char *s, const char *end) {
    const size_t n = strlen(s), k = strlen(end);
    if (n < k) return false;
    for (size_t i = 0; i < k; i++)
        if (lower((unsigned char)s[n - k + i]) != end[i]) return false;
    return true;
}

// a name that is safe as a file on the card: letters, digits and a few
// marks, not starting with a dot
static bool card_name(const char *s) {
    if (!*s || *s == '.') return false;
    for (; *s; s++) {
        const char c = *s;
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || strchr("._-()[] ", c)))
            return false;
    }
    return true;
}

int play_plan(const lobby_room_t *r, play_plan_t *p) {
    memset(p, 0, sizeof *p);
    if (!r->appkey) return PLAY_E_GAME;
    if (!r->client_url[0]) return PLAY_E_NO_CLIENT;
    if (strncmp(r->client_url, "tnfs://", 7) && strncmp(r->client_url, "TNFS://", 7)) return PLAY_E_NOT_TNFS;
    if (lobby_url_host(r->client_url, p->host, sizeof p->host) < 0) return PLAY_E_NOT_TNFS;
    if (lobby_url_file(r->client_url, p->file, sizeof p->file) < 0 || strlen(p->file) < 5 || !card_name(p->file) ||
        !(ends_with(p->file, ".col") || ends_with(p->file, ".rom")))
        return PLAY_E_FILE;
    snprintf(p->path, sizeof p->path, "%s/%s", PLAY_DIR, p->file);
    snprintf(p->temp, sizeof p->temp, "%.*s.new", (int)strlen(p->file) - 4, p->file);
    if (!r->server_url[0] || strlen(r->server_url) > PLAY_KEY_MAX) return PLAY_E_SERVER;
    const int state = lobby_room_state(r);
    if (state == LOBBY_ROOM_OFFLINE) return PLAY_E_OFFLINE;
    if (state == LOBBY_ROOM_FULL) return PLAY_E_FULL;
    return PLAY_OK;
}

const char *play_words(int why) {
    switch (why) {
    case PLAY_OK: return "";
    case PLAY_E_OFFLINE: return "This room is offline. Pick another one.";
    case PLAY_E_FULL: return "This room is full. Pick another one.";
    case PLAY_E_NO_CLIENT: return "This game has no ColecoVision version in the lobby.";
    case PLAY_E_NOT_TNFS: return "This game's file isn't somewhere Game Lobby can get it.";
    case PLAY_E_FILE: return "This game's file isn't a ColecoVision cartridge.";
    case PLAY_E_SERVER: return "This room's address is too long for the game.";
    case PLAY_E_GAME: return "This game has no number in the lobby.";
    default: return "This room can't be played.";
    }
}

bool play_size_ok(uint32_t size) {
    return size >= PLAY_SIZE_MIN && size <= PLAY_SIZE_MAX && (size - PLAY_SIZE_MIN) % PLAY_PAGE == 0;
}

bool play_header_ok(const uint8_t sec0[512]) {
    return (sec0[0] == 0xAA && sec0[1] == 0x55) || (sec0[0] == 0x55 && sec0[1] == 0xAA);
}

bool play_fuji_ok(const uint8_t sec62[512]) { return !memcmp(sec62 + (PLAY_FUJI_AT % 512u), "FUJI", 4); }

// ---- the player's name ------------------------------------------------------------------
static char name_char(char c) {
    if (c >= 'a' && c <= 'z') return (char)(c - 32);
    return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ? c : 0;
}

// the place stays on the name, or on the empty place after it (none past
// the last place)
static void name_fix(play_name_t *n) {
    n->s[n->len] = 0;
    const int last = n->len < PLAY_NAME_MAX ? n->len : PLAY_NAME_MAX - 1;
    if (n->at > last) n->at = last;
    if (n->at < 0) n->at = 0;
}

void play_name_from(play_name_t *n, const uint8_t *key, int len) {
    memset(n, 0, sizeof *n);
    for (int i = 0; i < len && n->len < PLAY_NAME_MAX; i++) {
        const char c = name_char((char)key[i]);
        if (!c) break;
        n->s[n->len++] = c;
    }
    n->at = n->len;
    name_fix(n);
}

bool play_name_ok(const play_name_t *n) { return n->len >= PLAY_NAME_MIN && n->len <= PLAY_NAME_MAX; }

bool play_name_type(play_name_t *n, char c) {
    c = name_char(c);
    if (!c || n->len >= PLAY_NAME_MAX) return false;
    memmove(n->s + n->at + 1, n->s + n->at, (size_t)(n->len - n->at));
    n->s[n->at++] = c;
    n->len++;
    name_fix(n);
    return true;
}

void play_name_back(play_name_t *n) {
    // (on a full name's last character, that is the one that goes)
    if (n->len == PLAY_NAME_MAX && n->at == PLAY_NAME_MAX - 1) {
        n->len--;
        name_fix(n);
        return;
    }
    if (n->at == 0) return;
    memmove(n->s + n->at - 1, n->s + n->at, (size_t)(n->len - n->at));
    n->at--;
    n->len--;
    name_fix(n);
}

void play_name_delete(play_name_t *n) {
    if (n->at >= n->len) return;
    memmove(n->s + n->at, n->s + n->at + 1, (size_t)(n->len - n->at - 1));
    n->len--;
    name_fix(n);
}

void play_name_step(play_name_t *n, int dir) {
    static const char set[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
    const int k = (int)sizeof set - 1;
    if (n->at >= n->len) {                      // the empty place: a new character
        if (n->len >= PLAY_NAME_MAX) return;
        n->s[n->len++] = dir > 0 ? 'A' : '9';
        name_fix(n);
        return;
    }
    const char *p = strchr(set, n->s[n->at]);
    int i = p ? (int)(p - set) : 0;
    i = (i + (dir > 0 ? 1 : k - 1)) % k;
    n->s[n->at] = set[i];
}

void play_name_move(play_name_t *n, int dir) {
    n->at += dir > 0 ? 1 : -1;
    name_fix(n);
}
