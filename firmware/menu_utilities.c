/*
 * Copyright (c) 2019-2026 Kim Jørgensen
 *
 * This software is provided 'as-is', without any express or implied
 * warranty.  In no event will the authors be held liable for any damages
 * arising from the use of this software.
 *
 * Permission is granted to anyone to use this software for any purpose,
 * including commercial applications, and to alter it and redistribute it
 * freely, subject to the following restrictions:
 *
 * 1. The origin of this software must not be misrepresented; you must not
 *    claim that you wrote the original software. If you use this software
 *    in a product, an acknowledgment in the product documentation would be
 *    appreciated but is not required.
 * 2. Altered source versions must be plainly marked as such, and must not be
 *    misrepresented as being the original software.
 * 3. This notice may not be removed or altered from any source distribution.
 */

/******************************************************************************
* Items of the ARM utilities (utility_api.h): 'U' utility menu, 'F' file
* options, 'O' RETURN on a file the firmware does not open, 'M' filter before
* mounting. The firmware reads the headers from the files when a menu is built
* (resident utilities as well, so both are handled alike); a utility that is
* not resident is loaded when its item is used.
******************************************************************************/
// One of the extensions (3 characters each, e.g. "D64G64") matches file_name
FLASH_CODE static bool util_ext_match(const char *ext, const char *file_name)
{
    const char *dot = strrchr(file_name, '.');
    if (!dot || strlen(dot) != 4)
    {
        return false;
    }

    for (u8 i=0; i<6 && ext[i]; i+=3)
    {
        if (ff_wtoupper(dot[1]) == ext[i] && ff_wtoupper(dot[2]) == ext[i+1] &&
            ff_wtoupper(dot[3]) == ext[i+2])
        {
            return true;
        }
    }
    return false;
}

typedef struct
{
    char file[FF_MAX_LFN + 1];          // File in /utilities
    UTIL_HEADER head;                   // Its header, as read from the file
    u8 item;                            // Index in head.item[]
} UTIL_FOUND;

// Next item of the given type (file_name: matching extension) of all
// utilities, starting after file number no / item; no counts the *.arm files
FLASH_CODE static bool util_next_item(UTIL_FOUND *found, u8 *no, char type, const char *file_name)
{
    DIR dir;
    FILINFO info;
    bool ok = util_dir_first(&dir, &info, "*.arm");
    for (u8 i=0; ok && i<*no; i++)
    {
        ok = util_dir_next(&dir, &info);
    }

    bool hit = false;
    while (ok && !hit)
    {
        if (util_read_header(info.fname, &found->head))
        {
            for (; found->item < found->head.items; found->item++)
            {
                const UTIL_ITEM *item = &found->head.item[found->item];
                if (item->type == type &&
                    (!file_name || util_ext_match(item->ext, file_name)))
                {
                    strcpy(found->file, info.fname);
                    hit = true;
                    break;
                }
            }
        }

        if (!hit)
        {
            (*no)++;
            found->item = 0;
            ok = util_dir_next(&dir, &info);
        }
    }
    f_closedir(&dir);
    return hit;
}

// The entry point of a found item, the utility loaded if needed
FLASH_CODE static void * util_entry(const UTIL_FOUND *found)
{
    const UTIL_HEADER *util = util_get(found->file, &found->head);
    if (!util)
    {
        return NULL;
    }
    return util->entry[util->item[found->item].entry];
}

// Menu element of an item: element_no = file number, flags = item index
FLASH_CODE static u8 util_select(OPTIONS_STATE *state, OPTIONS_ELEMENT *element, u8 flags)
{
    UTIL_FOUND found;
    u8 no = element->element_no;
    found.item = element->flags;
    char type = element->flags & 0x80 ? 'F' : 'U';
    found.item &= 0x7f;

    char file[sizeof(cfg_file.file)];
    strcpy(file, cfg_file.file);        // selected file (file options)

    void *entry = util_next_item(&found, &no, type, type == 'F' ? file : NULL) &&
                  no == element->element_no ? util_entry(&found) : NULL;
    if (!entry)
    {
        return handle_unsupported_ex("Not Found", "Utility not found", "");
    }

    if (type == 'U')
    {
        ((void (*)(const char *))entry)(cfg_file.path);
    }
    else
    {
        ((void (*)(const char *, const char *))entry)(cfg_file.path, file);
    }
    return util_entry_done();
}

// Items of type 'U' (utility menu) or 'F' (file options of file_name)
FLASH_CODE static void util_add_items(OPTIONS_STATE *options, char type, const char *file_name)
{
    UTIL_FOUND found;
    found.item = 0;
    for (u8 no = 0; util_next_item(&found, &no, type, file_name); found.item++)
    {
        OPTIONS_ELEMENT *element = options_add_text_element(options, util_select,
                                       found.head.item[found.item].text);
        element->element_no = no;
        element->flags = found.item | (type == 'F' ? 0x80 : 0);
    }
}

// 'O': RETURN on a file the firmware does not open. False if no utility
// opens it; otherwise *cmd is the command for the menu loop.
// (noinline: runs from flash, called from sd_handle_select in the ITCM)
FLASH_CODE __attribute__((noinline)) static bool util_open(const char *file_name, u8 *cmd)
{
    UTIL_FOUND found;
    u8 no = 0;
    found.item = 0;
    if (!util_next_item(&found, &no, 'O', file_name))
    {
        return false;
    }

    void (*entry)(const char *, const char *) = util_entry(&found);
    if (!entry)
    {
        return false;
    }

    char file[sizeof(cfg_file.file)];
    strcpy(file, file_name);
    entry(cfg_file.path, file);
    *cmd = util_entry_done();
    return true;
}

// 'M': before a disk image or unknown file is mounted from the menu (current
// directory = its folder). A new file replaces the selected one in info.
// (noinline: runs from flash, called from sd_handle_select in the ITCM)
FLASH_CODE __attribute__((noinline)) static u8 util_mount(FILINFO *info)
{
    UTIL_FOUND found;
    u8 no = 0;
    found.item = 0;
    if (!util_next_item(&found, &no, 'M', info->fname))
    {
        return UTIL_MOUNT_ORIGINAL;
    }

    u8 (*entry)(const char *, char *, u32) = util_entry(&found);
    if (!entry)
    {
        return UTIL_MOUNT_ORIGINAL;
    }

    char new_file[sizeof(cfg_file.file)];
    new_file[0] = 0;
    u8 result = entry(info->fname, new_file, sizeof(new_file));
    if (!c64_interface_active())
    {
        c64_interface_sync();
    }

    if (result == UTIL_MOUNT_NEW)
    {
        new_file[sizeof(new_file) - 1] = 0;
        if (f_stat(new_file, info) != FR_OK)
        {
            return UTIL_MOUNT_ERROR;
        }
        strcpy(cfg_file.file, info->fname);
    }
    return result;
}

/******************************************************************************
* C64 programs with a KFFU table in /utilities (*.prg)
*
* Behind the BASIC line (SYS 2061) a program may carry a table with entries
* for the menus of the launcher. The firmware reads the start of each file
* whenever the utility menu is built (no RAM kept). Layout from file offset
* 14 ($080D):
*
*   $4C lo hi       JMP start
*   "KFFU"          magic
*   version (1), number of entries (1)
*   per entry: type (1), action (1), extensions (6, e.g. "D64G64",
*              0-padded), text (0-terminated, up to 24 characters)
*
* Type 'U' with action 'R': entry in the utility menu (F3) that starts the
* program.
* Type 'F' with action 'W': entry in the file options (SHIFT+RETURN) of files
* with one of the given extensions that writes the image to a disk with RFDC.
* A D64/G64 is loaded into the REU (needs g64conv.r.arm) and turned into the
* RFDC capture (R-A); a D81 (RFDC1581) is loaded as it is. Then a job block is
* left at RFDC_JOB (D81: RFDC81_JOB): "AUTO", drive (0 = the program finds the
* drive itself, never the KFF2), length of the name, name. RFDC_RET (D81:
* RFDC81_RET) keeps the folder and file to return to (R-M).
* Other types and actions are skipped.
******************************************************************************/
#define UPRG_HEAD       14              // $080D - $0801 + 2 (load address)
#define UPRG_READ       128

typedef struct
{
    u8 type;                            // 'U' utility menu, 'F' file option
    u8 action;                          // 'R' run, 'W' write image
    char ext[7];                        // e.g. "D64G64"
    char text[UTIL_TEXT_LEN + 1];
} UPRG_ENTRY;

typedef struct
{
    u8 buf[UPRG_READ];                  // start of the program file
    u32 len;
    u32 pos;                            // next entry
    u8 left;                            // entries not read yet
} UPRG_TABLE;

// Read the start of a program in /utilities and check for a KFFU table
FLASH_CODE static bool uprg_table_open(UPRG_TABLE *table, const char *file_name)
{
    char path[sizeof(UTIL_DIR) + FF_MAX_LFN + 1];
    util_path(path, file_name);

    FIL file;
    if (!file_open(&file, path, FA_READ))
    {
        return false;
    }

    u32 len = file_read(&file, table->buf, sizeof(table->buf));
    file_close(&file);

    const u8 *head = table->buf + UPRG_HEAD;    // JMP, "KFFU", version, count
    if (len < UPRG_HEAD + 9 || head[0] != 0x4c || memcmp(head + 3, "KFFU", 4) != 0)
    {
        return false;
    }

    table->len = len;
    table->pos = UPRG_HEAD + 9;
    table->left = head[8];
    return true;
}

// Next entry of the table, false at the end (or if the table is cut off)
FLASH_CODE static bool uprg_table_next(UPRG_TABLE *table, UPRG_ENTRY *entry)
{
    const u8 *buf = table->buf;
    u32 pos = table->pos;
    if (!table->left || pos + 8 >= table->len)
    {
        return false;
    }

    entry->type = buf[pos];
    entry->action = buf[pos + 1];
    memcpy(entry->ext, buf + pos + 2, 6);
    entry->ext[6] = 0;
    pos += 8;

    u8 t = 0;
    for (; pos < table->len && buf[pos]; pos++)
    {
        if (t < UTIL_TEXT_LEN)
        {
            entry->text[t++] = buf[pos];
        }
    }
    entry->text[t] = 0;

    if (pos >= table->len)              // no 0 at the end of the text
    {
        return false;
    }

    table->pos = pos + 1;
    table->left--;
    return true;
}

// File name of program no (counted like uprg_add) into cfg_file.file
FLASH_CODE static bool uprg_file(u8 no)
{
    DIR dir;
    FILINFO info;
    bool found = false;
    u8 i = 0;
    for (bool ok = util_dir_first(&dir, &info, "*.prg"); ok; ok = util_dir_next(&dir, &info))
    {
        if (i++ == no)
        {
            found = strlen(info.fname) < sizeof(cfg_file.file);
            if (found)
            {
                strcpy(cfg_file.file, info.fname);
            }
            break;
        }
    }

    f_closedir(&dir);
    return found;
}

// Start the program in cfg_file.file like a PRG from the SD menu (drive
// emulation on, the current directory of the drive is /utilities)
FLASH_CODE static u8 uprg_start(void)
{
    if (!dir_change(UTIL_DIR))
    {
        return handle_unsupported_ex("Not Found", "Utility not found", cfg_file.file);
    }

    dir_current(cfg_file.path, sizeof(cfg_file.path));
    cfg_file.img.mode = DISK_MODE_FS;
    cfg_file.img.element = 0;
    cfg_file.boot_type = CFG_DISK;
    return CMD_WAIT_SYNC;
}

// Load a D64/G64 into the REU as RFDC capture, true if it holds any track
static bool uprg_load_g64(const char *image, u8 *status)
{
    *status = reu_load_named(image);
    if (*status == DISK_STATUS_OK)
    {
        *status = rfdc_g64_to_cap();
    }

    const u8 *reu = reu_mem();
    bool any = false;
    for (u8 track=1; track<=40; track++)
    {
        any |= reu[RFDC_INFO + RFDC_INFO_USED + track] != 0;
    }
    return any;
}

// Action 'W': the selected image (in the current directory) into the REU -
// D64/G64 as RFDC capture, D81 as it is - job block, then start the program no
FLASH_CODE static u8 uprg_write_image(u8 no, const char *image)
{
    if (!reu_enabled())
    {
        return handle_unsupported_ex("Write to disk", "REU disabled (F5)", image);
    }

    bool d81 = is_d81_name(image);
    u8 status;
    bool usable = true;
    if (d81)
    {
        status = reu_load_named(image);     // any 819200/822400 byte file
    }
    else
    {
        usable = uprg_load_g64(image, &status);
    }

    if (status == DISK_STATUS_UNSUPPORTED)
    {
        return handle_unsupported_ex("Write to disk",
            "Utility g64conv.r.arm missing in folder utilities", image);
    }
    if (status != DISK_STATUS_OK || !usable)
    {
        return handle_unsupported_ex("Write to disk",
            d81 ? "Not a usable D81 image" : "Not a usable D64/G64 image", image);
    }
    reu_clear_updated();

    u8 *reu = reu_mem();
    if (!d81)
    {
        // no job of an earlier D81 left (R-M would not look there for a G64,
        // but RFDC1581 would find it)
        memset(reu + RFDC81_JOB, 0, RFDC_JOB_SIZE);
        memset(reu + RFDC81_RET, 0, RFDC_RET_SIZE);
    }

    // Job block: drive 0 - the program finds the drive itself
    u8 *job = reu + (d81 ? RFDC81_JOB : RFDC_JOB);
    memset(job, 0, RFDC_JOB_SIZE);
    memcpy(job, "AUTO", 4);
    u8 len = 0;
    for (const char *ptr = image; *ptr && len < RFDC_JOB_SIZE - 6; ptr++)
    {
        job[6 + len++] = ff_wtoupper(*ptr);
    }
    job[5] = len;

    // Folder and file to return to (R-M): "RET", path, 0, file, 0
    u8 *ret = reu + (d81 ? RFDC81_RET : RFDC_RET);
    memset(ret, 0, RFDC_RET_SIZE);
    size_t path_len = strlen(cfg_file.path), file_len = strlen(image);
    if (3 + path_len + 1 + file_len + 1 <= RFDC_RET_SIZE)
    {
        memcpy(ret, "RET", 3);
        strcpy((char *)ret + 3, cfg_file.path);
        strcpy((char *)ret + 3 + path_len + 1, image);
    }

    if (!uprg_file(no))
    {
        return handle_unsupported_ex("Not Found", "Utility not found", "");
    }
    return uprg_start();
}

// Menu entry of a program: run it or write the selected image (flags of the
// element = action)
FLASH_CODE static u8 uprg_select(OPTIONS_STATE *state, OPTIONS_ELEMENT *element, u8 flags)
{
    if (element->flags == 'W')
    {
        char image[sizeof(cfg_file.file)];
        strcpy(image, cfg_file.file);       // set by the SD menu
        return uprg_write_image(element->element_no, image);
    }

    if (!uprg_file(element->element_no))
    {
        return handle_unsupported_ex("Not Found", "Utility not found", "");
    }
    return uprg_start();
}

// Entries of the programs: type 'U' for the utility menu (file_name NULL) or
// 'F' for the file options of file_name. The element keeps the program
// number and the action.
FLASH_CODE static void uprg_add(OPTIONS_STATE *options, u8 type, const char *file_name)
{
    DIR dir;
    FILINFO info;
    u8 no = 0;
    for (bool ok = util_dir_first(&dir, &info, "*.prg"); ok; ok = util_dir_next(&dir, &info))
    {
        UPRG_TABLE table;
        UPRG_ENTRY entry;
        if (uprg_table_open(&table, info.fname))
        {
            while (uprg_table_next(&table, &entry))
            {
                bool ok = type == 'U' ? entry.type == 'U' && entry.action == 'R' :
                          entry.type == 'F' && entry.action == 'W' &&
                          util_ext_match(entry.ext, file_name);
                if (ok)
                {
                    OPTIONS_ELEMENT *element =
                        options_add_text_element(options, uprg_select, entry.text);
                    element->element_no = no;
                    element->flags = entry.action;
                }
            }
        }
        no++;
    }

    f_closedir(&dir);
}

// File options of file_name: ARM utilities ('F') and C64 programs ('F'/'W')
FLASH_CODE static void utilities_add_file_options(OPTIONS_STATE *options, const char *file_name)
{
    util_add_items(options, 'F', file_name);
    uprg_add(options, 'F', file_name);
}

static u8 handle_utilities(void)
{
    if (menu != &sd_menu)
    {
        return CMD_NONE;
    }

    OPTIONS_STATE *options = options_init("Utilities");
    uprg_add(options, 'U', NULL);       // C64 programs in /utilities
    util_add_items(options, 'U', NULL); // ARM utilities
    options_add_dir(options, "Cancel");
    return handle_options();
}
