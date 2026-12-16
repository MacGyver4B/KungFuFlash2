/*
 * apitest.arm - test of the utility API (not resident, see test/README.md)
 *
 * U "API test: clock+folder"  clock (set to 2026-12-16 12:00 if not set),
 *                             create /apitest, write /apitest/time.txt with
 *                             the time (its date on the PC shows the FatFs
 *                             time stamp), show the path
 * F "API test: file option"   on D64/PRG files: show path and file
 * O on *.TST                  copy it to APITEST.PRG and start it with the
 *                             drive emulation (c64_start_prg)
 * M on *.XYZ                  copy it to <name>.d64 in the same folder and
 *                             mount that (UTIL_MOUNT_NEW)
 * O and M also write the clock state at that moment to /apitest/o.txt and
 * /apitest/m.txt.
 */
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include "common.h"
#include "ff.h"
#include "utility_api.h"
#ifndef KFF2HLE
#include "runtime.c"
#endif

static const UTIL_SERVICES *svc;
static char text[200];

// Two digits with a leading zero (sprint has no field width)
static char *two(char *p, u8 v)
{
    p[0] = '0' + v / 10;
    p[1] = '0' + v % 10;
    p[2] = 0;
    return p;
}

// Measurement: clock state at this moment, also written to a small file
static void clock_probe(const char *file, char *out)
{
    UTIL_TIME t;
    bool valid = svc->rtc_get(&t);
    char d[3], mo[3], h[3], mi[3], s[3];
    if (valid)
    {
        svc->sprint(out, "clock %s.%s.%u %s:%s:%s", two(d, t.day), two(mo, t.month),
                    t.year, two(h, t.hour), two(mi, t.minute), two(s, t.second));
    }
    else
    {
        strcpy(out, "clock NOT SET");
    }

    FIL f;
    if (svc->file_open(&f, file, FA_WRITE|FA_CREATE_ALWAYS))
    {
        svc->file_write(&f, out, strlen(out));
        svc->file_close(&f);
    }
}

static void show_clock_folder(const char *path)
{
    UTIL_TIME t;
    bool was_set = svc->rtc_get(&t);
    if (!was_set)
    {
        UTIL_TIME now = {2026, 12, 16, 12, 0, 0, 0};
        svc->rtc_set(&now);
    }
    bool now_set = svc->rtc_get(&t);
    bool dir = svc->dir_create("/apitest");

    // File with the time as text - its date on the PC shows the FatFs time stamp
    char d[3], mo[3], h[3], mi[3], s[3];
    svc->sprint(text, "%s.%s.%u %s:%s:%s", two(d, t.day), two(mo, t.month), t.year,
                two(h, t.hour), two(mi, t.minute), two(s, t.second));
    FIL f;
    bool file = svc->file_open(&f, "/apitest/time.txt", FA_WRITE|FA_CREATE_ALWAYS);
    if (file)
    {
        u32 len = strlen(text);
        file = svc->file_write(&f, text, len) == len;
        file &= svc->file_close(&f);
    }

    char line[40];
    strcpy(line, text);
    svc->sprint(text, "API test\r\n\r\nClock was %s\r\nNow %s (%s)\r\n"
                "Folder /apitest: %s\r\nFile /apitest/time.txt: %s\r\nPath: %s",
                was_set ? "set" : "not set, set now", line,
                now_set ? "valid" : "NOT VALID", dir ? "ok" : "FAILED",
                file ? "ok" : "FAILED", path);
    svc->c64_send_warning(text);
}

static void show_file_option(const char *path, const char *file)
{
    svc->sprint(text, "API test - file option\r\n\r\nPath: %s\r\nFile: %s", path, file);
    svc->c64_send_warning(text);
}

static bool copy_file(const char *from, const char *to)
{
    FIL in, out;
    if (!svc->file_open(&in, from, FA_READ))
    {
        return false;
    }
    if (!svc->file_open(&out, to, FA_WRITE|FA_CREATE_ALWAYS))
    {
        svc->file_close(&in);
        return false;
    }

    bool ok = true;
    u32 len;
    while ((len = svc->file_read(&in, svc->buf1, svc->buf1_size)) > 0)
    {
        if (svc->file_write(&out, svc->buf1, len) != len)
        {
            ok = false;
            break;
        }
    }
    svc->file_close(&in);
    return svc->file_close(&out) && ok;
}

static void open_tst(const char *path, const char *file)
{
    char probe[40];
    clock_probe("/apitest/o.txt", probe);
    svc->sprint(text, "API test: copy to APITEST.PRG, %s", probe);
    svc->c64_send_message(text);
    if (copy_file(file, "APITEST.PRG"))
    {
        svc->c64_start_prg("APITEST.PRG", true);
    }
    else
    {
        svc->c64_send_warning("API test: copy failed");
    }
}

static u8 mount_xyz(const char *file, char *new_file, u32 size)
{
    size_t len = strlen(file);
    if (len < 4 || len >= size)
    {
        return UTIL_MOUNT_ERROR;
    }
    strcpy(new_file, file);
    strcpy(new_file + len - 3, "d64");

    char probe[40];
    clock_probe("/apitest/m.txt", probe);
    svc->sprint(text, "API test: convert to D64, %s", probe);
    svc->c64_send_message(text);
    return copy_file(file, new_file) ? UTIL_MOUNT_NEW : UTIL_MOUNT_ERROR;
}

static void apitest_init(const UTIL_SERVICES *services)
{
    svc = services;
}

__attribute__((section(".util_header"), used))
const UTIL_HEADER util_header_apitest =
{
    .magic = UTIL_MAGIC,
    .api_version = UTIL_API_VERSION,
    .util_version = 1,
    .link_addr = UTIL_SRD_BASE,
    .name = "apitest",
    .init = apitest_init,
    .items = 4,
    .item =
    {
        { .type = 'U', .entry = 0, .text = "API test: clock+folder" },
        { .type = 'F', .entry = 1, .ext = "D64PRG", .text = "API test: file option" },
        { .type = 'O', .entry = 2, .ext = "TST" },
        { .type = 'M', .entry = 3, .ext = "XYZ" }
    },
    .entries = 4,
    .entry =
    {
        (void *)show_clock_folder,
        (void *)show_file_option,
        (void *)open_tst,
        (void *)mount_xyz
    }
};
