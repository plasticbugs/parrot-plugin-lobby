// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart
//
// test/unit/unit.c -- Game Lobby's own parts on this computer: the lobby's
// pages (src/lobby.c), Play's plan and the player's name (src/play.c), and on
// a card image through the SDK's file system: the kit's app keys
// (cvappkey.h), LOBBY.SAV and the clients (src/store.c).
// test/unit/run.sh builds and runs it:
//
//   unit IMAGE      IMAGE: an empty FAT card image (tools/mkcard.sh)
#if defined(__linux__) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE             // pread, pwrite, with Linux's C library
#endif
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "cvappkey.h"
#include "lobby.h"
#include "play.h"
#include "store.h"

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
    CHECK_STR(p.file, "fujiblst.col");
    CHECK_STR(p.path, "/FujiNet/ColecoVision/fujiblst.col");
    CHECK_STR(p.temp, "fujiblst.new");
    r = room("TNFS://apps.test:16385/x/GAME.ROM", srv, 255, true, 0, 4);
    CHECK(play_plan(&r, &p) == PLAY_OK);
    CHECK_STR(p.host, "apps.test");
    CHECK_STR(p.temp, "GAME.new");

    r = room(col, srv, 16, false, 0, 4);
    CHECK(play_plan(&r, &p) == PLAY_E_OFFLINE);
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
    for (int why = PLAY_E_GAME; why <= PLAY_OK; why++) CHECK(strlen(play_words(why)) < 80);

    // what a FujiNet game is: its size, its header, FUJI at $7CFC
    CHECK(play_size_ok(32768) && play_size_ok(32768 + 8192) && play_size_ok(32768 + 12 * 8192));
    CHECK(!play_size_ok(0) && !play_size_ok(16384) && !play_size_ok(32767) && !play_size_ok(32768 + 4096));
    CHECK(!play_size_ok(32768 + 13 * 8192));
    uint8_t sec[512] = {0};
    CHECK(!play_header_ok(sec));
    sec[0] = 0xAA, sec[1] = 0x55;
    CHECK(play_header_ok(sec));
    sec[0] = 0x55, sec[1] = 0xAA;
    CHECK(play_header_ok(sec));
    CHECK(PLAY_FUJI_SECTOR == 62);
    CHECK(!play_fuji_ok(sec));
    memcpy(sec + 0xFC, "FUJI", 4);
    CHECK(play_fuji_ok(sec));
}

static void test_name(void) {
    play_name_t n;
    play_name_from(&n, (const uint8_t *)"PARROTTEST", 10);   // a key longer than a name: its first 8
    CHECK_STR(n.s, "PARROTTE");
    CHECK(n.len == 8 && n.at == 7 && play_name_ok(&n));
    play_name_from(&n, (const uint8_t *)"bob-1", 5);         // lower case made capitals, cut at the first other
    CHECK_STR(n.s, "BOB");
    CHECK(n.at == 3);
    play_name_from(&n, NULL, 0);
    CHECK(n.len == 0 && n.at == 0 && !play_name_ok(&n));

    // a keyboard: PARROTTEST typed, the name stops at 8
    const char *t = "parrottest";
    for (int i = 0; t[i]; i++) play_name_type(&n, t[i]);
    CHECK_STR(n.s, "PARROTTE");
    CHECK(!play_name_type(&n, 'X'));
    CHECK(!play_name_type(&n, '-'));
    play_name_back(&n);                                     // the last one goes
    CHECK_STR(n.s, "PARROTT");
    CHECK(n.at == 7);
    play_name_move(&n, -1), play_name_move(&n, -1);         // to the second T
    play_name_back(&n);                                     // the O before it goes
    CHECK_STR(n.s, "PARRTT");
    CHECK(n.at == 4);
    play_name_type(&n, 'o');
    CHECK_STR(n.s, "PARROTT");
    play_name_delete(&n);                                   // the one at the place
    CHECK_STR(n.s, "PARROT");
    for (int i = 0; i < 20; i++) play_name_move(&n, +1);   // no further than the empty place
    CHECK(n.at == 6);
    for (int i = 0; i < 20; i++) play_name_move(&n, -1);
    CHECK(n.at == 0);
    play_name_back(&n);                                     // nothing before the first
    CHECK_STR(n.s, "PARROT");

    // the controller: A..Z then 0..9, round again
    play_name_from(&n, NULL, 0);
    play_name_step(&n, +1);                                 // a new one at A
    CHECK_STR(n.s, "A");
    CHECK(n.at == 0);
    play_name_step(&n, -1);                                 // A down is 9
    CHECK_STR(n.s, "9");
    play_name_step(&n, +1);                                 // 9 up is A
    CHECK_STR(n.s, "A");
    play_name_move(&n, +1);
    play_name_step(&n, -1);                                 // a new one going down starts at 9
    CHECK_STR(n.s, "A9");
    CHECK(play_name_ok(&n));
    for (int i = 0; i < 26; i++) play_name_step(&n, -1);    // 9 down 26: back past 0 to J
    CHECK_STR(n.s, "AJ");
}

// ---- the card: app keys (the kit's cvappkey.h), LOBBY.SAV and the clients ------------------------
static int fd;
static bool rd(uint32_t lba, uint8_t *b) { return pread(fd, b, 512, (off_t)lba * 512) == 512; }
static bool wr(uint32_t lba, const uint8_t *b) { return pwrite(fd, b, 512, (off_t)lba * 512) == 512; }

// a file on the card, made at its size: each sector filled by fill(i, sec)
static int put_file(fs_t *fs, const char *dir, const char *name, uint32_t size, void (*fill)(uint32_t, uint8_t *)) {
    uint16_t u[64];
    fs_file_t f;
    bool made;
    int r = fs_create(fs, dir, u, store_u16(u, 64, name), size, &f, &made);
    if (r != FS_OK) return r;
    if ((r = fs_open(fs, &f)) != FS_OK) return r;
    static uint8_t sec[512];
    for (uint32_t i = 0; i < (size + 511) / 512; i++) {
        fill(i, sec);
        if ((r = fs_write_sec(fs, i, sec)) != FS_OK) return r;
    }
    return FS_OK;
}
static void fuji_game(uint32_t i, uint8_t *sec) {
    memset(sec, (int)i, 512);
    if (i == 0) sec[0] = 0xAA, sec[1] = 0x55;
    if (i == PLAY_FUJI_SECTOR) memcpy(sec + 0xFC, "FUJI", 4);
}
static void plain_game(uint32_t i, uint8_t *sec) {      // a cartridge, but not a FujiNet game
    memset(sec, (int)i, 512);
    if (i == 0) sec[0] = 0x55, sec[1] = 0xAA;
}

static void test_card(const char *image) {
    if ((fd = open(image, O_RDWR)) < 0) {
        perror(image);
        failed++;
        return;
    }
    static fs_t fs;
    static uint8_t sec[512];
    CHECK(fs_mount(&fs, rd) == FS_OK);
    fs_set_writer(&fs, wr);
    uint8_t got[CVAK_MAX];

    // the app keys: the kit's names (lower-case hex) and format (the bytes, nothing else)
    char name[16];
    cvak_name(name, CVAK_LOBBY_CREATOR, CVAK_LOBBY_APP, 255, "key");
    CHECK_STR(name, "000101ff.key");
    CHECK(cvak_read(&fs, sec, CVAK_LOBBY_CREATOR, CVAK_LOBBY_APP, CVAK_KEY_NAME, got, sizeof got) == FS_ENOFILE);
    CHECK(cvak_write(&fs, sec, CVAK_LOBBY_CREATOR, CVAK_LOBBY_APP, CVAK_KEY_NAME, (const uint8_t *)"PARROTTE", 8) == FS_OK);
    const char *a = "tcp://fujinet.online:9910/?table=blast1";
    CHECK(cvak_write(&fs, sec, CVAK_LOBBY_CREATOR, CVAK_LOBBY_APP, 16, (const uint8_t *)a, (int)strlen(a)) == FS_OK);
    CHECK(cvak_read(&fs, sec, CVAK_LOBBY_CREATOR, CVAK_LOBBY_APP, 16, got, sizeof got) == (int)strlen(a));
    CHECK(!memcmp(got, a, strlen(a)));

    // LOBBY.SAV: none yet, then written over the older copy each time
    static store_t st, st2;
    CHECK(store_load(&fs, sec, &st) == FS_OK && st.newer == -1 && !store_get(&st, "fujiblst.col"));
    CHECK(store_put(&fs, sec, &st, "fujiblst.col", 32768, 1700000000) == FS_OK && st.newer == 0 && st.count == 1);
    CHECK(store_put(&fs, sec, &st, "mule.col", 65536, 1700000100) == FS_OK && st.newer == 1 && st.count == 2);
    CHECK(store_put(&fs, sec, &st, "fujiblst.col", 40960, 1700000200) == FS_OK && st.newer == 0 && st.count == 3);
    CHECK(store_load(&fs, sec, &st2) == FS_OK && st2.count == 3 && st2.newer == 0);
    const store_ent_t *e = store_get(&st2, "fujiblst.col");
    CHECK(e && e->size == 40960 && e->modified == 1700000200);
    e = store_get(&st2, "mule.col");
    CHECK(e && e->size == 65536 && e->modified == 1700000100);
    // a copy spoilt (a power cut in its write): the other one is read
    fs_file_t f;
    CHECK(fs_find(&fs, "/PLUGINS/LOBBY.SAV", &f) == FS_OK && f.size == 1024);
    CHECK(fs_open(&fs, &f) == FS_OK);
    CHECK(rd(fs_lba(&fs, 0), sec));
    sec[100] ^= 1;
    CHECK(wr(fs_lba(&fs, 0), sec));
    CHECK(store_load(&fs, sec, &st2) == FS_OK && st2.count == 2 && st2.newer == 1);
    e = store_get(&st2, "fujiblst.col");
    CHECK(e && e->size == 32768);
    // ... and the next write goes over the spoilt one
    CHECK(store_put(&fs, sec, &st2, "barrage.col", 49152, 1700000300) == FS_OK && st2.newer == 0 && st2.count == 3);
    CHECK(store_load(&fs, sec, &st) == FS_OK && st.newer == 0 && store_get(&st, "barrage.col") && store_get(&st, "mule.col"));
    // more clients than entries: the oldest goes
    char nm[24];
    for (int i = 0; i < STORE_N + 2; i++) {
        snprintf(nm, sizeof nm, "game%02d.col", i);
        CHECK(store_put(&fs, sec, &st, nm, 32768, (uint32_t)i) == FS_OK);
    }
    CHECK(store_load(&fs, sec, &st2) == FS_OK);
    CHECK(!store_get(&st2, "game00.col") && !store_get(&st2, "game01.col") && store_get(&st2, "game02.col"));
    CHECK(store_get(&st2, "game16.col") && !store_get(&st2, "mule.col"));
    CHECK(store_put(&fs, sec, &st2, "", 1, 1) == FS_ENAME);
    CHECK(store_put(&fs, sec, &st2, "a-name-far-too-long-for-it.col", 1, 1) == FS_ENAME);

    // the clients on the card
    uint16_t u[24];
    fs_file_t d;
    bool made;
    CHECK(fs_mkdir(&fs, "/", u, store_u16(u, 24, "FujiNet"), &d, &made) == FS_OK);
    CHECK(fs_mkdir(&fs, "/FujiNet", u, store_u16(u, 24, "ColecoVision"), &d, &made) == FS_OK);
    uint32_t size = 0;
    CHECK(store_client(&fs, sec, PLAY_DIR, "fujiblst.col", &size) == FS_ENOFILE);
    CHECK(put_file(&fs, PLAY_DIR, "fujiblst.col", 40960, fuji_game) == FS_OK);
    CHECK(store_client(&fs, sec, PLAY_DIR, "fujiblst.col", &size) == FS_OK && size == 40960);
    CHECK(put_file(&fs, PLAY_DIR, "plain.col", 32768, plain_game) == FS_OK);
    CHECK(store_client(&fs, sec, PLAY_DIR, "plain.col", &size) == STORE_E_NOT_FUJI);
    CHECK(put_file(&fs, PLAY_DIR, "small.col", 16384, fuji_game) == FS_OK);
    CHECK(store_client(&fs, sec, PLAY_DIR, "small.col", &size) == STORE_E_NOT_FUJI && size == 16384);
    CHECK(store_client(&fs, sec, "/NoSuchFolder", "fujiblst.col", &size) == FS_ENOFILE);
    close(fd);
}

int main(int argc, char **argv) {
    test_pages();
    test_plan();
    test_name();
    if (argc > 1) test_card(argv[1]);
    printf("  unit: %d checks, %d failed\n", checks, failed);
    return failed ? 1 : 0;
}
