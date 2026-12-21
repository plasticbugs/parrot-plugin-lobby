// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart
//
// go.c -- Play: the client onto the card, the room's app key, and the menu
// asked to start it (go.h).
#include "go.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "cvappkey.h"
#include "cvkernel.h"
#include "cvnet.h"
#include "store.h"

enum { S_IDLE, S_STAT, S_STATTING, S_FETCH, S_FETCHING, S_PLACE, S_KEYS, S_START, S_STARTED, S_FAILED };

static struct {
    int step;
    lobby_room_t room;
    play_plan_t plan;
    fs_t *fs;
    uint8_t *sec;
    uint32_t size, modified;        // the server's, from STAT
    bool used_copy;
    char words[160];
    char url[80];
} g;

static store_t store;

static void __attribute__((format(printf, 1, 2))) words(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(g.words, sizeof g.words, fmt, ap);
    va_end(ap);
}

static void __attribute__((format(printf, 1, 2))) fail(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(g.words, sizeof g.words, fmt, ap);
    va_end(ap);
    g.step = S_FAILED;
}

static unsigned kb(uint32_t n) { return (unsigned)((n + 1023) / 1024); }

// the server couldn't be reached (rather than saying no)
static bool unreachable(int r, const cvnet_job_t *j) {
    if (r == CVNET_E_TIMEOUT) return true;
    if (r != CVNET_E_ADAPTER) return false;
    switch (j->why) {
    case CVNET_GET_NO_WIFI: case CVNET_GET_DNS: case CVNET_GET_CONNECT: case CVNET_GET_TIMEOUT:
    case CVNET_GET_CUT: case CVNET_GET_HOST:
        return true;
    default: return false;
    }
}

// the copy on the card, when the server can't be reached: S_KEYS, or why not
static void use_copy(void) {
    uint32_t size;
    if (store_client(g.fs, g.sec, PLAY_DIR, g.plan.file, &size) == FS_OK) {
        g.used_copy = true;
        g.step = S_KEYS;
        return;
    }
    fail("Couldn't reach %s, and the card has no copy of the game yet. Try again later.", g.plan.host);
}

// a request that ended in r, j: the words for it
static void failed(int r, const cvnet_job_t *j) {
    if (r == CVNET_E_CANCELLED) fail("Stopped.");
    else if (r == CVNET_E_OLD) fail("The Wi-Fi adapter needs Parrot Wi-Fi 0.2.1 or newer for this. Online Updater, in Apps, updates it.");
    else if (r == CVNET_E_FULL) fail("The card is full. Make room for the game (%u KB), then try again.", kb(g.size));
    else if (r == CVNET_E_CARD || r == CVNET_E_EXISTS) fail("Game Lobby couldn't write the game to the card.");
    else if (r == CVNET_E_SIZE || r == CVNET_E_SHA) fail("The game didn't come through right. Try again.");
    else if (r == CVNET_E_ADAPTER && j && j->why == CVNET_GET_TNFS) {
        if (j->http == 2) fail("The game's file isn't on %s any more.", g.plan.host);
        else fail("%s said no to the game's file (TNFS error %u).", g.plan.host, (unsigned)j->http);
    } else fail("%s", cvnet_words(r, j));
}

void go_begin(const lobby_room_t *r, fs_t *fs, uint8_t *sec) {
    (void)cvak_read;            // (cvappkey.h's calls are static: this file writes only)
    memset(&g, 0, sizeof g);
    g.room = *r;
    g.fs = fs;
    g.sec = sec;
    if (play_plan(r, &g.plan) != PLAY_OK) {
        fail("%s", play_words(play_plan(r, &g.plan)));
        return;
    }
    snprintf(g.url, sizeof g.url, "%s", r->client_url);
    if (store_load(fs, sec, &store) != FS_OK) memset(&store, 0, sizeof store);
    g.step = S_STAT;
    words("Asking %s about the game...", g.plan.host);
}

void go_cancel(void) {
    if (g.step == S_STATTING || g.step == S_FETCHING) cvnet_cancel();
    else if (g.step != S_IDLE && g.step != S_STARTED && g.step != S_FAILED) fail("Stopped.");
}

int go_step(void) {
    cvnet_job_t j;
    cvnet_stat_t st;
    int r;
    switch (g.step) {
    case S_IDLE: return GO_IDLE;
    case S_STARTED: return GO_STARTED;
    case S_FAILED: return GO_FAILED;

    case S_STAT:
        r = cvnet_stat(g.url);
        if (r == CVNET_BUSY) g.step = S_STATTING;
        else if (r != CVNET_E_BUSY) failed(r, NULL);    // (busy: the port has no room, or a request runs: again)
        break;
    case S_STATTING:
        if ((r = cvnet_job(&j)) == CVNET_BUSY) break;
        if (r == CVNET_OK && cvnet_stat_result(&st)) {
            g.size = st.size;
            g.modified = st.modified;
            if (!play_size_ok(g.size)) {
                fail("This game's file isn't a ColecoVision FujiNet game, so the cart can't play it.");
                break;
            }
            // the copy on the card: the server's still?
            const store_ent_t *e = store_get(&store, g.plan.file);
            uint32_t have;
            if (e && e->size == g.size && e->modified == g.modified &&
                store_client(g.fs, g.sec, PLAY_DIR, g.plan.file, &have) == FS_OK && have == g.size) {
                g.step = S_KEYS;
                break;
            }
            g.step = S_FETCH;
            break;
        }
        if (r == CVNET_OK) fail("%s didn't say how big the game is. Try again.", g.plan.host);
        else if (unreachable(r, &j)) use_copy();
        else failed(r, &j);
        break;

    case S_FETCH: {
        // the folders (cvnet_get_file doesn't make them), and a .new a cut fetch left
        uint16_t u[64];
        fs_file_t d;
        bool made;
        if ((r = fs_mkdir(g.fs, "/", u, store_u16(u, 64, "FujiNet"), &d, &made)) != FS_OK ||
            (r = fs_mkdir(g.fs, "/FujiNet", u, store_u16(u, 64, "ColecoVision"), &d, &made)) != FS_OK) {
            if (r == FS_EFULL) fail("The card is full. Make room for the game (%u KB), then try again.", kb(g.size));
            else fail("Game Lobby couldn't make the folder for the game on the card.");
            break;
        }
        r = fs_delete(g.fs, PLAY_DIR, u, store_u16(u, 64, g.plan.temp));
        if (r != FS_OK && r != FS_ENOFILE) {
            fail("Game Lobby couldn't write the game to the card.");
            break;
        }
        r = cvnet_get_file(g.url, g.fs, PLAY_DIR, g.plan.temp, g.size, NULL);
        if (r == CVNET_BUSY) {
            g.step = S_FETCHING;
            words("Getting %s: 0 of %u KB", g.plan.file, kb(g.size));
        } else if (r != CVNET_E_BUSY) {
            failed(r, NULL);
        }
        break;
    }
    case S_FETCHING:
        if ((r = cvnet_job(&j)) == CVNET_BUSY) {
            words("Getting %s: %u of %u KB", g.plan.file, (unsigned)(j.got / 1024), kb(g.size));
            break;
        }
        if (r == CVNET_OK) {
            g.step = S_PLACE;
            words("Saving %s on the card...", g.plan.file);
        } else if (unreachable(r, &j)) {
            use_copy();
        } else {
            failed(r, &j);
        }
        break;

    case S_PLACE: {
        uint32_t have;
        uint16_t u[64], to[64];
        r = store_client(g.fs, g.sec, PLAY_DIR, g.plan.temp, &have);
        if (r != FS_OK) {
            fs_delete(g.fs, PLAY_DIR, u, store_u16(u, 64, g.plan.temp));
            if (r == STORE_E_NOT_FUJI) fail("This game's file isn't a ColecoVision FujiNet game, so the cart can't play it.");
            else fail("Game Lobby couldn't read the game back from the card.");
            break;
        }
        r = fs_delete(g.fs, PLAY_DIR, u, store_u16(u, 64, g.plan.file));
        if (r == FS_OK || r == FS_ENOFILE)
            r = fs_rename(g.fs, PLAY_DIR, u, store_u16(u, 64, g.plan.temp), to, store_u16(to, 64, g.plan.file));
        if (r != FS_OK) {
            fail("Game Lobby couldn't write the game to the card.");
            break;
        }
        // (a save that fails only means a fetch again next time)
        store_put(g.fs, g.sec, &store, g.plan.file, g.size, g.modified);
        g.step = S_KEYS;
        break;
    }
    case S_KEYS:
        r = cvak_write(g.fs, g.sec, CVAK_LOBBY_CREATOR, CVAK_LOBBY_APP, g.room.appkey, (const uint8_t *)g.room.server_url,
                       (int)strlen(g.room.server_url));
        if (r != FS_OK) {
            fail(r == FS_EFULL ? "The card is full. Make a little room, then try again."
                               : "Game Lobby couldn't save the room for the game on the card.");
            break;
        }
        g.step = S_START;
        if (g.used_copy) words("Couldn't reach %s, so the copy of %s on the card starts.", g.plan.host, g.room.game);
        else words("Starting %s...", g.room.game);
        break;
    case S_START: {
        char note[33];
        snprintf(note, sizeof note, "Couldn't start %.17s", g.room.game);
        if (!cvk_menu_start(g.plan.path, note)) {
            fail("The cart's menu can't start games from here. It needs cart firmware 1.26 or newer.");
            break;
        }
        g.step = S_STARTED;
        break;
    }
    default: break;
    }
    switch (g.step) {
    case S_IDLE: return GO_IDLE;
    case S_STARTED: return GO_STARTED;
    case S_FAILED: return GO_FAILED;
    default: return GO_BUSY;
    }
}

const char *go_words(void) { return g.words; }
bool go_used_copy(void) { return g.used_copy; }
