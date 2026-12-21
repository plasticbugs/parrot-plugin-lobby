// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart
//
// lobby.c -- the lobby's list of rooms (lobby.h says how it comes).
#include "lobby.h"

#include <stdio.h>
#include <string.h>

int lobby_url(char *buf, size_t max, unsigned offset) {
    const int n = snprintf(buf, max, "https://" LOBBY_HOST "/view?bin=1&platform=" LOBBY_PLATFORM "&pagesize=%u&offset=%u",
                           (unsigned)LOBBY_ASK, offset);
    return n < 0 || (size_t)n >= max ? -1 : n;
}

// a NUL-padded field of w bytes into out (w bytes too): cut at its first
// NUL, or at w-1, and anything that isn't printable ASCII made a '?'
static void field(char *out, const uint8_t *p, size_t w) {
    size_t i = 0;
    for (; i + 1 < w && p[i]; i++) out[i] = p[i] >= 32 && p[i] < 127 ? (char)p[i] : '?';
    out[i] = 0;
}

int lobby_parse(const uint8_t *body, size_t n, unsigned offset, lobby_page_t *page) {
    memset(page, 0, sizeof *page);
    page->offset = (uint16_t)offset;
    if (n < LOBBY_HEAD) return LOBBY_E_SHORT;
    const unsigned count = body[0];
    if (!count || count > LOBBY_ASK) return LOBBY_E_COUNT;
    if (n != LOBBY_HEAD + (size_t)count * LOBBY_REC) return LOBBY_E_SIZE;
    const unsigned shown = count > LOBBY_PAGE ? LOBBY_PAGE : count;
    for (unsigned i = 0; i < shown; i++) {
        const uint8_t *p = body + LOBBY_HEAD + (size_t)i * LOBBY_REC;
        lobby_room_t *r = &page->room[i];
        r->appkey = p[0];
        field(r->game, p + 1, sizeof r->game);
        field(r->server, p + 18, sizeof r->server);
        field(r->server_url, p + 51, sizeof r->server_url);
        field(r->client_url, p + 116, sizeof r->client_url);
        field(r->region, p + 181, sizeof r->region);
        r->online = p[184] != 0;
        r->players = p[185];
        r->max = p[186];
    }
    page->n = (uint8_t)shown;
    page->more = count > LOBBY_PAGE;
    return LOBBY_OK;
}

int lobby_room_state(const lobby_room_t *r) {
    if (!r->online) return LOBBY_ROOM_OFFLINE;
    return r->max && r->players >= r->max ? LOBBY_ROOM_FULL : LOBBY_ROOM_OPEN;
}

const char *lobby_state_word(int state) {
    switch (state) {
    case LOBBY_ROOM_OPEN: return "Open";
    case LOBBY_ROOM_FULL: return "Full";
    default: return "Closed";
    }
}

int lobby_find(const lobby_page_t *page, const lobby_room_t *r) {
    for (int i = 0; i < page->n; i++)
        if (page->room[i].appkey == r->appkey && !strcmp(page->room[i].server_url, r->server_url)) return i;
    return -1;
}

// where the host starts ("scheme://"), or NULL
static const char *after_scheme(const char *url) {
    const char *s = strstr(url, "://");
    return s && s != url ? s + 3 : NULL;
}

int lobby_url_host(const char *url, char *buf, size_t max) {
    const char *h = after_scheme(url);
    if (!h || !max) return -1;
    size_t n = strcspn(h, ":/?#");
    if (!n || n >= max) return -1;
    memcpy(buf, h, n);
    buf[n] = 0;
    return (int)n;
}

int lobby_url_file(const char *url, char *buf, size_t max) {
    const char *h = after_scheme(url);
    if (!h || !max) return -1;
    const char *path = strchr(h, '/');
    if (!path) return -1;
    const size_t end = strcspn(path, "?#");
    const char *last = path;
    for (size_t i = 0; i < end; i++)
        if (path[i] == '/') last = path + i;
    const size_t n = (size_t)(path + end - (last + 1));
    if (!n || n >= max) return -1;
    memcpy(buf, last + 1, n);
    buf[n] = 0;
    return (int)n;
}
