// test/pico: a UF2 onto a Pico 2 in its USB bootloader (cvpico.h), on the
// models' drives (test/host/host.c, PICO_UF2). Not an example to copy: a
// plugin for test/run.sh.
//
// It makes up a UF2 as it goes (the RP2350-E10 block, then 600 blocks of
// an image), waits for the bootloader, and writes it. After LOST or
// FAILED it looks again, and writes again when a bootloader is back. Its
// note is what happened, in order, with the blocks written at the end:
//
//   note "pico: DONE 601"            the whole UF2
//   note "pico: LOST DONE 601"       pulled out once, then the whole UF2
//   note "pico: NOT_RP2350"          a drive that isn't a Pico 2: left alone
#include <stdio.h>
#include <string.h>

#include "pico/stdlib.h"

#include "cvkernel.h"
#include "cvpico.h"
#include "cvscreen.h"
#include "cvusb.h"
#include "handoff.h"
#include "mailbox.h"             // REPORT_KIND_*
#include "rom_image.h"

#define IMAGE_BLOCKS 600

static cvs_t screen;
static uint8_t list[CVS_LIST_MAX];
static char line[64];

static void put32(uint8_t *b, uint32_t v) { b[0] = (uint8_t)v, b[1] = (uint8_t)(v >> 8), b[2] = (uint8_t)(v >> 16), b[3] = (uint8_t)(v >> 24); }

// block i of the UF2: 0 is the E10 block, 1.. the image's
static bool reader(void *ctx, uint32_t first, uint32_t count, uint8_t *buf) {
    (void)ctx;
    for (uint32_t k = 0; k < count; k++) {
        const uint32_t i = first + k;
        uint8_t *b = buf + 512 * k;
        memset(b, 0, 512);
        put32(b, 0x0A324655u), put32(b + 4, 0x9E5D5157u), put32(b + 508, 0x0AB16F30u);
        if (i == 0) {
            put32(b + 8, 0xA000), put32(b + 12, 0x10FFFF00u), put32(b + 16, 256), put32(b + 24, 2), put32(b + 28, 0xE48BFF57u);
        } else {
            put32(b + 8, 0x2000), put32(b + 12, 0x10000000u + 256 * (i - 1)), put32(b + 16, 256);
            put32(b + 20, i - 1), put32(b + 24, IMAGE_BLOCKS), put32(b + 28, 0xE48BFF59u);
            for (int j = 0; j < 256; j++) b[32 + j] = (uint8_t)(i + j);
        }
    }
    return true;
}

static void draw(canvas_t *c, bool all, void *ctx) {
    (void)all;
    (void)ctx;
    cvs_line(c, 16, 16, 224, "PICO TEST", C_LYELLOW, C_BLACK, 1);
    cvs_line(c, 16, 40, 224, line, C_WHITE, C_BLACK, 1);
}

int main(void) {
    static const cvk_config_t cfg = {rom_image, addr_line, data_bit, handoff_bin, HANDOFF_BIN_LEN};
    static const char *const names[] = {"NONE", "CHECKING", "READY", "NOT_RP2350", "RP2040", "WRITING", "DONE", "LOST", "FAILED"};
    cvk_start(&cfg);
    cvs_init(&screen);
    cvusb_start();
    snprintf(line, sizeof line, "pico:");
    int last = CVPICO_NONE;
    bool finished = false;
    uint32_t t_step = 0;
    for (;;) {
        const uint32_t t = time_us_32();
        cvk_task(t);
        cvusb_task();
        cvpico_poll();
        int kind;
        uint8_t bits;
        while (cvk_report(t, &kind, &bits))
            if (kind == REPORT_KIND_HELLO || kind == REPORT_KIND_ACK) cvs_report(&screen, kind == REPORT_KIND_HELLO, bits & 31, t);
        const int s = cvpico_state();
        if (!finished && s != last) {
            last = s;
            if (s == CVPICO_READY) cvpico_write(IMAGE_BLOCKS + 1, reader, NULL);
            if (s >= CVPICO_NOT_RP2350 && s != CVPICO_WRITING && strlen(line) + 12 < sizeof line) {
                strcat(line, " ");
                strcat(line, names[s]);
            }
            if (s == CVPICO_DONE) {
                snprintf(line + strlen(line), sizeof line - strlen(line), " %u", (unsigned)cvpico_written());
                finished = true;
            }
            if (s == CVPICO_LOST || s == CVPICO_FAILED) cvpico_again();
        }
        if (t - t_step < 20000) continue;
        t_step = t;
        cvk_note(line);
        const size_t n = cvs_update(&screen, draw, NULL, list, sizeof list, t);
        if (n) cvk_list(list, n, screen.out_full, screen.seq);
    }
}
