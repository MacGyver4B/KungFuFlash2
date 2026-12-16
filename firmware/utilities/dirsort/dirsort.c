/*
 * dirsort.arm - sort the current directory of the SD card
 * (utility in the SRD SRAM, see utility_api.h)
 *
 * The sorting itself is fatsort.c (FatFs extension from KFF v1.55) without
 * changes. It needs a few FatFs internals; they come from the firmware as
 * services (UTIL_FAT), so this utility must be built with the same
 * ff.h/ffconf.h as the firmware. The menu entry "Sort directory" with
 * progress and cancel is part of this utility (formerly in the firmware,
 * menu_utilities.c).
 */

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include "common.h"
#include "fatfs.h"
#include "utility_api.h"
#include "commands.h"                // REPLY_OK
#ifndef KFF2HLE
#include "runtime.c"                 // memcpy & co. (no C library in the image)
#endif

// FAT on-disk format, as in ff.c (needed by fatsort.c)
#define AM_VOL      0x08    // Volume label
#define AM_LFN      0x0F    // LFN entry
#define AM_MASK     0x3F    // Mask of defined bits in FAT
#define DIR_Name    0       // Short file name (11-byte)
#define DIR_Attr    11      // Attribute (BYTE)
#define SZDIRE      32      // Size of a directory entry
#define DDEM        0xE5    // Deleted directory entry mark set to DIR_Name[0]
#define LLEF        0x40    // Last long entry flag in LDIR_Ord

// Firmware services (utility_api.h)
static const UTIL_SERVICES *svc;

// FatFs internals used by fatsort.c - through the firmware
static FRESULT move_window(FATFS *fs, LBA_t sect)   { return svc->fat->move_window(fs, sect); }
static FRESULT sync_window(FATFS *fs)               { return svc->fat->sync_window(fs); }
static FRESULT dir_sdi(DIR *dp, DWORD ofs)          { return svc->fat->dir_sdi(dp, ofs); }
static FRESULT dir_next(DIR *dp, int stretch)       { return svc->fat->dir_next(dp, stretch); }
static FRESULT dir_read(DIR *dp, int vol)           { return svc->fat->dir_read(dp, vol); }
static void get_fileinfo(DIR *dp, FILINFO *fno)     { svc->fat->get_fileinfo(dp, fno); }
static FRESULT dsort_opendir(DIR *dp, const TCHAR *path) { return svc->fat->f_opendir(dp, path); }
static FRESULT dsort_closedir(DIR *dp)              { return svc->fat->f_closedir(dp); }

// fatsort.c opens and closes the directory - through the firmware as well
#define f_opendir   dsort_opendir
#define f_closedir  dsort_closedir
#include "fatsort.c"
#undef f_opendir
#undef f_closedir

/******************************************************************************
* Menu entry "Sort directory" - sort the current directory, progress every
* 125 ms, a key cancels
******************************************************************************/
static char text[40];

static void sort_dir(const char *path)
{
    svc->c64_send_cancel_message(path,
        "Sorting dir.\r\n\r\n\r\n\r\n\r\nScanned/sorted: 0 / 0");
    svc->c64_interface(false);

    svc->cfg_boot_menu();

    FSORTDIR sort;
    if (f_sortdir(&sort, svc->buf1, svc->buf2) != FR_OK)
    {
        svc->c64_interface_sync();
        svc->fail_to_read_sd();
    }

    svc->timer_start();
    while (f_sortnext(&sort) == FR_OK && !sort.done)
    {
        if (!svc->timer_elapsed_ms(125))
        {
            continue;
        }

        u8 reply = svc->c64_interface_sync();

        svc->sprint(text, "%u / %u",
            (unsigned int)sort.scanned_entries, (unsigned int)sort.sorted_entries);
        svc->c64_send_text_wait(UTIL_COLOR_LIGHTGREEN, 16, 8, text);
        svc->c64_interface(false);

        if (reply != REPLY_OK)
        {
            break;
        }

        svc->timer_start();
    }

    if (f_sortclose(&sort) != FR_OK)
    {
        svc->c64_interface_sync();
        svc->fail_to_read_sd();
    }
}

/******************************************************************************
* Utility header - must be the first thing in the image (section .util_header)
******************************************************************************/
static void dirsort_init(const UTIL_SERVICES *services)
{
    svc = services;
}

__attribute__((section(".util_header"), used))
const UTIL_HEADER util_header_dirsort =
{
    .magic = UTIL_MAGIC,
    .api_version = UTIL_API_VERSION,
    .util_version = 1,
    .link_addr = UTIL_SRD_BASE,
    .size = 0,                  // set by mkutil.py
    .crc = 0,                   // set by mkutil.py
    .relocs = 0,                // set by mkutil.py
    .name = "dirsort",
    .init = dirsort_init,
    .items = 1,
    .item =
    {
        { .type = 'U', .entry = 0, .text = "Sort directory" }
    },
    .entries = 1,
    .entry =
    {
        (void *)sort_dir
    }
};
