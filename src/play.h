// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart
//
// play.h -- what Play on a room takes, worked out before anything is
// fetched: the room's game (its client, a ColecoVision FujiNet game on a
// TNFS server), where it goes on the card, and whether a file is one.
// go.h does the fetching and the starting.
//
// The SDK README's "FujiNet" section has the rules this follows: the
// clients in /FujiNet/ColecoVision, a temporary name while one is fetched,
// and a FujiNet game is 32K, or 32K and 1 to 12 more pages of 8K, with
// "FUJI" at $7CFC. The player's name is 2 to 8 characters, A-Z and 0-9
// (cvappkey.h).
//
// Plain C, no Pico headers: the plugin and the host tests share it.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "lobby.h"

#define PLAY_DIR       "/FujiNet/ColecoVision"     // the clients, as a lobby keeps them
#define PLAY_SIZE_MIN  32768u                      // a FujiNet game: 32K...
#define PLAY_PAGE      8192u                       // ...and up to 12 more pages of 8K
#define PLAY_SIZE_MAX  (PLAY_SIZE_MIN + 12u * PLAY_PAGE)
#define PLAY_FUJI_AT   0x7CFCu                     // "FUJI": the game plays in FujiNet mode
#define PLAY_FUJI_SECTOR (PLAY_FUJI_AT / 512u)
#define PLAY_NAME_MIN  2
#define PLAY_NAME_MAX  8
#define PLAY_KEY_MAX   64                          // an app key's bytes (cvappkey.h's CVAK_MAX)

typedef struct {
    char host[64];                  // the client's TNFS server ("apps.irata.online")
    char file[48];                  // its file's name ("fujiblst.col")
    char path[80];                  // where it goes: PLAY_DIR "/" file
    char temp[48];                  // its name while it is fetched ("fujiblst.new")
} play_plan_t;

enum {
    PLAY_OK = 0,
    PLAY_E_OFFLINE = -1,            // the room is offline
    PLAY_E_FULL = -2,               // the room is full
    PLAY_E_NO_CLIENT = -3,          // the lobby has no client for the ColecoVision
    PLAY_E_NOT_TNFS = -4,           // the client isn't on a TNFS server
    PLAY_E_FILE = -5,               // its name won't do on the card, or isn't a cartridge's (.col, .rom)
    PLAY_E_SERVER = -6,             // no server URL, or longer than an app key holds
    PLAY_E_GAME = -7,               // the game's number is 0
};

// The plan for a room: PLAY_OK, or why it can't be played. *p is filled as
// far as it got.
int play_plan(const lobby_room_t *r, play_plan_t *p);

// Plain words for play_plan's answers, under 80 characters.
const char *play_words(int why);

// A FujiNet game's size: 32K, or 32K and 1 to 12 pages of 8K.
bool play_size_ok(uint32_t size);

// The file's first sector holds a ColecoVision cartridge's header (AA 55 or
// 55 AA), and the one with $7CFC (PLAY_FUJI_SECTOR) has "FUJI" there.
bool play_header_ok(const uint8_t sec0[512]);
bool play_fuji_ok(const uint8_t sec62[512]);

// ---- the player's name ------------------------------------------------------------------
// A name being typed: up to PLAY_NAME_MAX characters, A-Z and 0-9, and the
// place being changed (0 to len, and never past the last place).
typedef struct {
    char s[PLAY_NAME_MAX + 1];
    int len, at;
} play_name_t;

// From an app key's bytes: kept as far as they are A-Z and 0-9 (a-z made
// capitals), at most PLAY_NAME_MAX.
void play_name_from(play_name_t *n, const uint8_t *key, int len);
bool play_name_ok(const play_name_t *n);         // 2 to 8 characters

// Typing (a keyboard): c goes in at the place (a-z as A-Z). False if it
// didn't (not a letter or digit, or the name is full).
bool play_name_type(play_name_t *n, char c);
void play_name_back(play_name_t *n);             // Backspace: the one before the place goes
void play_name_delete(play_name_t *n);           // the one at the place goes
// The controller: step the character at the place through A-Z then 0-9
// (dir +1 or -1); at the empty place after the name, a new one starts at A
// (or 9 going down). Left and right move the place.
void play_name_step(play_name_t *n, int dir);
void play_name_move(play_name_t *n, int dir);
