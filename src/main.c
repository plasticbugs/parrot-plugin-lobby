// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart
//
// Game Lobby: the FujiNet game lobby's ColecoVision games on the TV, through
// the cart's Parrot Wi-Fi adapter (the SDK's NET: cvnet.h).
//
// Four pages:
//
//   Wi-Fi   until the adapter is online: what is missing, in plain words
//   list    the rooms, a page of 12 at a time: game, room, players, open
//   room    one room's details, and Play
//   name    the player's name, which the games show to the other players
//
// It only reads the lobby (GET, lobby.h). Play checks the room in the lobby
// again, asks for a name if there is none, then (go.h) gets the game's
// client from its TNFS server onto the card, writes the room's app key and
// has the menu start the client. The name is the lobby's app key for it
// (cvappkey.h), where the games read it.
//
// The loop never waits: the adapter's answers come in cvnet_poll(), the
// controller's in cvk_report(), the keyboard's in cvusb_key().
#if defined(__linux__) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE             // strnlen, with Linux's C library
#endif
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "pico/stdlib.h"

#include "cvappkey.h"           // FujiNet's app keys on the card: the player's name
#include "cvfont.h"             // the 6x8 font: 40 columns, lower case
#include "cvinput.h"            // player 1: the console's controller and USB pad 1
#include "cvkernel.h"           // the console: cvk_*
#include "cvlaunch.h"           // the launch block: can the menu start a game for us?
#include "cvnet.h"              // Wi-Fi: the Parrot Wi-Fi adapter
#include "cvscreen.h"           // the screen: cvs_*, and vdp.h's canvas_* and colors
#include "cvsd.h"               // the card
#include "cvusb.h"              // the USB port: pads, keyboard, the adapter
#include "handoff.h"            // made by the build: the ROM that parks the console between firmwares
#include "rom_image.h"          // made by the build: the screen kernel

#include "go.h"
#include "lobby.h"
#include "play.h"

#define REFRESH_US  60000000u   // the list is fetched again after a minute
#define LOOKING_US  2500000u    // "looking for the adapter" before "plug it in"
#define STATUS_US   1000000u    // an adapter that just answered: its Wi-Fi state may not be in yet
#define STEP_US     20000u      // input and the screen, 50 times a second
#define REPEAT_US   400000u     // a held direction repeats after this,
#define AGAIN_US    120000u     // then this often

// ---- the screen's grid: 40 columns of 6x8 cells from x 8, 24 rows ------------------------
#define COLS 40
#define X0   8
#define ROW(r) (8 * (r))

// ---- the lobby ----------------------------------------------------------------------------
static lobby_page_t page;       // the page shown
static bool have_page;          // page holds an answer (n may be 0: no rooms)
static int sel;                 // the room the bar is on

static uint8_t body[LOBBY_BODY_MAX];
static uint32_t body_n;

enum { WHY_FIRST, WHY_REFRESH, WHY_NEXT, WHY_BACK, WHY_PLAY };   // WHY_PLAY: the room checked before Play
static bool fetching;
static uint8_t fetch_why;
static unsigned fetch_offset;
static uint32_t t_fetched;      // when the last fetch ended
static bool fetched_once;

static char msg[160];           // what just happened (the list: under it; the room page: Play)
static uint8_t msg_ink;

// ---- what is on the TV ----------------------------------------------------------------------
enum { PAGE_WIFI, PAGE_LIST, PAGE_ROOM, PAGE_NAME };
static int shown = PAGE_WIFI;
static lobby_room_t room;       // the room page's room (a copy: the list can change under it)
static bool room_moved;         // a refresh no longer has it on its page

// ---- Play, the card and the player's name --------------------------------------------------
static fs_t fs;                 // the card, with writes (card_ok)
static uint8_t sec[512];
static bool card_ok;
static bool play_asked;         // Play was pressed: the room is being checked in the lobby
static bool playing;            // go.h is running
static bool started;            // the menu was asked to start the game: the console is going back
static char player[PLAY_NAME_MAX + 1];  // the name the games read ("" none yet)
static play_name_t name_edit;   // the name page's name
static int name_from;           // the page the name page goes back to
static bool name_then_play;     // the name page came from Play: Play goes on after it
static uint8_t name_ink;
static char name_msg[96];

// the Wi-Fi page's words, worked out each step
static char wifi_head[41];
static char wifi_text[160];
static char wifi_more[160];
static char online_through[48]; // "Online through ParrotNet"

static uint32_t t_start;
static uint32_t t_adapter;      // when the adapter answered (0: it isn't there)

static void __attribute__((format(printf, 2, 3))) say(uint8_t ink, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);
    msg_ink = ink;
}

static void note(const char *s) {
    static char last[33];
    if (started || !strcmp(last, s)) return;   // (once the menu is to start a game, its note stays)
    snprintf(last, sizeof last, "%s", s);
    cvk_note(last);             // the menu's bottom line when the cart goes back (32 characters)
}

// ---- fetching a page -----------------------------------------------------------------------
static bool sink(void *ctx, const uint8_t *d, uint32_t n) {
    (void)ctx;
    if (body_n + n > sizeof body) return false;     // (cvnet_get's max stops it first)
    memcpy(body + body_n, d, n);
    body_n += n;
    return true;
}

static void fetch(unsigned offset, uint8_t why) {
    if (fetching || playing || started) return;     // (one request at a time)
    char url[160];
    lobby_url(url, sizeof url, offset);
    body_n = 0;
    const int r = cvnet_get(url, sink, NULL, sizeof body);
    if (r != CVNET_BUSY) {
        say(C_LRED, "%s", cvnet_words(r, NULL));
        t_fetched = time_us_32();
        fetched_once = true;
        return;
    }
    fetching = true;
    fetch_why = why;
    fetch_offset = offset;
}

// words for a fetch that failed, about the lobby
static const char *fetch_words(int r, const cvnet_job_t *j) {
    static char s[96];
    if (r == CVNET_E_ADAPTER) switch (j->why) {
        case CVNET_GET_NO_WIFI: return "The Wi-Fi adapter isn't online.";
        case CVNET_GET_DNS: return "Couldn't find the lobby. Check the Wi-Fi network.";
        case CVNET_GET_CONNECT: return "Couldn't reach the lobby. Try again later.";
        case CVNET_GET_TIMEOUT: return "The lobby stopped answering. Try again later.";
        case CVNET_GET_HTTP:
            snprintf(s, sizeof s, "The lobby has a problem (error %u). Try again later.", (unsigned)j->http);
            return s;
        default: break;
        }
    return cvnet_words(r, j);
}

static void play_checked(bool ok, const char *why);

static void fetch_ended(int r, const cvnet_job_t *j, uint32_t now) {
    fetching = false;
    const bool refresh = fetch_why == WHY_REFRESH || fetch_why == WHY_PLAY;
    t_fetched = now;
    fetched_once = true;
    const bool none = r == CVNET_E_ADAPTER && j->why == CVNET_GET_HTTP && j->http == 404;
    if (r == CVNET_OK) {
        static lobby_page_t got;
        const int pr = lobby_parse(body, body_n, fetch_offset, &got);
        if (pr != LOBBY_OK) {
            say(C_LRED, "The lobby's answer didn't make sense. Try again later.");
            if (fetch_why == WHY_PLAY) play_checked(false, NULL);
            return;
        }
        const lobby_room_t *was = have_page && page.n ? &page.room[sel] : NULL;
        const int keep = was && refresh ? lobby_find(&got, was) : -1;
        if (shown == PAGE_ROOM) {
            const int at = lobby_find(&got, &room);
            room_moved = at < 0;
            if (at >= 0) room = got.room[at];
        }
        page = got;
        have_page = true;
        if (keep >= 0) sel = keep;
        else if (fetch_why == WHY_BACK) sel = page.n ? page.n - 1 : 0;
        else if (!refresh || sel >= page.n) sel = 0;
        msg[0] = 0;
        char n[33];
        snprintf(n, sizeof n, "Game Lobby: %u%s rooms", (unsigned)(page.offset + page.n), page.more ? "+" : "");
        note(n);
        if (fetch_why == WHY_PLAY) play_checked(true, NULL);
        return;
    }
    if (none && fetch_offset == 0) {            // no rooms for the ColecoVision at all
        memset(&page, 0, sizeof page);
        have_page = true;
        sel = 0;
        room_moved = true;
        msg[0] = 0;
        note("Game Lobby: no rooms");
        if (fetch_why == WHY_PLAY) play_checked(true, NULL);
        return;
    }
    if (none && fetch_why == WHY_PLAY) {        // the room's page is past the end now: it has gone
        room_moved = true;
        play_checked(true, NULL);
        return;
    }
    if (none) {                                 // past the end: the list got shorter
        if (fetch_why == WHY_REFRESH) {
            fetch(0, WHY_FIRST);
        } else {
            page.more = false;
            say(C_WHITE, "That was the last page.");
        }
        return;
    }
    say(C_LRED, "%s", fetch_words(r, j));
    note("Game Lobby: no answer");
    if (fetch_why == WHY_PLAY) play_checked(false, fetch_words(r, j));
}

// ---- the adapter and the Wi-Fi ---------------------------------------------------------------
static const char *why_words(uint8_t why) {
    switch (why) {
    case CVNET_WHY_NOT_FOUND: return "isn't in range.";
    case CVNET_WHY_PASSWORD: return "says the password is wrong.";
    case CVNET_WHY_NO_ADDRESS: return "gave the adapter no address.";
    case CVNET_WHY_TIMEOUT: return "didn't answer.";
    case CVNET_WHY_LOST: return "was lost.";
    case CVNET_WHY_CHIP: return "couldn't be joined: the adapter's Wi-Fi didn't start.";
    default: return "couldn't be joined.";
    }
}

// Is the adapter online? If not, the Wi-Fi page's words say what's missing.
static bool wifi_step(uint32_t now) {
    wifi_more[0] = 0;
    if (!cvnet_adapter()) {
        cvnet_link_t l;
        cvnet_link(&l);
        snprintf(wifi_head, sizeof wifi_head, "No Wi-Fi adapter");
        if (l.state == 1) {
            snprintf(wifi_head, sizeof wifi_head, "Wi-Fi adapter");
            snprintf(wifi_text, sizeof wifi_text, "Starting the Wi-Fi adapter...");
        } else if (l.state == 3) {
            snprintf(wifi_text, sizeof wifi_text,
                     "Something on the USB hub doesn't answer like a Parrot Wi-Fi adapter. "
                     "Unplug it and plug it in again.");
        } else if (now - t_start < LOOKING_US) {
            snprintf(wifi_head, sizeof wifi_head, "Wi-Fi adapter");
            snprintf(wifi_text, sizeof wifi_text, "Looking for the Wi-Fi adapter...");
        } else {
            snprintf(wifi_text, sizeof wifi_text, "Plug the Parrot Wi-Fi adapter into the powered USB hub.");
            snprintf(wifi_more, sizeof wifi_more,
                     "It is a Raspberry Pi Pico 2 W with the Parrot Wi-Fi firmware. Online Updater, in Apps, "
                     "sets one up.");
        }
        note("Game Lobby: no Wi-Fi adapter");
        t_adapter = 0;
        return false;
    }
    if (!t_adapter) t_adapter = now | 1;
    if (cvnet_adapter_features() & CVNET_FEAT_NO_RADIO) {
        snprintf(wifi_head, sizeof wifi_head, "No Wi-Fi in this adapter");
        snprintf(wifi_text, sizeof wifi_text, "This adapter is a Pico 2. Game Lobby needs a Pico 2 W, which has Wi-Fi.");
        note("Game Lobby: no Wi-Fi");
        return false;
    }
    cvnet_wifi_t w;
    cvnet_wifi(&w);
    switch (w.state) {
    case CVNET_WIFI_ONLINE:
        snprintf(online_through, sizeof online_through, "Online through %s", w.ssid);
        return true;
    case CVNET_WIFI_JOINING:
        snprintf(wifi_head, sizeof wifi_head, "Joining the Wi-Fi");
        snprintf(wifi_text, sizeof wifi_text, "Joining %s...", w.ssid);
        break;
    case CVNET_WIFI_OFFLINE:
        snprintf(wifi_head, sizeof wifi_head, "Not online");
        snprintf(wifi_text, sizeof wifi_text, "The network %s %s", w.ssid, why_words(w.why));
        snprintf(wifi_more, sizeof wifi_more,
                 "The adapter tries again every 30 seconds. To pick another network, use Online Updater, in Apps.");
        break;
    default:
        if (now - t_adapter < STATUS_US) {      // (its state comes a moment after it answers)
            snprintf(wifi_head, sizeof wifi_head, "Wi-Fi adapter");
            snprintf(wifi_text, sizeof wifi_text, "Starting the Wi-Fi adapter...");
            return false;
        }
        snprintf(wifi_head, sizeof wifi_head, "Not online");
        snprintf(wifi_text, sizeof wifi_text, "The Wi-Fi adapter has no network to join yet.");
        snprintf(wifi_more, sizeof wifi_more, "Set up its Wi-Fi with Online Updater, in Apps. Then start Game Lobby again.");
        break;
    }
    note("Game Lobby: not online");
    return false;
}

// ---- input: the controller, a USB pad and a USB keyboard -------------------------------------
// An action, and for A_CHAR the character typed (in the high byte).
enum { A_NONE, A_UP, A_DOWN, A_LEFT, A_RIGHT, A_OK, A_BACK, A_REFRESH, A_NAME, A_CHAR, A_RUB, A_DEL };

static cvin_t in;
static uint8_t kb_held;         // the keyboard's up and down held, as CVIN_* bits
static uint16_t queue[16];
static int queued;

static void act(int a) {
    if (queued < (int)(sizeof queue / sizeof queue[0])) queue[queued++] = (uint16_t)a;
}

// HID usages: Enter 28, Esc 29, Backspace 2A, Space 2C, R 15, N 11, F5 3E,
// Delete 4C, PgUp 4B, PgDn 4E, Right 4F, Left 50, Down 51, Up 52, the
// keypad's Enter 58
static void key_in(const cvkey_t *k) {
    uint8_t bit = 0;
    switch (k->usage) {
    case 0x52: bit = CVIN_UP; break;
    case 0x51: bit = CVIN_DOWN; break;
    default: break;
    }
    if (bit) {                  // up and down repeat while held: input_step()
        if (k->down) kb_held |= bit;
        else kb_held &= (uint8_t)~bit;
        return;
    }
    if (!k->down || (k->mods & (CVKEY_CTRL | CVKEY_ALT | CVKEY_GUI))) return;
    if (shown == PAGE_NAME) {   // the name: letters and digits typed
        switch (k->usage) {
        case 0x50: act(A_LEFT); return;
        case 0x4F: act(A_RIGHT); return;
        case 0x28: case 0x58: act(A_OK); return;
        case 0x29: act(A_BACK); return;
        case 0x2A: act(A_RUB); return;
        case 0x4C: act(A_DEL); return;
        default:
            if (k->ascii > ' ' && k->ascii < 127) act(A_CHAR | (uint8_t)k->ascii << 8);
            return;
        }
    }
    switch (k->usage) {
    case 0x50: case 0x4B: act(A_LEFT); break;
    case 0x4F: case 0x4E: act(A_RIGHT); break;
    case 0x28: case 0x58: case 0x2C: act(A_OK); break;
    case 0x29: case 0x2A: act(A_BACK); break;
    case 0x15: case 0x3E: act(A_REFRESH); break;
    case 0x11: act(A_NAME); break;
    default: break;
    }
}

static void input_step(uint32_t now) {
    cvin_update(&in);
    const uint8_t pressed = cvin_pressed(&in);
    const int key = cvin_key(&in);
    if (pressed & CVIN_LEFT) act(A_LEFT);
    if (pressed & CVIN_RIGHT) act(A_RIGHT);
    if (pressed & CVIN_FIRE_L) act(A_OK);
    if (pressed & CVIN_FIRE_R) act(A_BACK);
    if (shown == PAGE_NAME) {   // the keypad: a digit goes in, * rubs out the one at the place
        if (key >= 0 && key <= 9) act(A_CHAR | ('0' + key) << 8);
        else if (key == CVIN_STAR) act(A_DEL);
    } else {
        if (key == CVIN_HASH) act(A_REFRESH);
        if (key == CVIN_STAR) act(A_NAME);
    }
    cvusb_status_t u;
    cvusb_status(&u);
    if (!u.keyboards) kb_held = 0;      // (a keyboard pulled out with a key down)
    // up and down: once, then again while held
    static uint8_t was;
    static uint32_t t_next;
    const uint8_t ud = (uint8_t)((in.held | kb_held) & (CVIN_UP | CVIN_DOWN));
    if (ud && ud != was) {
        act(ud & CVIN_UP ? A_UP : A_DOWN);
        t_next = now + REPEAT_US;
    } else if (ud && (int32_t)(now - t_next) >= 0) {
        act(ud & CVIN_UP ? A_UP : A_DOWN);
        t_next = now + AGAIN_US;
    }
    was = ud;
}

// ---- the card, and the player's name ---------------------------------------------------------
static void card_start(void) {
    if (!cvsd_card_in()) return;
    if (!cvsd_resume() && !cvsd_init()) return;     // (resume: the card as the menu left it, started)
    if (fs_mount(&fs, cvsd_read) != FS_OK) return;
    fs_set_writer(&fs, cvsd_write);
    card_ok = true;
    uint8_t k[CVAK_MAX];
    const int n = cvak_read(&fs, sec, CVAK_LOBBY_CREATOR, CVAK_LOBBY_APP, CVAK_KEY_NAME, k, sizeof k);
    if (n > 0) {
        play_name_t nm;
        play_name_from(&nm, k, n);
        if (play_name_ok(&nm)) snprintf(player, sizeof player, "%s", nm.s);
    }
}

static void name_open(bool then_play) {
    play_name_from(&name_edit, (const uint8_t *)player, (int)strlen(player));
    name_from = shown;
    name_then_play = then_play;
    name_msg[0] = 0;
    if (then_play) {
        snprintf(name_msg, sizeof name_msg, "Play needs a name for you first.");
        name_ink = C_WHITE;
    }
    shown = PAGE_NAME;
}

static void play_on(void);

static void name_action(int a) {
    switch (a & 0xFF) {
    case A_UP: play_name_step(&name_edit, +1); break;
    case A_DOWN: play_name_step(&name_edit, -1); break;
    case A_LEFT: play_name_move(&name_edit, -1); break;
    case A_RIGHT: play_name_move(&name_edit, +1); break;
    case A_CHAR: play_name_type(&name_edit, (char)(a >> 8)); break;
    case A_RUB: play_name_back(&name_edit); break;
    case A_DEL: play_name_delete(&name_edit); break;
    case A_BACK:
        shown = name_from;
        if (name_then_play) say(C_WHITE, "Play needs a name for you first.");
        break;
    case A_OK: {
        name_ink = C_LRED;
        if (!play_name_ok(&name_edit)) {
            snprintf(name_msg, sizeof name_msg, "A name is 2 to 8 letters and numbers.");
            break;
        }
        if (!card_ok) {
            snprintf(name_msg, sizeof name_msg, "Game Lobby can't use the card, so it can't keep your name.");
            break;
        }
        if (playing) {          // (the app keys and a download share the card's open file)
            snprintf(name_msg, sizeof name_msg, "Play is still stopping. Try again in a moment.");
            break;
        }
        const int r = cvak_write(&fs, sec, CVAK_LOBBY_CREATOR, CVAK_LOBBY_APP, CVAK_KEY_NAME, (const uint8_t *)name_edit.s,
                                 name_edit.len);
        if (r != FS_OK) {
            snprintf(name_msg, sizeof name_msg, r == FS_EFULL ? "The card is full. Make a little room, then try again."
                                                               : "Game Lobby couldn't save your name on the card.");
            break;
        }
        snprintf(player, sizeof player, "%s", name_edit.s);
        shown = name_from;
        if (name_then_play && shown == PAGE_ROOM) play_on();
        else say(C_LGREEN, "Your name is %s.", player);
        break;
    }
    default: break;
    }
}

// ---- Play ------------------------------------------------------------------------------------
// Fire on a room: what can be known at once first, then the room in the
// lobby again (WHY_PLAY), then play_checked()
static void play_press(void) {
    if (playing || fetching || started) return;
    play_plan_t p;
    const int why = play_plan(&room, &p);
    if (why != PLAY_OK) {
        say(C_LRED, "%s", play_words(why));
        return;
    }
    if (!cvl_menu_starts(CVL_BLOCK)) {
        say(C_LRED, "Starting a game from here needs cart firmware 1.26 or newer. Update the cart first.");
        return;
    }
    if ((cvnet_adapter_features() & (CVNET_FEAT_FUJI | CVNET_FEAT_TNFS)) != (CVNET_FEAT_FUJI | CVNET_FEAT_TNFS)) {
        say(C_LRED, "The Wi-Fi adapter needs Parrot Wi-Fi 0.2.1 or newer for FujiNet games. Online Updater, in Apps, "
                    "updates it.");
        return;
    }
    if (!card_ok) {
        say(C_LRED, "Game Lobby can't use the card, so it can't get the game.");
        return;
    }
    fetch(page.offset, WHY_PLAY);
    if (fetching) {
        play_asked = true;
        say(C_CYAN, "Checking the room in the lobby...");
    }
}

// the lobby's answer for the room's page: is the room still there, and open?
static void play_checked(bool ok, const char *why) {
    if (!play_asked || shown != PAGE_ROOM) return;  // (the room page was left meanwhile)
    play_asked = false;
    if (!ok) {
        say(C_LRED, "Couldn't check the room in the lobby. %s", why ? why : "Try again later.");
        return;
    }
    if (room_moved) {
        say(C_LRED, "This room has left the lobby, or moved in the list. Go back to the list to find it.");
        return;
    }
    play_plan_t p;
    const int r = play_plan(&room, &p);         // (room is the lobby's newest now)
    if (r != PLAY_OK) {
        say(C_LRED, "%s", play_words(r));
        return;
    }
    if (!player[0]) {
        name_open(true);
        return;
    }
    play_on();
}

static void play_on(void) {
    msg[0] = 0;
    go_begin(&room, &fs, sec);
    playing = true;
    say(C_CYAN, "%s", go_words());
}

static void play_step(void) {
    if (!playing) return;
    const int r = go_step();
    if (r == GO_BUSY) {
        say(C_CYAN, "%s", go_words());
        return;
    }
    playing = false;
    if (r == GO_STARTED) {
        started = true;
        say(C_WHITE, "%s", go_words());
    } else {
        say(C_LRED, "%s", go_words());
    }
}

static unsigned page_before(void) { return page.offset > LOBBY_PAGE ? page.offset - LOBBY_PAGE : 0; }

static void list_action(int a) {
    if (a == A_NAME) {
        name_open(false);
        return;
    }
    if (!have_page) {
        if (a == A_REFRESH) fetch(0, WHY_FIRST);
        return;
    }
    switch (a) {
    case A_UP:
        if (sel > 0) sel--;
        else if (page.offset > 0) fetch(page_before(), WHY_BACK);
        break;
    case A_DOWN:
        if (sel + 1 < page.n) sel++;
        else if (page.more) fetch(page.offset + LOBBY_PAGE, WHY_NEXT);
        break;
    case A_LEFT:
        if (page.offset > 0) fetch(page_before(), WHY_FIRST);
        break;
    case A_RIGHT:
        if (page.more) fetch(page.offset + LOBBY_PAGE, WHY_NEXT);
        break;
    case A_OK:
        if (page.n) {
            room = page.room[sel];
            room_moved = false;
            msg[0] = 0;
            shown = PAGE_ROOM;
        }
        break;
    case A_REFRESH:
        fetch(page.offset, WHY_REFRESH);
        break;
    default: break;
    }
}

static void room_action(int a) {
    if (playing) {                              // while Play runs: fire 2 stops it
        if (a == A_BACK) go_cancel();
        return;
    }
    switch (a) {
    case A_OK: play_press(); break;
    case A_BACK:
        msg[0] = 0;
        play_asked = false;
        shown = PAGE_LIST;
        break;
    case A_REFRESH: fetch(page.offset, WHY_REFRESH); break;
    case A_NAME: name_open(false); break;
    default: break;
    }
}

// ---- the step: 50 times a second --------------------------------------------------------------
static void step(uint32_t now) {
    input_step(now);
    play_step();
    if (started) {                              // on the way back to the menu: nothing else
        queued = 0;
        return;
    }
    const bool online = wifi_step(now);
    if (!online) {
        if (playing) go_cancel();
        if (shown == PAGE_NAME) name_from = PAGE_WIFI;  // (the name page stays: it needs only the card)
        else shown = PAGE_WIFI;
    } else if (shown == PAGE_WIFI) {            // online now: to the list, fetched again
        shown = PAGE_LIST;
        fetch(have_page ? page.offset : 0, have_page ? WHY_REFRESH : WHY_FIRST);
    }
    for (int i = 0; i < queued; i++) {
        if (shown == PAGE_LIST) list_action(queue[i]);
        else if (shown == PAGE_ROOM) room_action(queue[i]);
        else if (shown == PAGE_NAME) name_action(queue[i]);
    }
    queued = 0;
    if (online && !fetching && !playing && (now - t_fetched >= REFRESH_US || !fetched_once))
        fetch(have_page ? page.offset : 0, have_page ? WHY_REFRESH : WHY_FIRST);
}

// ---- drawing --------------------------------------------------------------------------------
static void text(canvas_t *c, int row, int col, int cols, const char *s, uint8_t fg, uint8_t bg) {
    cvfont_line(c, X0 + 6 * col, ROW(row), cols, s, fg, bg);
}

// s wrapped at spaces into lines of cols, from row: the rows it took
static int wrapped(canvas_t *c, int row, int col, int cols, const char *s, uint8_t fg, int max_rows) {
    int rows = 0;
    while (*s && rows < max_rows) {
        while (*s == ' ') s++;
        int n = (int)strlen(s);
        if (n > cols) {
            n = cols;
            while (n > 0 && s[n] != ' ') n--;
            if (!n) n = cols;                   // one long word: cut it
        }
        char line[COLS + 1];
        memcpy(line, s, (size_t)n);
        line[n] = 0;
        text(c, row + rows, col, cols, line, fg, C_BLACK);
        rows++;
        s += n;
    }
    return rows;
}

// a URL, wrapped where it reaches the edge
static int url_rows(canvas_t *c, int row, int col, int cols, const char *s, uint8_t fg, int max_rows) {
    int rows = 0;
    for (; *s && rows < max_rows; rows++) {
        char line[COLS + 1];
        const int n = (int)strnlen(s, (size_t)cols);
        memcpy(line, s, (size_t)n);
        line[n] = 0;
        text(c, row + rows, col, cols, line, fg, C_BLACK);
        s += n;
    }
    return rows;
}

static void status_row(canvas_t *c) {
    if (fetching) text(c, 3, 0, 32, "Looking at the lobby...", C_CYAN, C_BLACK);
    else text(c, 3, 0, 32, online_through, C_LGREEN, C_BLACK);
    if (shown == PAGE_LIST && have_page && page.n) {
        char p[16], r[16];
        snprintf(p, sizeof p, "Page %u", (unsigned)(page.offset / LOBBY_PAGE + 1));
        snprintf(r, sizeof r, "%8s", p);
        text(c, 3, 32, 8, r, C_GRAY, C_BLACK);
    }
}

static void draw_wifi(canvas_t *c) {
    text(c, 5, 0, COLS, wifi_head, C_WHITE, C_BLACK);
    const int n = wrapped(c, 7, 0, COLS, wifi_text, C_LYELLOW, 4);
    wrapped(c, 8 + n, 0, COLS, wifi_more, C_GRAY, 6);
    text(c, 22, 0, COLS, "RESET: back to the menu", C_GRAY, C_BLACK);
}

// a room's row: game (12 columns, on its first row of a run only), room,
// players, open. The colours change only at column 12, on the 8-pixel grid.
static void room_row(canvas_t *c, int row, const lobby_room_t *r, bool game_too, bool bar) {
    const uint8_t bg = bar ? C_DBLUE : C_BLACK;
    const int state = lobby_room_state(r);
    const uint8_t ink = state == LOBBY_ROOM_OPEN ? C_WHITE : state == LOBBY_ROOM_FULL ? C_GRAY : C_MRED;
    char g[13], rest[40], who[8];
    snprintf(g, sizeof g, "%.11s", game_too ? r->game : "");
    snprintf(who, sizeof who, "%u/%u", (unsigned)r->players, (unsigned)r->max);
    snprintf(rest, sizeof rest, "%-15.15s %5s %s", r->server, who, lobby_state_word(state));
    text(c, row, 0, 12, g, C_LYELLOW, bg);
    text(c, row, 12, 28, rest, ink, bg);
}

static void draw_list(canvas_t *c) {
    if (!have_page) {
        if (msg[0]) {
            wrapped(c, 7, 0, COLS, msg, msg_ink, 3);
            text(c, 11, 0, COLS, "#: try again", C_GRAY, C_BLACK);
        }
        text(c, 22, 0, COLS, "RESET: back to the menu", C_GRAY, C_BLACK);
        return;
    }
    if (!page.n) {
        wrapped(c, 7, 0, COLS, "No ColecoVision games are in the lobby right now.", C_WHITE, 2);
        wrapped(c, 10, 0, COLS, "Game Lobby looks again every minute.", C_GRAY, 2);
    } else {
        text(c, 5, 0, 12, "Game", C_GRAY, C_BLACK);
        text(c, 5, 12, 28, "Room            Players", C_GRAY, C_BLACK);
        for (int i = 0; i < page.n; i++) {
            const bool first = i == 0 || page.room[i].appkey != page.room[i - 1].appkey;
            room_row(c, 6 + i, &page.room[i], first, i == sel);
        }
    }
    if (msg[0]) wrapped(c, 19, 0, COLS, msg, msg_ink, 1);
    if (page.n) {
        text(c, 20, 0, COLS, page.offset || page.more ? "Stick: pick a room. Left, right: pages" : "Stick: pick a room",
             C_GRAY, C_BLACK);
        text(c, 21, 0, COLS, "Fire: see the room   #: look again", C_GRAY, C_BLACK);
    } else {
        text(c, 21, 0, COLS, "#: look again", C_GRAY, C_BLACK);
    }
    text(c, 22, 0, COLS, "RESET: back to the menu   *: your name", C_GRAY, C_BLACK);
}

static void label(canvas_t *c, int row, const char *l, const char *v, uint8_t ink) {
    text(c, row, 0, 12, l, C_GRAY, C_BLACK);
    text(c, row, 12, 28, v, ink, C_BLACK);
}

static void draw_room(canvas_t *c) {
    const lobby_room_t *r = &room;
    const int state = lobby_room_state(r);
    text(c, 5, 0, COLS, r->game, C_LYELLOW, C_BLACK);
    label(c, 7, "Room", r->server, C_WHITE);
    char s[64];
    snprintf(s, sizeof s, "%u of %u", (unsigned)r->players, (unsigned)r->max);
    label(c, 8, "Players", s, C_WHITE);
    if (state == LOBBY_ROOM_OPEN) {
        const unsigned free = (unsigned)(r->max - r->players);
        snprintf(s, sizeof s, "Yes, %u %s free", free, free == 1 ? "place" : "places");
    } else {
        snprintf(s, sizeof s, state == LOBBY_ROOM_FULL ? "No, it's full" : "No, it's offline");
    }
    label(c, 9, "Open", s, state == LOBBY_ROOM_OPEN ? C_LGREEN : C_MRED);
    char region[sizeof r->region];
    for (size_t i = 0; i < sizeof region; i++) region[i] = r->region[i] >= 'a' && r->region[i] <= 'z' ? (char)(r->region[i] - 32) : r->region[i];
    label(c, 10, "Region", region[0] ? region : "-", C_WHITE);
    text(c, 11, 0, 12, "Server", C_GRAY, C_BLACK);
    const int row = 11 + url_rows(c, 11, 12, 28, r->server_url[0] ? r->server_url : "-", C_WHITE, 3);
    play_plan_t p;
    play_plan(r, &p);
    label(c, row, "Game file", p.file[0] ? p.file : "-", C_WHITE);
    label(c, row + 1, "From", p.host[0] ? p.host : "-", C_WHITE);
    label(c, row + 2, "You", player[0] ? player : "No name yet", player[0] ? C_WHITE : C_GRAY);
    // what Play is doing, or what just happened (4 rows)
    if (msg[0]) wrapped(c, 17, 0, COLS, msg, msg_ink, 4);
    else if (room_moved) wrapped(c, 17, 0, COLS, "This room has moved or left the lobby.", C_LRED, 1);
    if (playing) text(c, 21, 0, COLS, "Fire 2: stop", C_GRAY, C_BLACK);
    else if (!started) text(c, 21, 0, COLS, "Fire: play   Fire 2: back to the list", C_GRAY, C_BLACK);
    text(c, 22, 0, COLS, started ? "" : playing ? "RESET: back to the menu" : "RESET: back to the menu   *: your name", C_GRAY,
         C_BLACK);
}

// the name page: the name in big letters, 16 pixels a character from x 8,
// the place being changed on blue
#define NAME_X 64
#define NAME_ROW 10
static void draw_name(canvas_t *c) {
    text(c, 5, 0, COLS, "Your name", C_WHITE, C_BLACK);
    wrapped(c, 6, 0, COLS, "The other players see it in the games. 2 to 8 letters and numbers.", C_GRAY, 2);
    for (int i = 0; i < PLAY_NAME_MAX; i++) {
        const int x = NAME_X + 16 * i;
        const bool here = i == name_edit.at;
        canvas_fill(c, x, ROW(NAME_ROW), 16, 16, here ? C_DBLUE : C_BLACK);
        canvas_fill(c, x + 2, ROW(NAME_ROW) + 17, 12, 2, here ? C_DBLUE : C_GRAY);
        if (i < name_edit.len) {
            const char ch[2] = {name_edit.s[i], 0};
            canvas_text(c, x, ROW(NAME_ROW), ch, C_WHITE, 2);
        }
    }
    if (name_msg[0]) wrapped(c, 13, 0, COLS, name_msg, name_ink, 2);
    text(c, 16, 0, COLS, "Stick up and down: change the letter", C_GRAY, C_BLACK);
    text(c, 17, 0, COLS, "Stick left and right: move", C_GRAY, C_BLACK);
    text(c, 18, 0, COLS, "Keypad: a digit   *: rub out", C_GRAY, C_BLACK);
    text(c, 19, 0, COLS, "Or type it on a USB keyboard.", C_GRAY, C_BLACK);
    text(c, 21, 0, COLS, "Fire: save   Fire 2: back", C_GRAY, C_BLACK);
    text(c, 22, 0, COLS, "RESET: back to the menu", C_GRAY, C_BLACK);
}

static void draw(canvas_t *c, bool all, void *ctx) {
    (void)all;
    (void)ctx;
    canvas_fill(c, 0, 0, VDP_W, VDP_H, C_BLACK);
    canvas_text(c, X0, ROW(1), "GAME LOBBY", C_LYELLOW, 2);
    if (shown == PAGE_WIFI) {
        draw_wifi(c);
        return;
    }
    status_row(c);
    if (shown == PAGE_LIST) draw_list(c);
    else if (shown == PAGE_NAME) draw_name(c);
    else draw_room(c);
}

// ---- the start, and the loop ------------------------------------------------------------------
static cvs_t screen;
static uint8_t list[CVS_LIST_MAX];

int main(void) {
    // First thing: the console is parked, waiting for a cartridge to appear.
    static const cvk_config_t cfg = {rom_image, addr_line, data_bit, handoff_bin, HANDOFF_BIN_LEN};
    cvk_start(&cfg);
    cvs_init(&screen);
    cvin_init(&in);
    note("Game Lobby");
    card_start();               // the card, for Play and the player's name
    cvusb_start();              // after the kernel's start: a host, for the hub's adapter, pads and keyboard
    t_start = time_us_32();

    uint32_t t_step = 0;
    for (;;) {
        const uint32_t t = time_us_32();
        cvk_task(t);            // every pass: power and RESET (on RESET it doesn't return)
        cvusb_task();           // every pass: the USB port's work
        cvnet_poll();           // every pass: the adapter's answers
        if (fetching) {
            cvnet_job_t j;
            const int r = cvnet_job(&j);
            if (r != CVNET_BUSY) fetch_ended(r, &j, t);
        }
        cvkey_t k;
        while (cvusb_key(&k)) key_in(&k);
        int kind;
        uint8_t bits;
        while (cvk_report(t, &kind, &bits)) {
            if (kind == REPORT_KIND_HELLO || kind == REPORT_KIND_ACK)
                cvs_report(&screen, kind == REPORT_KIND_HELLO, bits & 31, t);
            else
                cvin_report(&in, kind, bits);
        }
        if (t - t_step < STEP_US) continue;
        t_step = t;
        step(t);
        const size_t n = cvs_update(&screen, draw, NULL, list, sizeof list, t);
        if (n) cvk_list(list, n, screen.out_full, screen.seq);
    }
}
