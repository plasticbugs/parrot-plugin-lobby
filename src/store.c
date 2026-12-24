// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart
//
// store.c -- the clients on the card, and Game Lobby's save (store.h).
#if defined(__linux__) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE             // strnlen, with Linux's C library
#endif
#include "store.h"

#include <stdio.h>
#include <string.h>

#include "play.h"

#define MAGIC "GLOBBY01"

static uint32_t crc32(const uint8_t *p, size_t n) {
    uint32_t c = 0xFFFFFFFFu;
    while (n--) {
        c ^= *p++;
        for (int k = 0; k < 8; k++) c = c & 1 ? (c >> 1) ^ 0xEDB88320u : c >> 1;
    }
    return ~c;
}

static uint32_t get32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static void put32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

int store_u16(uint16_t *u, int max, const char *s) {
    int n = 0;
    while (s[n] && n < max) {
        u[n] = (uint8_t)s[n];
        n++;
    }
    return n;
}

// a copy that checks out: its count, else 0
static uint32_t copy_ok(uint8_t *sec) {
    if (memcmp(sec, MAGIC, 8)) return 0;
    const uint32_t want = get32(sec + 12);
    put32(sec + 12, 0);
    const uint32_t got = crc32(sec, 512);
    put32(sec + 12, want);
    return got == want ? get32(sec + 8) : 0;
}

static void copy_read(const uint8_t *sec, store_t *s) {
    for (int i = 0; i < STORE_N; i++) {
        const uint8_t *p = sec + 16 + 32 * i;
        memcpy(s->e[i].name, p, STORE_NAME);
        s->e[i].name[STORE_NAME - 1] = 0;
        s->e[i].size = get32(p + 24);
        s->e[i].modified = get32(p + 28);
    }
}

static const char save_path[] = STORE_DIR "/" STORE_FILE;

int store_load(fs_t *fs, uint8_t *sec, store_t *s) {
    memset(s, 0, sizeof *s);
    s->newer = -1;
    fs_file_t f;
    int r = fs_find(fs, save_path, &f);
    if (r == FS_ENOFILE || r == FS_ENOTDIR || (r == FS_OK && (f.is_dir || f.size < 1024))) return FS_OK;
    if (r != FS_OK) return r;
    if ((r = fs_open(fs, &f)) != FS_OK) return r;
    for (int k = 0; k < 2; k++) {
        const uint32_t lba = fs_lba(fs, (uint32_t)k);
        if (!lba || !fs->read(lba, sec)) return FS_EIO;
        const uint32_t n = copy_ok(sec);
        if (n && (s->newer < 0 || (int32_t)(n - s->count) > 0)) {
            s->count = n;
            s->newer = k;
            copy_read(sec, s);
        }
    }
    return FS_OK;
}

const store_ent_t *store_get(const store_t *s, const char *name) {
    for (int i = 0; i < STORE_N; i++)
        if (s->e[i].name[0] && !strcmp(s->e[i].name, name)) return &s->e[i];
    return NULL;
}

int store_put(fs_t *fs, uint8_t *sec, store_t *s, const char *name, uint32_t size, uint32_t modified) {
    if (!name[0] || strlen(name) >= STORE_NAME) return FS_ENAME;
    // its entry, the newest first: the one it had, or a free one, or the oldest goes
    int at = -1;
    for (int i = 0; i < STORE_N; i++)
        if (!strcmp(s->e[i].name, name)) at = i;
    if (at < 0) {
        for (int i = 0; i < STORE_N && at < 0; i++)
            if (!s->e[i].name[0]) at = i;
        if (at < 0) at = STORE_N - 1;
    }
    for (int i = at; i > 0; i--) s->e[i] = s->e[i - 1];
    memset(&s->e[0], 0, sizeof s->e[0]);
    snprintf(s->e[0].name, STORE_NAME, "%s", name);
    s->e[0].size = size;
    s->e[0].modified = modified;

    // the file: 1024 bytes, made once (and /PLUGINS if it isn't there)
    fs_file_t f;
    bool made;
    uint16_t u[16];
    int r = fs_find(fs, save_path, &f);
    if (r == FS_OK && (f.is_dir || f.size < 1024)) return FS_ENAME;     // (not ours)
    if (r != FS_OK) {
        if ((r = fs_mkdir(fs, "/", u, store_u16(u, 16, &STORE_DIR[1]), &f, &made)) != FS_OK) return r;
        if ((r = fs_create(fs, STORE_DIR, u, store_u16(u, 16, STORE_FILE), 1024, &f, &made)) != FS_OK) return r;
        s->newer = -1;
    }
    if ((r = fs_open(fs, &f)) != FS_OK) return r;
    memset(sec, 0, 512);
    memcpy(sec, MAGIC, 8);
    put32(sec + 8, s->count + 1);
    for (int i = 0; i < STORE_N; i++) {
        uint8_t *p = sec + 16 + 32 * i;
        memcpy(p, s->e[i].name, strnlen(s->e[i].name, STORE_NAME - 1));
        put32(p + 24, s->e[i].size);
        put32(p + 28, s->e[i].modified);
    }
    put32(sec + 12, crc32(sec, 512));
    const int k = s->newer == 0 ? 1 : 0;           // over the older copy
    if ((r = fs_write_sec(fs, (uint32_t)k, sec)) != FS_OK) return r;
    s->count++;
    s->newer = k;
    return FS_OK;
}

int store_client(fs_t *fs, uint8_t *sec, const char *dir, const char *name, uint32_t *size) {
    char path[128];
    snprintf(path, sizeof path, "%s/%s", dir, name);
    fs_file_t f;
    int r = fs_find(fs, path, &f);
    if (r == FS_ENOTDIR) return FS_ENOFILE;
    if (r != FS_OK) return r;
    if (f.is_dir) return FS_ENOFILE;
    *size = (uint32_t)f.size;
    if (!play_size_ok(*size)) return STORE_E_NOT_FUJI;
    if ((r = fs_open(fs, &f)) != FS_OK) return r;
    uint32_t lba = fs_lba(fs, 0);
    if (!lba || !fs->read(lba, sec)) return FS_EIO;
    if (!play_header_ok(sec)) return STORE_E_NOT_FUJI;
    lba = fs_lba(fs, PLAY_FUJI_SECTOR);
    if (!lba || !fs->read(lba, sec)) return FS_EIO;
    return play_fuji_ok(sec) ? FS_OK : STORE_E_NOT_FUJI;
}
