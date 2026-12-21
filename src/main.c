// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart
//
// Game Lobby: the FujiNet game lobby's ColecoVision games on the TV, through
// the cart's Parrot Wi-Fi adapter (the SDK's NET: cvnet.h).
//
// Three pages:
//
//   Wi-Fi   until the adapter is online: what is missing, in plain words
//   list    the rooms, a page of 12 at a time: game, room, players, open
//   room    one room's details, and Play
//
// It only reads the lobby (GET, lobby.h). Play can't start a game yet: the
// kit has no TNFS fetch and no way to ask the menu to start a file
// (play.h), so it says so.
//
// The loop never waits: the adapter's answers come in cvnet_poll(), the
// controller's in cvk_report(), the keyboard's in cvusb_key().
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "pico/stdlib.h"

#include "cvfont.h"             // the 6x8 font: 40 columns, lower case
#include "cvinput.h"            // player 1: the console's controller and USB pad 1
#include "cvkernel.h"           // the console: cvk_*
#include "cvnet.h"              // Wi-Fi: the Parrot Wi-Fi adapter
#include "cvscreen.h"           // the screen: cvs_*, and vdp.h's canvas_* and colors
#include "cvusb.h"              // the USB port: pads, keyboard, the adapter
#include "handoff.h"            // made by the build: the ROM that parks the console between firmwares
#include "rom_image.h"          // made by the build: the screen kernel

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

enum { WHY_FIRST, WHY_REFRESH, WHY_NEXT, WHY_BACK };
static bool fetching;
static uint8_t fetch_why;
static unsigned fetch_offset;
static uint32_t t_fetched;      // when the last fetch ended
static bool fetched_once;

static char msg[96];            // the line under the list: what just happened
static uint8_t msg_ink;

// ---- what is on the TV ----------------------------------------------------------------------
enum { PAGE_WIFI, PAGE_LIST, PAGE_ROOM };
static int shown = PAGE_WIFI;
static lobby_room_t room;       // the room page's room (a copy: the list can change under it)
static bool room_moved;         // a refresh no longer has it on its page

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
    if (!strcmp(last, s)) return;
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
    if (fetching) return;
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

static void fetch_ended(int r, const cvnet_job_t *j, uint32_t now) {
    fetching = false;
    t_fetched = now;
    fetched_once = true;
    const bool none = r == CVNET_E_ADAPTER && j->why == CVNET_GET_HTTP && j->http == 404;
    if (r == CVNET_OK) {
        static lobby_page_t got;
        const int pr = lobby_parse(body, body_n, fetch_offset, &got);
        if (pr != LOBBY_OK) {
            say(C_LRED, "The lobby's answer didn't make sense. Try again later.");
            return;
        }
        const lobby_room_t *was = have_page && page.n ? &page.room[sel] : NULL;
        const int keep = was && fetch_why == WHY_REFRESH ? lobby_find(&got, was) : -1;
        if (shown == PAGE_ROOM) {
            const int at = lobby_find(&got, &room);
            room_moved = at < 0;
            if (at >= 0) room = got.room[at];
        }
        page = got;
        have_page = true;
        if (keep >= 0) sel = keep;
        else if (fetch_why == WHY_BACK) sel = page.n ? page.n - 1 : 0;
        else if (fetch_why != WHY_REFRESH || sel >= page.n) sel = 0;
        msg[0] = 0;
        char n[33];
        snprintf(n, sizeof n, "Game Lobby: %u%s rooms", (unsigned)(page.offset + page.n), page.more ? "+" : "");
        note(n);
        return;
    }
    if (none && fetch_offset == 0) {            // no rooms for the ColecoVision at all
        memset(&page, 0, sizeof page);
        have_page = true;
        sel = 0;
        room_moved = true;
        msg[0] = 0;
        note("Game Lobby: no rooms");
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
enum { A_NONE, A_UP, A_DOWN, A_LEFT, A_RIGHT, A_OK, A_BACK, A_REFRESH };

static cvin_t in;
static uint8_t kb_held;         // the keyboard's up and down held, as CVIN_* bits
static uint8_t queue[8];
static int queued;

static void act(int a) {
    if (queued < (int)sizeof queue) queue[queued++] = (uint8_t)a;
}

// HID usages: Enter 28, Esc 29, Backspace 2A, Space 2C, R 15, F5 3E, PgUp 4B,
// PgDn 4E, Right 4F, Left 50, Down 51, Up 52, the keypad's Enter 58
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
    if (!k->down) return;
    switch (k->usage) {
    case 0x50: case 0x4B: act(A_LEFT); break;
    case 0x4F: case 0x4E: act(A_RIGHT); break;
    case 0x28: case 0x58: case 0x2C: act(A_OK); break;
    case 0x29: case 0x2A: act(A_BACK); break;
    case 0x15: case 0x3E: act(A_REFRESH); break;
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
    if (key == CVIN_HASH) act(A_REFRESH);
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

static unsigned page_before(void) { return page.offset > LOBBY_PAGE ? page.offset - LOBBY_PAGE : 0; }

static void list_action(int a) {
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
    switch (a) {
    case A_OK: {
        const int r = play_start(&room);
        say(r == PLAY_E_KIT ? C_WHITE : C_LRED, "%s", play_words(r));
        break;
    }
    case A_BACK:
        msg[0] = 0;
        shown = PAGE_LIST;
        break;
    case A_REFRESH:
        fetch(page.offset, WHY_REFRESH);
        break;
    default: break;
    }
}

// ---- the step: 50 times a second --------------------------------------------------------------
static void step(uint32_t now) {
    input_step(now);
    const bool online = wifi_step(now);
    if (!online) {
        shown = PAGE_WIFI;
        queued = 0;
        return;
    }
    if (shown == PAGE_WIFI) {                   // online now: to the list, fetched again
        shown = PAGE_LIST;
        fetch(have_page ? page.offset : 0, have_page ? WHY_REFRESH : WHY_FIRST);
    }
    for (int i = 0; i < queued; i++) {
        if (shown == PAGE_LIST) list_action(queue[i]);
        else if (shown == PAGE_ROOM) room_action(queue[i]);
    }
    queued = 0;
    if (!fetching && (now - t_fetched >= REFRESH_US || !fetched_once))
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
    text(c, 22, 0, COLS, "RESET: back to the menu", C_GRAY, C_BLACK);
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
    label(c, row, "Game file", p.client_name[0] ? p.client_name : "-", C_WHITE);
    label(c, row + 1, "From", p.host[0] ? p.host : "-", C_WHITE);
    if (room_moved) wrapped(c, 18, 0, COLS, "This room has moved or left the lobby.", C_LRED, 1);
    if (msg[0]) wrapped(c, 19, 0, COLS, msg, msg_ink, 2);
    text(c, 21, 0, COLS, "Fire: play   Fire 2: back to the list", C_GRAY, C_BLACK);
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
