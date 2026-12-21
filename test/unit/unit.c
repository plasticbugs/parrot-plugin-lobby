// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart
//
// test/unit/unit.c -- Game Lobby's own parts on this computer: the lobby's
// pages (src/lobby.c), Play's plan (src/play.c), and the FujiNet app keys
// (src/appkey.c) written to a card image through the SDK's file system.
// test/unit/run.sh builds and runs it:
//
//   unit IMAGE      IMAGE: an empty FAT card image (tools/mkcard.sh)
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "appkey.h"
#include "lobby.h"
#include "play.h"

static int failed, checks;

#define CHECK(c)                                                                  \
    do {                                                                          \
        checks++;                                                                 \
        if (!(c)) {                                                               \
            failed++;                                                             \
            printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #c);                 \
        }                                                                         \
    } while (0)
#define CHECK_STR(a, b)                                                           \
    do {                                                                          \
        checks++;                                                                 \
        if (strcmp((a), (b))) {                                                   \
            failed++;                                                             \
            printf("  FAIL %s:%d: \"%s\" isn't \"%s\"\n", __FILE__, __LINE__, (a), (b)); \
        }                                                                         \
    } while (0)

// ---- a record, as the lobby sends it ------------------------------------------------------
static void put(uint8_t *p, size_t w, const char *s) {
    memset(p, 0, w);
    memcpy(p, s, strlen(s) < w ? strlen(s) : w);
}

static void rec(uint8_t *p, uint8_t t, const char *g, const char *s, const char *u, const char *c, const char *r, uint8_t o,
                uint8_t players, uint8_t max) {
    p[0] = t;
    put(p + 1, 17, g);
    put(p + 18, 33, s);
    put(p + 51, 65, u);
    put(p + 116, 65, c);
    put(p + 181, 3, r);
    p[184] = o;
    p[185] = players;
    p[186] = max;
    p[187] = p[188] = 0;
}

static uint8_t body[LOBBY_HEAD + 20 * LOBBY_REC];

static size_t page_of(int count) {
    body[0] = (uint8_t)count;
    body[1] = body[2] = 0;
    for (int i = 0; i < count; i++) {
        char s[33], u[65];
        snprintf(s, sizeof s, "ROOM %d", i + 1);
        snprintf(u, sizeof u, "tcp://fujinet.online:9910/?table=%d", i + 1);
        rec(body + LOBBY_HEAD + i * LOBBY_REC, (uint8_t)(16 + i / 4), "FujiBlast", s, u,
            "tnfs://apps.irata.online/fujiblast/coleco/fujiblst.col", "us", 1, (uint8_t)(i % 5), 4);
    }
    return LOBBY_HEAD + (size_t)count * LOBBY_REC;
}

static void test_pages(void) {
    char url[200];
    CHECK(lobby_url(url, sizeof url, 0) > 0);
    CHECK_STR(url, "https://lobby.fujinet.online/view?bin=1&platform=coleco&pagesize=13&offset=0");
    lobby_url(url, sizeof url, 24);
    CHECK_STR(url, "https://lobby.fujinet.online/view?bin=1&platform=coleco&pagesize=13&offset=24");
    CHECK(lobby_url(url, 20, 0) == -1);

    static lobby_page_t pg;
    size_t n = page_of(13);                     // a full page and one more: a next page is there
    CHECK(lobby_parse(body, n, 0, &pg) == LOBBY_OK);
    CHECK(pg.n == LOBBY_PAGE && pg.more && pg.offset == 0);
    CHECK_STR(pg.room[0].game, "FujiBlast");
    CHECK_STR(pg.room[0].server, "ROOM 1");
    CHECK_STR(pg.room[11].server, "ROOM 12");
    CHECK_STR(pg.room[0].server_url, "tcp://fujinet.online:9910/?table=1");
    CHECK_STR(pg.room[0].client_url, "tnfs://apps.irata.online/fujiblast/coleco/fujiblst.col");
    CHECK_STR(pg.room[0].region, "us");
    CHECK(pg.room[3].players == 3 && pg.room[3].max == 4 && pg.room[3].online);   // players at 185, max at 186
    CHECK(pg.room[4].appkey == 17);

    n = page_of(3);                             // the last page
    CHECK(lobby_parse(body, n, 12, &pg) == LOBBY_OK);
    CHECK(pg.n == 3 && !pg.more && pg.offset == 12);

    CHECK(lobby_parse(body, 2, 0, &pg) == LOBBY_E_SHORT && pg.n == 0);
    body[0] = 0;
    CHECK(lobby_parse(body, 3, 0, &pg) == LOBBY_E_COUNT);
    n = page_of(14);                            // more than were asked for
    CHECK(lobby_parse(body, n, 0, &pg) == LOBBY_E_COUNT);
    n = page_of(3);
    CHECK(lobby_parse(body, n - 1, 0, &pg) == LOBBY_E_SIZE && pg.n == 0);
    CHECK(lobby_parse(body, n + 1, 0, &pg) == LOBBY_E_SIZE);
    // JSON where the records should be: {"message":"No servers..."} is 123 = 0x7B records
    const char *json = "{\"message\":\"No servers available for coleco\",\"success\":false}";
    CHECK(lobby_parse((const uint8_t *)json, strlen(json), 0, &pg) == LOBBY_E_COUNT);

    // fields that fill their bytes (no NUL), and bytes outside printable ASCII
    page_of(1);
    uint8_t *p = body + LOBBY_HEAD;
    memset(p + 1, 'G', 17);                     // 17 bytes, no NUL: 16 of them kept
    memset(p + 18, 'S', 33);
    p[18] = 0xE9;                               // latin-1 e acute
    p[19] = '\n';
    CHECK(lobby_parse(body, LOBBY_HEAD + LOBBY_REC, 0, &pg) == LOBBY_OK);
    CHECK(strlen(pg.room[0].game) == 16 && pg.room[0].game[15] == 'G');
    CHECK(strlen(pg.room[0].server) == 32 && pg.room[0].server[0] == '?' && pg.room[0].server[1] == '?');

    // open, full, closed
    lobby_room_t r = {0};
    r.online = true, r.players = 1, r.max = 4;
    CHECK(lobby_room_state(&r) == LOBBY_ROOM_OPEN);
    r.players = 4;
    CHECK(lobby_room_state(&r) == LOBBY_ROOM_FULL);
    r.players = 5;
    CHECK(lobby_room_state(&r) == LOBBY_ROOM_FULL);
    r.online = false;
    CHECK(lobby_room_state(&r) == LOBBY_ROOM_OFFLINE);
    r.online = true, r.players = 0, r.max = 0;  // no most given: open
    CHECK(lobby_room_state(&r) == LOBBY_ROOM_OPEN);
    CHECK_STR(lobby_state_word(LOBBY_ROOM_OPEN), "Open");
    CHECK_STR(lobby_state_word(LOBBY_ROOM_FULL), "Full");
    CHECK_STR(lobby_state_word(LOBBY_ROOM_OFFLINE), "Closed");

    // the same room after a refresh, wherever it went
    page_of(13);
    lobby_parse(body, LOBBY_HEAD + 13 * LOBBY_REC, 0, &pg);
    static lobby_page_t pg2;
    pg2 = pg;
    const lobby_room_t was = pg.room[5];
    pg2.room[5] = pg.room[9];
    pg2.room[9] = was;
    CHECK(lobby_find(&pg2, &was) == 9);
    lobby_room_t gone = was;
    strcpy(gone.server_url, "tcp://elsewhere:1/");
    CHECK(lobby_find(&pg2, &gone) == -1);

    // a URL's host and file
    char b[64];
    CHECK(lobby_url_host("tnfs://apps.irata.online/fujiblast/coleco/fujiblst.col", b, sizeof b) == 17);
    CHECK_STR(b, "apps.irata.online");
    CHECK(lobby_url_file("tnfs://apps.irata.online/fujiblast/coleco/fujiblst.col", b, sizeof b) == 12);
    CHECK_STR(b, "fujiblst.col");
    CHECK(lobby_url_host("tnfs://host.test:16384/a.col", b, sizeof b) > 0);
    CHECK_STR(b, "host.test");
    CHECK(lobby_url_file("tnfs://host.test/dir/a.col?x=1", b, sizeof b) > 0);
    CHECK_STR(b, "a.col");
    CHECK(lobby_url_file("tnfs://host.test", b, sizeof b) == -1);
    CHECK(lobby_url_file("tnfs://host.test/dir/", b, sizeof b) == -1);
    CHECK(lobby_url_host("host.test/a.col", b, sizeof b) == -1);
    CHECK(lobby_url_file("tnfs://h/averyveryverylongname.col", b, 8) == -1);
}

static lobby_room_t room(const char *client, const char *server, uint8_t t, bool online, uint8_t players, uint8_t max) {
    lobby_room_t r = {0};
    r.appkey = t;
    r.online = online;
    r.players = players;
    r.max = max;
    strcpy(r.game, "FujiBlast");
    strcpy(r.server, "1 BOT");
    snprintf(r.server_url, sizeof r.server_url, "%s", server);
    snprintf(r.client_url, sizeof r.client_url, "%s", client);
    return r;
}

static void test_plan(void) {
    const char *col = "tnfs://apps.irata.online/fujiblast/coleco/fujiblst.col";
    const char *srv = "tcp://fujinet.online:9910/?table=blast1";
    play_plan_t p;
    lobby_room_t r = room(col, srv, 16, true, 1, 4);
    CHECK(play_plan(&r, &p) == PLAY_OK);
    CHECK_STR(p.host, "apps.irata.online");
    CHECK_STR(p.client_name, "fujiblst.col");
    CHECK_STR(p.client_path, "/FujiNet/ColecoVision/fujiblst.col");
    CHECK_STR(p.server_key, "00010110.key");
    CHECK_STR(p.name_key, "00010100.key");
    CHECK(play_start(&r) == PLAY_E_KIT);        // until the kit can fetch from TNFS and start a file

    r = room("tnfs://apps.irata.online/mule/coleco/mule.col", "http://fujinet.online:9900/?table=irata", 17, true, 0, 4);
    CHECK(play_plan(&r, &p) == PLAY_OK);
    CHECK_STR(p.server_key, "00010111.key");
    r = room("TNFS://apps.test/x/GAME.ROM", srv, 255, true, 0, 4);
    CHECK(play_plan(&r, &p) == PLAY_OK);
    CHECK_STR(p.server_key, "000101FF.key");

    r = room(col, srv, 16, false, 0, 4);
    CHECK(play_plan(&r, &p) == PLAY_E_OFFLINE);
    CHECK(play_start(&r) == PLAY_E_OFFLINE);
    r = room(col, srv, 16, true, 4, 4);
    CHECK(play_plan(&r, &p) == PLAY_E_FULL);
    r = room("", srv, 16, true, 0, 4);
    CHECK(play_plan(&r, &p) == PLAY_E_NO_CLIENT);
    r = room("https://apps.test/x/game.col", srv, 16, true, 0, 4);
    CHECK(play_plan(&r, &p) == PLAY_E_NOT_TNFS);
    r = room("tnfs://apps.test/x/game.dsk", srv, 16, true, 0, 4);
    CHECK(play_plan(&r, &p) == PLAY_E_FILE);
    r = room("tnfs://apps.test/x/.col", srv, 16, true, 0, 4);
    CHECK(play_plan(&r, &p) == PLAY_E_FILE);
    r = room("tnfs://apps.test/x/a%2fb.col", srv, 16, true, 0, 4);
    CHECK(play_plan(&r, &p) == PLAY_E_FILE);
    r = room(col, "", 16, true, 0, 4);
    CHECK(play_plan(&r, &p) == PLAY_E_SERVER);
    r = room(col, srv, 0, true, 0, 4);
    CHECK(play_plan(&r, &p) == PLAY_E_GAME);
    for (int why = PLAY_E_KIT; why <= PLAY_OK; why++) CHECK(strlen(play_words(why)) < 80);
}

// ---- the app keys on a card image ----------------------------------------------------------------
static int fd;
static bool rd(uint32_t lba, uint8_t *b) { return pread(fd, b, 512, (off_t)lba * 512) == 512; }
static bool wr(uint32_t lba, const uint8_t *b) { return pwrite(fd, b, 512, (off_t)lba * 512) == 512; }

static void test_keys(const char *image) {
    char name[16];
    CHECK(appkey_name(name, sizeof name, 0x0001, 0x01, 0x10) == 12);
    CHECK_STR(name, "00010110.key");
    appkey_name(name, sizeof name, 0xB0C1, 0x01, 0x0A);
    CHECK_STR(name, "B0C1010A.key");
    CHECK(appkey_name(name, 12, 1, 1, 0) == -1);

    if ((fd = open(image, O_RDWR)) < 0) {
        perror(image);
        failed++;
        return;
    }
    static fs_t fs;
    CHECK(fs_mount(&fs, rd) == FS_OK);
    fs_set_writer(&fs, wr);
    const char *dir = PLAY_KEYS_DIR;
    uint8_t got[600];

    CHECK(appkey_read(&fs, dir, "00010100.key", got, sizeof got) == FS_ENOFILE);
    // the player's name: written when there is none, left alone after
    CHECK(appkey_write(&fs, dir, "00010100.key", (const uint8_t *)PLAY_NAME, strlen(PLAY_NAME), true) == APPKEY_OK);
    CHECK(appkey_read(&fs, dir, "00010100.key", got, sizeof got) == (int)strlen(PLAY_NAME));
    CHECK(!memcmp(got, PLAY_NAME, strlen(PLAY_NAME)));
    CHECK(appkey_write(&fs, dir, "00010100.key", (const uint8_t *)"SOMEBODY", 8, true) == APPKEY_KEPT);
    CHECK(appkey_read(&fs, dir, "00010100.key", got, sizeof got) == (int)strlen(PLAY_NAME));

    // the room's server: written, the same again (nothing written), then another
    const char *a = "tcp://fujinet.online:9910/?table=blast1", *b = "tcp://fujinet.online:9910/?table=blast4";
    CHECK(appkey_write(&fs, dir, "00010110.key", (const uint8_t *)a, strlen(a), false) == APPKEY_OK);
    CHECK(appkey_write(&fs, dir, "00010110.key", (const uint8_t *)a, strlen(a), false) == APPKEY_SAME);
    CHECK(appkey_write(&fs, dir, "00010110.key", (const uint8_t *)b, strlen(b), false) == APPKEY_OK);
    CHECK(appkey_read(&fs, dir, "00010110.key", got, sizeof got) == (int)strlen(b) && !memcmp(got, b, strlen(b)));
    // a shorter one: the file is its new size, not the old one's
    CHECK(appkey_write(&fs, dir, "00010110.key", (const uint8_t *)"tcp://x:1", 9, false) == APPKEY_OK);
    CHECK(appkey_read(&fs, dir, "00010110.key", got, sizeof got) == 9 && !memcmp(got, "tcp://x:1", 9));

    // a .new left by a power cut is replaced, and goes
    uint16_t nm[12];
    for (int i = 0; i < 12; i++) nm[i] = (uint8_t)"00010111.new"[i];
    fs_file_t f;
    bool made;
    CHECK(fs_create(&fs, dir, nm, 12, 100, &f, &made) == FS_OK && made);
    const char *m = "http://fujinet.online:9900/?table=irata";
    CHECK(appkey_write(&fs, dir, "00010111.key", (const uint8_t *)m, strlen(m), false) == APPKEY_OK);
    CHECK(appkey_read(&fs, dir, "00010111.new", got, sizeof got) == FS_ENOFILE);
    CHECK(appkey_read(&fs, dir, "00010111.key", got, sizeof got) == (int)strlen(m));

    // what an app key can't be
    uint8_t big[APPKEY_MAX + 1];
    memset(big, 'x', sizeof big);
    CHECK(appkey_write(&fs, dir, "00010112.key", big, sizeof big, false) == APPKEY_E_ARG);
    CHECK(appkey_write(&fs, dir, "00010112.key", big, APPKEY_MAX, false) == APPKEY_OK);
    CHECK(appkey_write(&fs, dir, "00010113.key", big, 0, false) == APPKEY_E_ARG);
    CHECK(appkey_write(&fs, dir, "00010113.txt", big, 4, false) == APPKEY_E_ARG);
    close(fd);
}

int main(int argc, char **argv) {
    test_pages();
    test_plan();
    if (argc > 1) test_keys(argv[1]);
    printf("  unit: %d checks, %d failed\n", checks, failed);
    return failed ? 1 : 0;
}
