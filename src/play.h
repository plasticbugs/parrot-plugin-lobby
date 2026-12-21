// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart
//
// play.h -- what Play on a room takes: the room's game client, where it goes
// on the card, and the FujiNet app keys the client reads to find the room.
//
// Starting a game, step by step:
//
//   1. the client's size and time on its TNFS server (apps.irata.online):
//      fetch it again when the copy on the card isn't that one
//   2. fetch it from TNFS into PLAY_CLIENT_DIR as "<name>.new", then put it
//      in place of the old copy (delete, rename)
//   3. the app keys (appkey.h): the player's name, if none is there, and the
//      room's server URL for the game
//   4. back to the menu, asking it to start the client with the cart's
//      ColecoVision player, in its FujiNet mode
//
// Steps 1, 2 and 4 need calls the kit doesn't have yet (a TNFS STAT and GET
// in cvnet.h, and a way to ask the menu to start a file): until it does,
// play_start() says so in plain words. play_plan() works out the names now,
// for the room's page.
//
// Plain C, no Pico headers: the plugin and the host tests share it.
#pragma once
#include <stddef.h>
#include <stdint.h>

#include "lobby.h"

#define PLAY_CLIENT_DIR "/FujiNet/ColecoVision"     // the clients, fetched
#define PLAY_KEYS_DIR   "/FujiNet/Settings"         // the app keys
#define PLAY_CREATOR    0x0001                      // FujiNet's Lobby Client (the AppKey Registry)
#define PLAY_APP        0x01
#define PLAY_KEY_NAME   0x00                        // the player's name, for every game
#define PLAY_NAME       "PARROTTEST"                // the name, until Game Lobby asks for one

typedef struct {
    char host[64];                  // the client's TNFS server
    char client_name[48];           // its file's name ("fujiblst.col")
    char client_path[80];           // where it goes: PLAY_CLIENT_DIR "/" client_name
    char server_key[16];            // the key for the room's server URL ("00010110.key")
    char name_key[16];              // the key for the player's name ("00010100.key")
} play_plan_t;

enum {
    PLAY_OK = 0,
    PLAY_E_OFFLINE = -1,            // the room is offline
    PLAY_E_FULL = -2,               // the room is full
    PLAY_E_NO_CLIENT = -3,          // the lobby has no client for the ColecoVision
    PLAY_E_NOT_TNFS = -4,           // the client isn't on a TNFS server
    PLAY_E_FILE = -5,               // its name won't do on the card, or it isn't a cartridge (.col, .rom)
    PLAY_E_SERVER = -6,             // no server URL, or longer than an app key holds
    PLAY_E_GAME = -7,               // the game's number is 0
    PLAY_E_KIT = -8,                // the kit can't start a game yet
};

// The plan for a room: PLAY_OK, or why it can't be played. *p is filled as
// far as it got.
int play_plan(const lobby_room_t *r, play_plan_t *p);

// Start the game (steps 1 to 4 above). Today: PLAY_E_KIT, or play_plan's
// answer if the room can't be played anyway.
int play_start(const lobby_room_t *r);

// Plain words for the screen, under 80 characters.
const char *play_words(int why);
