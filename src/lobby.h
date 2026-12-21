// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart
//
// lobby.h -- the FujiNet game lobby's list of rooms, as its read API gives it.
//
// Written from the lobby's public documentation (its /docs page and the
// fujinet-lobby README) and its live answers, not from its code.
//
//   GET https://lobby.fujinet.online/view?bin=1&platform=coleco&pagesize=N&offset=O
//
// answers 200 with a 3-byte header (how many records, then two bytes kept
// for later) and that many records of 189 bytes each, in the lobby's own
// order (one game's rooms together). Past the last room, or with no rooms
// for the platform at all, it answers 404 (with a JSON message, which the
// Wi-Fi adapter doesn't pass on). A record:
//
//   offset  size  field
//        0     1  the game's registered number (its app key, 1-255)
//        1    17  the game's name, NUL padded
//       18    33  the room's (server's) name, NUL padded
//       51    65  the server's URL, NUL padded: where the game client connects
//      116    65  the game client's URL for the platform (tnfs://...), NUL padded
//      181     3  the region ("us"), NUL padded
//      184     1  1 online, 0 offline
//      185     1  players in the room now
//      186     1  most players the room takes
//      187     2  always 0 (bin=1 keeps it for the time since the last ping)
//
// Plain C, no Pico headers: the plugin and the host tests share it.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define LOBBY_HOST     "lobby.fujinet.online"
#define LOBBY_PLATFORM "coleco"
#define LOBBY_HEAD     3                        // count, then two bytes kept for later
#define LOBBY_REC      189                      // one record of bin=1
#define LOBBY_PAGE     12                       // rooms on a page of the screen
#define LOBBY_ASK      (LOBBY_PAGE + 1)         // asked for: the one more says a next page is there
#define LOBBY_BODY_MAX (LOBBY_HEAD + LOBBY_ASK * LOBBY_REC)

typedef struct {
    uint8_t appkey;                             // the game's registered number
    bool online;
    uint8_t players, max;
    char game[17];                              // printable ASCII, '?' for anything else
    char server[33];                            // the room's name
    char server_url[65];
    char client_url[65];
    char region[3];
} lobby_room_t;

typedef struct {
    uint16_t offset;                            // the first room's place in the whole list (0 the first)
    uint8_t n;                                  // rooms on this page, up to LOBBY_PAGE
    bool more;                                  // the lobby has more after these
    lobby_room_t room[LOBBY_PAGE];
} lobby_page_t;

// The page's URL: LOBBY_ASK rooms from offset. The length, or -1 if it
// didn't fit.
int lobby_url(char *buf, size_t max, unsigned offset);

enum {
    LOBBY_OK = 0,
    LOBBY_E_SHORT = -1,                         // shorter than the header
    LOBBY_E_COUNT = -2,                         // no rooms, or more than were asked for
    LOBBY_E_SIZE = -3,                          // not the header and count whole records
};
// A 200 answer into page (offset is the one asked for). LOBBY_OK, or why it
// isn't a page; page is left empty then.
int lobby_parse(const uint8_t *body, size_t n, unsigned offset, lobby_page_t *page);

enum { LOBBY_ROOM_OPEN, LOBBY_ROOM_FULL, LOBBY_ROOM_OFFLINE };
int lobby_room_state(const lobby_room_t *r);
const char *lobby_state_word(int state);        // "Open", "Full", "Closed" (offline)

// The same room in another page (after a refresh): its index, or -1. A room
// is its game's number and its server's URL.
int lobby_find(const lobby_page_t *page, const lobby_room_t *r);

// The host of a URL ("tnfs://apps.irata.online/x/y.col": "apps.irata.online")
// and its last part ("y.col"), into buf: the length, or -1.
int lobby_url_host(const char *url, char *buf, size_t max);
int lobby_url_file(const char *url, char *buf, size_t max);
