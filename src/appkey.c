// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart
//
// appkey.c -- FujiNet app keys on the card (appkey.h says what they are).
#include "appkey.h"

#include <stdio.h>
#include <string.h>

int appkey_name(char *buf, size_t max, uint16_t creator, uint8_t app, uint8_t key) {
    const int n = snprintf(buf, max, "%04X%02X%02X.key", creator, app, key);
    return n < 0 || (size_t)n >= max ? -1 : n;
}

// an ASCII name as fsro takes it (UTF-16 units): its length, or -1
static int name16(const char *s, uint16_t *out, int max) {
    int n = 0;
    for (; s[n]; n++) {
        if (n == max) return -1;
        out[n] = (uint8_t)s[n];
    }
    return n;
}

int appkey_folder(fs_t *fs, const char *path) {
    // "/FujiNet/Settings": "/FujiNet" in "", then "Settings" in "/FujiNet"
    char parent[96] = "";
    const char *p = path;
    while (*p == '/') p++;
    while (*p) {
        const size_t len = strcspn(p, "/");
        uint16_t nm[32];
        if (len > sizeof nm / sizeof nm[0] || strlen(parent) + 1 + len >= sizeof parent) return APPKEY_E_ARG;
        for (size_t i = 0; i < len; i++) nm[i] = (uint8_t)p[i];
        fs_file_t f;
        bool made;
        if (fs_mkdir(fs, parent, nm, (int)len, &f, &made) != FS_OK) return APPKEY_E_CARD;
        const size_t at = strlen(parent);
        parent[at] = '/';
        memcpy(parent + at + 1, p, len);
        parent[at + 1 + len] = 0;
        p += len;
        while (*p == '/') p++;
    }
    return APPKEY_OK;
}

// the file `name` in dir: its first sector into sec (zeros past its size),
// and its size; < 0 if it isn't there or won't read
static int first_sector(fs_t *fs, const char *dir, const char *name, uint8_t sec[512], uint32_t *size) {
    char path[128];
    if ((size_t)snprintf(path, sizeof path, "%s/%s", dir, name) >= sizeof path) return APPKEY_E_ARG;
    fs_file_t f;
    int r = fs_find(fs, path, &f);
    if (r != FS_OK) return r;
    if (f.is_dir) return FS_ENAME;
    *size = (uint32_t)f.size;
    memset(sec, 0, 512);
    if (!f.size) return FS_OK;
    if ((r = fs_open(fs, &f)) != FS_OK) return r;
    const uint32_t lba = fs_lba(fs, 0);
    if (!lba || !fs->read(lba, sec)) return FS_EIO;
    if (f.size < 512) memset(sec + f.size, 0, 512 - (size_t)f.size);
    return FS_OK;
}

int appkey_read(fs_t *fs, const char *dir, const char *name, uint8_t *buf, size_t max) {
    uint8_t sec[512];
    uint32_t size = 0;
    const int r = first_sector(fs, dir, name, sec, &size);
    if (r < 0) return r;
    const size_t n = size < max ? size : max;
    memcpy(buf, sec, n < 512 ? n : 512);
    return (int)(n < 512 ? n : 512);
}

int appkey_write(fs_t *fs, const char *dir, const char *name, const uint8_t *data, size_t n, bool keep_old) {
    if (!data || !n || n > APPKEY_MAX) return APPKEY_E_ARG;
    const size_t ln = strlen(name);
    if (ln < 5 || ln > 32 || strcmp(name + ln - 4, ".key")) return APPKEY_E_ARG;
    if (appkey_folder(fs, dir) != APPKEY_OK) return APPKEY_E_CARD;

    uint8_t sec[512];
    uint32_t size = 0;
    int r = first_sector(fs, dir, name, sec, &size);
    if (r == FS_OK) {
        if (keep_old) return APPKEY_KEPT;
        if (size == n && !memcmp(sec, data, n)) return APPKEY_SAME;
    } else if (r != FS_ENOFILE) {
        return APPKEY_E_CARD;
    }
    const bool old = r == FS_OK;

    uint16_t key16[32], new16[32];
    char newname[33];
    memcpy(newname, name, ln - 4);
    strcpy(newname + ln - 4, ".new");
    const int nk = name16(name, key16, 32), nn = name16(newname, new16, 32);
    if (nk < 0 || nn < 0) return APPKEY_E_ARG;

    // a .new left by a write that a power cut stopped: start it again
    r = fs_delete(fs, dir, new16, nn);
    if (r != FS_OK && r != FS_ENOFILE) return APPKEY_E_CARD;
    fs_file_t f;
    bool made = false;
    if (fs_create(fs, dir, new16, nn, (uint32_t)n, &f, &made) != FS_OK || !made) return APPKEY_E_CARD;
    memset(sec, 0, sizeof sec);
    memcpy(sec, data, n);
    if (fs_open(fs, &f) != FS_OK || fs_write_sec(fs, 0, sec) != FS_OK) return APPKEY_E_CARD;
    if (old && fs_delete(fs, dir, key16, nk) != FS_OK) return APPKEY_E_CARD;
    if (fs_rename(fs, dir, new16, nn, key16, nk) != FS_OK) return APPKEY_E_CARD;
    return APPKEY_OK;
}
