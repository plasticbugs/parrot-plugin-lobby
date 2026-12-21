// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart
//
// go.h -- Play, once the room is checked and the player has a name: the
// game's client from its TNFS server onto the card, the room's app key, and
// back to the menu, which starts the client with the cart's ColecoVision
// player (the SDK README's "FujiNet").
//
//   1. STAT the client (cvnet_stat). The copy on the card is used as it is
//      when LOBBY.SAV says it is the server's size and time (store.h).
//   2. Otherwise fetch it into PLAY_DIR as play_plan_t's temp ("x.new"),
//      check that it is a ColecoVision FujiNet game, then delete the old
//      copy and rename the new one, so a cut download never replaces a good
//      copy. LOBBY.SAV gets its size and time.
//   3. When the server can't be reached, the copy on the card is used if
//      there is one that checks out.
//   4. The app key for the game's type: the room's server URL (cvappkey.h).
//   5. cvk_menu_start() with the client's path.
//
// One step a call, from the plugin's loop: it never waits.
#pragma once
#include <stdbool.h>
#include <stdint.h>

#include "../sdplayer/fsro.h"
#include "lobby.h"
#include "play.h"

enum {
    GO_IDLE,                        // nothing running
    GO_BUSY,                        // running: go_words() says what it is doing
    GO_STARTED,                     // cvk_menu_start() went: the console is on its way back
    GO_FAILED,                      // it stopped: go_words() says why
};

// Start Play on r (play_plan() said PLAY_OK) with the card fs (mounted, with
// a writer) and sec, 512 bytes of the caller's for it.
void go_begin(const lobby_room_t *r, fs_t *fs, uint8_t *sec);

// Every pass: GO_BUSY while it runs, then how it ended.
int go_step(void);

// Stop it (a fetch running is cancelled, and its file deleted).
void go_cancel(void);

// What it is doing, or why it stopped, for the screen (4 rows of 40 at
// most); used_copy: it is using the copy on the card, as the server
// couldn't be reached.
const char *go_words(void);
bool go_used_copy(void);
