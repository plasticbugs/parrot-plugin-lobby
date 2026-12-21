// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart
//
// store.h -- the game clients Game Lobby keeps on the card, and what their
// TNFS server said about each when it was fetched (its size and time), so
// a client is fetched again only when the server has a new one (the SDK
// README's "FujiNet": "Keep the size and time from cvnet_stat() to fetch
// again only when they change").
//
// Game Lobby's save, /PLUGINS/LOBBY.SAV, holds them: 1024 bytes, two
// copies of one sector, each with a count and a CRC. A change goes over the
// older copy, and the newer one that checks out is the one read, so a power
// cut during a write loses at most that change (docs/features.md, "Saves").
//
//   offset  size  in each 512-byte copy
//        0     8  "GLOBBY01"
//        8     4  the count: one more at each write (little-endian)
//       12     4  CRC-32 of bytes 0-511 with these 4 bytes 0
//       16   480  STORE_N entries of 32 bytes: the file's name (24 bytes, NUL
//                 padded; an empty name is a free entry), its size and its
//                 time (Unix), 4 bytes each, little-endian
//
// Plain C on fsro (../sdplayer/fsro.h): the plugin and the host tests share it.
#pragma once
#include <stdbool.h>
#include <stdint.h>

#include "../sdplayer/fsro.h"

#define STORE_DIR   "/PLUGINS"
#define STORE_FILE  "LOBBY.SAV"
#define STORE_N     15
#define STORE_NAME  24

typedef struct {
    char name[STORE_NAME];
    uint32_t size, modified;
} store_ent_t;

typedef struct {
    uint32_t count;                 // the newer copy's count (0: none yet)
    int newer;                      // which copy that is: 0 or 1 (-1: none)
    store_ent_t e[STORE_N];
} store_t;

// The save from the card into *s: FS_OK (an empty one if there is none
// yet, or neither copy checks out), or an FS_* error reading the card.
int store_load(fs_t *fs, uint8_t *sec, store_t *s);

// What the save says about a client, or NULL.
const store_ent_t *store_get(const store_t *s, const char *name);

// Record a client's size and time, and write the save over its older copy
// (the file made first if it isn't there: /PLUGINS too). The oldest entry
// makes room when all are used. FS_OK or an FS_* error.
int store_put(fs_t *fs, uint8_t *sec, store_t *s, const char *name, uint32_t size, uint32_t modified);

enum { STORE_E_NOT_FUJI = -100 };   // (beside the FS_* errors)
// The client dir/name on the card: FS_OK and its size if it is a
// ColecoVision FujiNet game (play.h: its size, its header and "FUJI" at
// $7CFC), STORE_E_NOT_FUJI if it isn't, FS_ENOFILE if it isn't there.
int store_client(fs_t *fs, uint8_t *sec, const char *dir, const char *name, uint32_t *size);

// dir/name as fsro's UTF-16 name, for fs_create, fs_delete and fs_rename:
// its length in units
int store_u16(uint16_t *u, int max, const char *s);
