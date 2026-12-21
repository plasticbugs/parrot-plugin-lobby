// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart
//
// appkey.h -- FujiNet app keys on the card: small files (up to 64 bytes)
// that a game client reads, named after their creator, app and key in hex,
// "CCCCAAKK.key" (FujiNet's wiki, "Using App Keys" and the AppKey Registry).
// The cart keeps them in /FujiNet/Settings.
//
// The Lobby Client is creator 0001, app 01. Its key 00 is the player's name,
// for every game; key TT (the game's number in the lobby) is the server the
// player picked, which the game's client reads to know where to connect.
//
// Not used by Game Lobby 0.1.0 yet (Play waits for the kit: play.h): it's
// here, tested on a card image (test/unit), for when it can start a game.
//
// Plain C over the SDK's file system (fsro.h): the plugin and the host tests
// share it.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "../sdplayer/fsro.h"

#define APPKEY_MAX 64                           // the most an app key holds

// "CCCCAAKK.key" into buf (13 bytes or more): its length, or -1.
int appkey_name(char *buf, size_t max, uint16_t creator, uint8_t app, uint8_t key);

enum {
    APPKEY_OK = 0,
    APPKEY_SAME = 1,                            // it held that already: nothing written
    APPKEY_KEPT = 2,                            // keep_old: one was there, left as it was
    APPKEY_E_ARG = -1,                          // no data, or more than APPKEY_MAX bytes
    APPKEY_E_CARD = -2,                         // the card said no: a read, a write, a full folder
};

// Make the folder path (each level that isn't there), as fs_mkdir does.
int appkey_folder(fs_t *fs, const char *path);

// Write the key `name` in folder dir (made if it isn't there) to hold data,
// n bytes. With keep_old, a key that is there already stays as it is. A new
// key goes in as "CCCCAAKK.new" first, made at its size and written whole,
// then the old one is deleted and the new one renamed: a power cut leaves
// the old key, or no key and the .new one (which the next write replaces),
// never half a key. fs: mounted, with a writer (fs_set_writer).
int appkey_write(fs_t *fs, const char *dir, const char *name, const uint8_t *data, size_t n, bool keep_old);

// The key's bytes into buf: how many (up to max), or < 0 (FS_ENOFILE: it
// isn't there).
int appkey_read(fs_t *fs, const char *dir, const char *name, uint8_t *buf, size_t max);
