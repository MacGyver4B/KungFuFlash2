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

static u8 utilities_sort_dir(OPTIONS_STATE *state, OPTIONS_ELEMENT *element, u8 flags)
{
    format_path(scratch_buf, false);
    c64_send_cancel_message(scratch_buf,
        "Sorting dir.\r\n\r\n\r\n\r\n\r\nScanned/sorted: 0 / 0");
    c64_interface(false);

    cfg_file.boot_type = CFG_NONE;
    save_cfg();

    FSORTDIR sort;
    if(!sort_dir(&sort, dat_buf, crt_ram_buf))
    {
        c64_interface_sync();
        fail_to_read_sd();
    }

    cyccnt_timer_start();
    while (sort_next(&sort) && !sort.done)
    {
        if (!cyccnt_timer_elapsed_ms(125))
        {
            continue;
        }

        u8 reply = c64_interface_sync();

        sprint(scratch_buf, "%u / %u",
            (unsigned int)sort.scanned_entries, (unsigned int)sort.sorted_entries);
        c64_send_text_wait(COLOR_LIGHTGREEN, 16, 8, scratch_buf);
        c64_interface(false);

        if (reply != REPLY_OK)
        {
            break;
        }

        cyccnt_timer_start();
    }

    if (!sort_close(&sort))
    {
        c64_interface_sync();
        fail_to_read_sd();
    }

    restart_to_menu();
    return CMD_NONE;
}

// Path of the currently selected file in the SD menu
static void utility_current_path(char *path, size_t size)
{
    size_t len = strlen(cfg_file.path);
    if (len + 1 + strlen(cfg_file.file) >= size)
    {
        path[0] = 0;
        return;
    }

    strcpy(path, cfg_file.path);
    if (len == 0 || path[len-1] != '/')
    {
        path[len++] = '/';
    }
    strcpy(path + len, cfg_file.file);
}

static s8 utility_find(const char *path)
{
    for (u8 i=0; i<CFG_UTIL_MAX; i++)
    {
        CFG_UTIL *util = &cfg_file.util[i];
        if (util->name[0] && strcmp(util->path, path) == 0)
        {
            return i;
        }
    }

    return -1;
}

static s8 utility_find_free(void)
{
    for (u8 i=0; i<CFG_UTIL_MAX; i++)
    {
        if (!cfg_file.util[i].name[0])
        {
            return i;
        }
    }

    return -1;
}

static void utility_set_name(CFG_UTIL *util, const char *file)
{
    size_t len = strlen(file);
    const char *ext = strrchr(file, '.');
    if (ext && ext != file)
    {
        len = ext - file;   // Name without extension
    }

    if (len > CFG_UTIL_NAME_LEN - 1)
    {
        len = CFG_UTIL_NAME_LEN - 1;
    }

    memcpy(util->name, file, len);
    util->name[len] = 0;
}

// File option: add the selected PRG to the utility menu or remove it
static u8 utility_toggle(OPTIONS_STATE *state, OPTIONS_ELEMENT *element, u8 flags)
{
    char path[sizeof(cfg_file.util[0].path)];
    utility_current_path(path, sizeof(path));

    s8 index = utility_find(path);
    if (index >= 0)
    {
        memset(&cfg_file.util[index], 0, sizeof(cfg_file.util[index]));
    }
    else
    {
        index = utility_find_free();
        if (index < 0 || !path[0])
        {
            return handle_unsupported_ex("Utilities",
                "Utility menu is full (10 entries) or path too long",
                cfg_file.file);
        }

        CFG_UTIL *util = &cfg_file.util[index];
        utility_set_name(util, cfg_file.file);
        strcpy(util->path, path);
    }

    save_cfg();

    menu = state->prev_menu;
    return menu->dir(menu->state);
}

static void utility_add_file_option(OPTIONS_STATE *options)
{
    char path[sizeof(cfg_file.util[0].path)];
    utility_current_path(path, sizeof(path));

    options_add_text_element(options, utility_toggle,
        utility_find(path) >= 0 ? "Remove from utilities" : "Add to utilities");
}

// Start a utility like a PRG selected in the SD menu (drive emulation on).
// The current directory of the drive is the directory of the utility.
static u8 utility_start(OPTIONS_STATE *state, OPTIONS_ELEMENT *element, u8 flags)
{
    CFG_UTIL *util = &cfg_file.util[element->element_no];

    char path[sizeof(util->path)];
    strcpy(path, util->path);

    char *file = strrchr(path, '/');
    if (file)
    {
        *file++ = 0;
    }
    else
    {
        file = path;
    }

    FILINFO file_info;
    if (!dir_change(file == path || !path[0] ? "/" : path) ||
        !file_stat(file, &file_info))
    {
        return handle_unsupported_ex("Not Found",
            "Utility not found on SD card", util->path);
    }

    dir_current(cfg_file.path, sizeof(cfg_file.path));
    strncpy(cfg_file.file, file_info.fname, sizeof(cfg_file.file) - 1);
    cfg_file.file[sizeof(cfg_file.file) - 1] = 0;
    cfg_file.img.mode = DISK_MODE_FS;
    cfg_file.img.element = 0;
    cfg_file.boot_type = CFG_DISK;

    return CMD_WAIT_SYNC;
}

static u8 handle_utilities(void)
{
    if (menu != &sd_menu)
    {
        return CMD_NONE;
    }

    OPTIONS_STATE *options = options_init("Utilities");
    for (u8 i=0; i<CFG_UTIL_MAX; i++)
    {
        CFG_UTIL *util = &cfg_file.util[i];
        if (util->name[0])
        {
            OPTIONS_ELEMENT *element =
                options_add_text_element(options, utility_start, util->name);
            element->element_no = i;
        }
    }

    options_add_text_element(options, utilities_sort_dir, "Sort directory");
    options_add_dir(options, "Cancel");
    return handle_options();
}
