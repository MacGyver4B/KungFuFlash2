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
static bool util_ext_match(const char *ext, const char *file_name)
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
static bool util_next_item(UTIL_FOUND *found, u8 *no, char type, const char *file_name)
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
static void * util_entry(const UTIL_FOUND *found)
{
    const UTIL_HEADER *util = util_get(found->file, &found->head);
    if (!util)
    {
        return NULL;
    }
    return util->entry[util->item[found->item].entry];
}

// Menu element of an item: element_no = file number, flags = item index
static u8 util_select(OPTIONS_STATE *state, OPTIONS_ELEMENT *element, u8 flags)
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
static void util_add_items(OPTIONS_STATE *options, char type, const char *file_name)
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
__attribute__((noinline)) static bool util_open(const char *file_name, u8 *cmd)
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
__attribute__((noinline)) static u8 util_mount(FILINFO *info)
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

// File options of file_name ('F')
static void utilities_add_file_options(OPTIONS_STATE *options, const char *file_name)
{
    util_add_items(options, 'F', file_name);
}

static u8 handle_utilities(void)
{
    if (menu != &sd_menu)
    {
        return CMD_NONE;
    }

    OPTIONS_STATE *options = options_init("Utilities");
    util_add_items(options, 'U', NULL);
    options_add_dir(options, "Cancel");
    return handle_options();
}
