// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart
//
// play.c -- Play on a room (play.h says what it takes).
#include "play.h"

#include <stdio.h>
#include <string.h>

#include "appkey.h"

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
    if (lobby_url_file(r->client_url, p->client_name, sizeof p->client_name) < 0 || !card_name(p->client_name) ||
        !(ends_with(p->client_name, ".col") || ends_with(p->client_name, ".rom")))
        return PLAY_E_FILE;
    snprintf(p->client_path, sizeof p->client_path, "%s/%s", PLAY_CLIENT_DIR, p->client_name);
    appkey_name(p->server_key, sizeof p->server_key, PLAY_CREATOR, PLAY_APP, r->appkey);
    appkey_name(p->name_key, sizeof p->name_key, PLAY_CREATOR, PLAY_APP, PLAY_KEY_NAME);
    if (!r->server_url[0] || strlen(r->server_url) > APPKEY_MAX) return PLAY_E_SERVER;
    const int state = lobby_room_state(r);
    if (state == LOBBY_ROOM_OFFLINE) return PLAY_E_OFFLINE;
    if (state == LOBBY_ROOM_FULL) return PLAY_E_FULL;
    return PLAY_OK;
}

int play_start(const lobby_room_t *r) {
    play_plan_t p;
    const int why = play_plan(r, &p);
    if (why != PLAY_OK) return why;
    // Steps 1, 2 and 4 (play.h) need the kit's TNFS calls and a way to ask
    // the menu to start a file. Step 3 is appkey_write(), into
    // PLAY_KEYS_DIR: p.name_key with PLAY_NAME (keep_old), then
    // p.server_key with r->server_url.
    return PLAY_E_KIT;
}

const char *play_words(int why) {
    switch (why) {
    case PLAY_OK: return "Starting the game.";
    case PLAY_E_OFFLINE: return "This room is offline. Pick another one.";
    case PLAY_E_FULL: return "This room is full. Pick another one.";
    case PLAY_E_NO_CLIENT: return "This game has no ColecoVision version in the lobby.";
    case PLAY_E_NOT_TNFS: return "This game's file isn't somewhere Game Lobby can get it.";
    case PLAY_E_FILE: return "This game's file isn't a ColecoVision cartridge.";
    case PLAY_E_SERVER: return "This room's address is too long for the game.";
    case PLAY_E_GAME: return "This game has no number in the lobby.";
    case PLAY_E_KIT: return "Playing from the lobby comes in a later version of Game Lobby.";
    default: return "This room can't be played.";
    }
}
