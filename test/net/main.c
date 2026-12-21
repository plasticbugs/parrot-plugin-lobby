// test/net: Wi-Fi through the Parrot Wi-Fi adapter (cvnet.h), on the models'
// adapter (test/wifi). Not an example to copy: a plugin for test/run.sh.
//
// It waits for the adapter, joins ParrotNet (the model's network, password
// parrot123) without saving it, fetches TEST_URL into RAM with cvnet_get()
// and adds up its bytes, then asks for a file that isn't there. Its note
// says, as it goes:
//
//   note "net: got 3000 bytes, sum 382500, then 404"
//
// with each step's words before that (net: no adapter, net: joining, ...).
#include <stdio.h>
#include <string.h>

#include "pico/stdlib.h"

#include "cvkernel.h"
#include "cvnet.h"
#include "cvscreen.h"
#include "cvusb.h"
#include "handoff.h"
#include "mailbox.h"             // REPORT_KIND_*
#include "rom_image.h"

#define TEST_URL "https://test.invalid/net/test.bin"
#define MISSING_URL "https://test.invalid/net/missing.bin"

static cvs_t screen;
static uint8_t list[CVS_LIST_MAX];
static char line[64];               // (cvk_note keeps the first 32)
static uint32_t got, sum;

static bool sink(void *ctx, const uint8_t *d, uint32_t n) {
    (void)ctx;
    for (uint32_t i = 0; i < n; i++) sum += d[i];
    got += n;
    return true;
}

static void draw(canvas_t *c, bool all, void *ctx) {
    (void)all;
    (void)ctx;
    cvs_line(c, 16, 16, 224, "NET TEST", C_LYELLOW, C_BLACK, 1);
    cvs_line(c, 16, 40, 224, line, C_WHITE, C_BLACK, 1);
}

int main(void) {
    static const cvk_config_t cfg = {rom_image, addr_line, data_bit, handoff_bin, HANDOFF_BIN_LEN};
    cvk_start(&cfg);
    cvs_init(&screen);
    cvusb_start();
    enum { WAIT, JOIN, JOINING, GET, GETTING, MISSING, DONE } step = WAIT;
    uint32_t t_step = 0;
    snprintf(line, sizeof line, "net: no adapter");
    for (;;) {
        const uint32_t t = time_us_32();
        cvk_task(t);
        cvusb_task();
        cvnet_poll();
        int kind;
        uint8_t bits;
        while (cvk_report(t, &kind, &bits))
            if (kind == REPORT_KIND_HELLO || kind == REPORT_KIND_ACK) cvs_report(&screen, kind == REPORT_KIND_HELLO, bits & 31, t);
        cvnet_wifi_t w;
        cvnet_job_t j;
        int r;
        switch (step) {
        case WAIT:
            if (cvnet_adapter() && cvnet_wifi(&w)) step = w.state == CVNET_WIFI_ONLINE ? GET : JOIN;
            break;
        case JOIN:
            if (cvnet_join("ParrotNet", "parrot123", false) == CVNET_BUSY) {
                snprintf(line, sizeof line, "net: joining");
                step = JOINING;
            }
            break;
        case JOINING:
            if ((r = cvnet_job(&j)) == CVNET_BUSY) break;
            if (r) { snprintf(line, sizeof line, "net: join: %d", r); step = DONE; }
            else step = GET;
            break;
        case GET:
            if (cvnet_get(TEST_URL, sink, NULL, 100000) == CVNET_BUSY) {
                snprintf(line, sizeof line, "net: getting");
                step = GETTING;
            }
            break;
        case GETTING:
            if ((r = cvnet_job(&j)) == CVNET_BUSY) break;
            if (r) { snprintf(line, sizeof line, "net: get: %d %d", r, j.http); step = DONE; }
            else if (cvnet_get(MISSING_URL, sink, NULL, 100000) == CVNET_BUSY) step = MISSING;
            break;
        case MISSING:
            if ((r = cvnet_job(&j)) == CVNET_BUSY) break;
            snprintf(line, sizeof line, "net: %lu bytes, sum %lu, %d", (unsigned long)got, (unsigned long)sum, j.http);
            step = DONE;
            break;
        case DONE:
            break;
        }
        if (t - t_step < 20000) continue;
        t_step = t;
        cvk_note(line);
        const size_t n = cvs_update(&screen, draw, NULL, list, sizeof list, t);
        if (n) cvk_list(list, n, screen.out_full, screen.seq);
    }
}
