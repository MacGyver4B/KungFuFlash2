/*
 * Utilities: rarely used, time-uncritical functions as separate ARM images
 * (*.arm in /utilities on the SD card), run from the SRD SRAM (32 KB at
 * 0x38000000, otherwise unused). This keeps ITCM and flash free.
 *
 * Loading:
 * - A file name ending in ".r.arm" marks a resident utility: loaded at
 *   start-up, packed from the start of the SRD SRAM. Use it for utilities the
 *   firmware calls itself (g64conv.r.arm).
 * - All others are loaded when needed into the rest of the SRD SRAM (one at a
 *   time). For their menu entries the firmware reads only the start of the
 *   file (UTIL_HEADER with the item table).
 * Every utility is linked to UTIL_SRD_BASE and carries a list of the words
 * that hold absolute addresses; the loader adds the difference to the real
 * load address (relocation, utilities/mkutil.py).
 *
 * The firmware passes UTIL_SERVICES to init(); utilities never call into the
 * firmware directly. Compatibility: the firmware loads utilities with the
 * same or an older UTIL_API_VERSION. Services are only added at the end; a
 * utility checks services->api_version before it uses a newer one.
 *
 * Shared by the firmware and the utilities (firmware/utilities/).
 */
#ifndef UTILITY_API_H
#define UTILITY_API_H

#define UTIL_MAGIC          0x5546464bu     // "KFFU"
#define UTIL_API_VERSION    2               // 1 = prototype, other layout
#define UTIL_DIR            "/utilities"
#define UTIL_SRD_BASE       0x38000000u     // link address of every utility
#define UTIL_SRD_SIZE       (32 * 1024)
#define UTIL_NAME_LEN       12
#define UTIL_TEXT_LEN       24              // Menu text (without the 0)
#define UTIL_MAX_ITEMS      8               // Items per utility
#define UTIL_MAX_RESIDENT   8               // Resident utilities

// C64 colours for c64_send_text_wait
#define UTIL_COLOR_LIGHTRED     10
#define UTIL_COLOR_LIGHTGREEN   13

// FatFs functions for utilities that work on directories (dirsort). The
// first ones are FatFs internals - a utility using them must be built with
// the same ff.h/ffconf.h as the firmware.
typedef struct
{
    FRESULT (*move_window)(FATFS *fs, LBA_t sect);
    FRESULT (*sync_window)(FATFS *fs);
    FRESULT (*dir_sdi)(DIR *dp, DWORD ofs);
    FRESULT (*dir_next)(DIR *dp, int stretch);
    FRESULT (*dir_read)(DIR *dp, int vol);
    void (*get_fileinfo)(DIR *dp, FILINFO *fno);
    FRESULT (*f_opendir)(DIR *dp, const TCHAR *path);
    FRESULT (*f_closedir)(DIR *dp);
} UTIL_FAT;

typedef struct
{
    u16 year;               // e.g. 2026
    u8 month;               // 1-12
    u8 day;                 // 1-31
    u8 hour;                // 0-23
    u8 minute;              // 0-59
    u8 second;              // 0-59
    u8 reserved;
} UTIL_TIME;

// Firmware services for the utilities, passed to init(). New services are
// only added at the end.
typedef struct
{
    u32 api_version;
    const UTIL_FAT *fat;

    // C64 screen (launcher) - for menu entries that run for a while. While
    // the utility works, the C64 interface is off (c64_interface(false));
    // c64_interface_sync() switches it on and returns the reply of the C64
    // (REPLY_OK, otherwise e.g. a key was pressed to cancel).
    void (*c64_send_message)(const char *text);         // message, OK to go on
    void (*c64_send_warning)(const char *text);         // warning, OK to go on
    void (*c64_send_cancel_message)(const char *title, const char *text);
    void (*c64_send_text_wait)(u8 color, u8 x, u8 y, const char *text);
    void (*c64_interface)(bool state);
    u8 (*c64_interface_sync)(void);
    void (*sprint)(char *buf, const char *fmt, ...);

    // Log like the firmware log (USB or serial), only in builds with log
    // output (VERB >= V_LOG), otherwise empty
    void (*log)(const char *fmt, ...);

    // Time
    void (*timer_start)(void);
    bool (*timer_elapsed_ms)(u32 ms);

    // Back to the menu
    bool (*cfg_boot_menu)(void);            // after a restart start in the menu
    void (*restart_to_menu)(void);          // does not return
    void (*fail_to_read_sd)(void);          // message, then back to the menu

    // Work buffers, free while a menu entry runs
    u8 *buf1;
    u32 buf1_size;
    u8 *buf2;
    u32 buf2_size;

    // Files on the SD card
    bool (*file_open)(FIL *file, const char *file_name, u8 mode);
    u32 (*file_read)(FIL *file, void *buffer, size_t bytes);
    u32 (*file_write)(FIL *file, void *buffer, size_t bytes);
    bool (*file_close)(FIL *file);

    // Create a folder (path absolute or relative to the current directory);
    // true if it exists afterwards
    bool (*dir_create)(const char *path);

    // Clock. rtc_get() returns false if the clock was not set since the
    // C64 was switched on (the KFF2 has no battery). Where the time comes
    // from (entered, network) does not matter to a utility.
    bool (*rtc_get)(UTIL_TIME *time);
    void (*rtc_set)(const UTIL_TIME *time);

    // Start a program file (current directory) on the C64 when the entry
    // returns, instead of going back to the menu: with the disk drive
    // emulation on (like RETURN on a PRG) or off (like "Load")
    void (*c64_start_prg)(const char *file, bool drive_emulation);

    // REU memory (1 MB) and its "updated" flag, length of a G64 in the REU
    u8 * (*reu_mem)(void);
    void (*reu_clear_updated)(void);
    u32 (*reu_g64_length)(void);
} UTIL_SERVICES;

/*
 * Items: where a utility appears in the launcher. The same types as in the
 * KFFU table of C64 programs in /utilities. The entry is called with the
 * current directory of the menu as path ("/" based); afterwards the firmware
 * goes back to the menu (or starts a program, see c64_start_prg).
 *
 * 'U' utility menu (F3)                      void (const char *path)
 * 'F' file options (SHIFT+RETURN) of files   void (const char *path,
 *     with one of the extensions                   const char *file)
 * 'O' RETURN on a file with one of the       void (const char *path,
 *     extensions that the firmware does not        const char *file)
 *     open itself (e.g. SID player)
 * 'M' RETURN on a disk image or unknown file u8 (const char *file,
 *     with one of the extensions, before the       char *new_file, u32 size)
 *     firmware mounts it (only from the menu, not from the drive
 *     emulation). The entry may create a new file in the same folder and
 *     return UTIL_MOUNT_NEW with its name in new_file; from then on the copy
 *     is used. Called in the folder of the file.
 */
typedef struct
{
    char type;                      // 'U', 'F', 'O', 'M'
    u8 entry;                       // Index in entry[]
    char ext[6];                    // 'F', 'O', 'M': up to two extensions,
                                    // e.g. "D64G64", 0-padded
    char text[UTIL_TEXT_LEN + 1];   // 'U', 'F': text in the menu
} UTIL_ITEM;

typedef enum
{
    UTIL_MOUNT_ORIGINAL = 0,        // nothing to do, mount the file
    UTIL_MOUNT_NEW,                 // mount new_file instead
    UTIL_MOUNT_ERROR                // could not convert, do not mount
} UTIL_MOUNT;

typedef struct
{
    u32 magic;              // UTIL_MAGIC
    u16 api_version;        // UTIL_API_VERSION
    u16 util_version;
    u32 link_addr;          // UTIL_SRD_BASE (set by the linker script)
    u32 size;               // Size of the image (header, code, data, bss)
    u32 crc;                // CRC-32 of the image with this field = 0
    u32 relocs;             // Number of relocations (u32 offsets of the
                            // words to adjust, after the image in the file)
    char name[UTIL_NAME_LEN];
    void (*init)(const UTIL_SERVICES *services);
    u32 reserved[4];
    u32 items;              // Number of items
    UTIL_ITEM item[UTIL_MAX_ITEMS];
    u32 entries;            // Number of entry points
    void *entry[];          // Entry points, meaning defined per utility
} UTIL_HEADER;

// g64conv.r.arm - D64 <-> G64 in the REU (REU commands R-L, R-S) and RFDC
// capture <-> G64 (R-G, R-A, R-N). New entries are only added at the end; the
// firmware checks each entry against entries (an older g64conv.r.arm without
// the RFDC entries still converts D64).
typedef enum
{
    G64C_D64_TO_G64 = 0,    // u8 (FIL *file, u32 size)     -> DISK_STATUS_*
    G64C_G64_TO_D64,        // u8 (FIL *file)               -> DISK_STATUS_*
    G64C_IS_LOSSLESS,       // bool (void)
    G64C_ALIGN,             // void (void)  G64 in the REU write-ready for RFDC
    G64C_CAP_TO_G64,        // u8 (void)  R-G               -> DISK_STATUS_*
    G64C_G64_TO_CAP,        // u8 (void)  R-A               -> DISK_STATUS_*
    G64C_DISK_NAME,         // void (char *out)  R-N
    G64C_ENTRIES
} G64C_ENTRY;

#endif
