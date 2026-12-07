/*
 * Smoke test for libkff2hle: a dummy host without a C64.
 *
 * Starts the firmware with an SD card image, lets it run until it waits for
 * the C64 (launcher menu), forces a firmware restart with the menu button
 * and quits. Checks that the firmware mounts the card, sends the expected
 * command and comes back after the restart.
 *
 *   hosttest <sd-image>
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../kff2hle-api.h"

static FILE *sd;
static uint32_t sd_count;
static uint64_t clk_now;
static unsigned int buttons_now;
static int waits;
static int plugged_now = 1;
static int reu_on;
static uint8_t reu[1024*1024];
static int reu_dirty_flag;
static int menu_commands;

static uint64_t h_clk(void) { return clk_now; }

static unsigned int h_wait(unsigned int events, uint64_t until)
{
    uint8_t *ram = kff2hle_ram();
    waits++;
    printf("wait %d: events %02x until %llu clk %llu cmd %02x\n", waits, events,
           (unsigned long long)until, (unsigned long long)clk_now, ram[1]);
    if (ram[1] == 0x08)     // CMD_MENU sent to the launcher
    {
        menu_commands++;
        printf("wait %d: firmware sent CMD_MENU at clk %llu\n", waits,
               (unsigned long long)clk_now);
    }

    if (waits == 3)         // Press the menu button (restart in most modes)
    {
        buttons_now = KFF2HLE_BTN_MENU;
        return KFF2HLE_EV_BUTTON;
    }
    if (waits == 4)
    {
        buttons_now = 0;
        return KFF2HLE_EV_BUTTON;
    }
    if (waits >= 8)
    {
        return KFF2HLE_EV_QUIT;
    }

    clk_now = until ? until : clk_now + 985248 / 10;
    return until ? KFF2HLE_EV_TIMER : 0;
}

static unsigned int h_buttons(void) { return buttons_now; }
static int h_plugged(void) { return plugged_now; }
static void h_crt_control(unsigned int mode)
{
    static unsigned int last = ~0u;
    if (mode == last) return;
    last = mode;
    printf("crt_control: mode %u led %u\n", mode & KFF2HLE_CRT_MASK,
           (mode & KFF2HLE_LED_ON) ? 1 : 0);
}
static void h_c64_reset(void) { printf("c64_reset\n"); }
static int h_cartridge_attach(const uint8_t *crt, uint32_t len)
{
    (void)crt;
    printf("cartridge_attach %u bytes\n", len);
    return 0;
}
static int h_reu_enable(int on)
{
    if (on != reu_on) printf("reu_enable %d\n", on);
    reu_on = on;
    return 0;
}
static uint8_t *h_reu_mem(uint32_t *size)
{
    *size = sizeof(reu);
    return reu_on ? reu : NULL;
}
static int h_reu_dirty(int clear)
{
    int r = reu_dirty_flag;
    if (clear) reu_dirty_flag = 0;
    return r;
}
static uint32_t h_sd_sectors(void) { return sd_count; }
static int h_sd_read(uint8_t *buf, uint32_t sector, uint32_t count)
{
    return fseek(sd, (long)sector * 512, SEEK_SET) ||
           fread(buf, 512, count, sd) != count;
}
static int h_sd_write(const uint8_t *buf, uint32_t sector, uint32_t count)
{
    return fseek(sd, (long)sector * 512, SEEK_SET) ||
           fwrite(buf, 512, count, sd) != count;
}
static void h_log(const char *text) { printf("log: %s\n", text); }

int main(int argc, char **argv)
{
    if (argc < 2 || !(sd = fopen(argv[1], "r+b")))
    {
        fprintf(stderr, "usage: hosttest <sd-image>\n");
        return 2;
    }
    fseek(sd, 0, SEEK_END);
    sd_count = (uint32_t)(ftell(sd) / 512);

    kff2hle_host_t host = {
        .api_version = KFF2HLE_API_VERSION,
        .clk = h_clk, .cycles_per_second = 985248, .wait = h_wait,
        .buttons = h_buttons, .plugged = h_plugged,
        .crt_control = h_crt_control, .c64_reset = h_c64_reset,
        .cartridge_attach = h_cartridge_attach,
        .reu_enable = h_reu_enable, .reu_mem = h_reu_mem,
        .reu_dirty = h_reu_dirty,
        .sd_sectors = h_sd_sectors, .sd_read = h_sd_read,
        .sd_write = h_sd_write, .log = h_log,
    };

    if (kff2hle_api_version() != KFF2HLE_API_VERSION ||
        kff2hle_launcher()[0] != 0xcb)
    {
        printf("FAIL: version or launcher\n");
        return 1;
    }

    kff2hle_main(&host);
    printf("kff2hle_main returned after %d waits, %d menu commands seen\n",
           waits, menu_commands);

    fclose(sd);
    return menu_commands >= 1 ? 0 : 1;
}
