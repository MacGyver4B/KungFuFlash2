/*
 * Copyright (c) 2019-2026 Kim Jørgensen
 * Copyright (c) 2026 Holger Gryska & natas666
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

static void sd_format_size(char *buffer, u32 size)
{
    char units[] = "BKmg";
    char *unit = units;

    while (size >= 1000)
    {
        size += 24;
        size /= 1024;
        unit++;
    }

    if (size < 100)
    {
        *buffer++ = ' ';
    }
    if (size < 10)
    {
        *buffer++ = ' ';
    }

    sprint(buffer, " %u%c", size, *unit);
}

static void sd_format_element(char *buffer, FILINFO *info)
{
    *buffer++ = ' ';

    // Element name
    const u8 filename_len = (ELEMENT_LENGTH-1)-5;
    to_petscii_pad(buffer, info->fname, filename_len);
    buffer += filename_len;

    // Element type or size
    if (info->fattrib & AM_DIR)
    {
        sprint(buffer, "  dir");
    }
    else
    {
        sd_format_size(buffer, info->fsize);
    }
}

static void sd_send_not_found(SD_STATE *state)
{
    to_petscii_pad(scratch_buf, " no files found", ELEMENT_LENGTH);
    if (state->search[0])
    {
        scratch_buf[0] = SELECTED_ELEMENT;
    }

    c64_send_data(scratch_buf, ELEMENT_LENGTH);
}

FLASH_CODE static u8 sd_send_page(SD_STATE *state, u8 selected_element)
{
    bool send_dot_dot = !state->in_root && state->page_no == 0;
    bool send_not_found = state->page_no == 0;

    FILINFO file_info;
    u8 element;
    for (element=0; element<MAX_ELEMENTS_PAGE; element++)
    {
        if (send_dot_dot)
        {
            file_info.fname[0] = '.';
            file_info.fname[1] = '.';
            file_info.fname[2] = 0;
            file_info.fattrib = AM_DIR;
            send_dot_dot = false;
        }
        else
        {
            if (!dir_read(&state->end_page, &file_info))
            {
                file_info.fname[0] = 0;
            }

            if (file_info.fname[0])
            {
                send_not_found = false;
            }
            else
            {
                // End of dir
                dir_close(&state->end_page);
                state->dir_end = true;

                if (send_not_found)
                {
                    sd_send_not_found(state);
                }

                send_page_end();
                break;
            }
        }

        sd_format_element(scratch_buf, &file_info);
        if (element == selected_element)
        {
            scratch_buf[0] = SELECTED_ELEMENT;
        }

        c64_send_data(scratch_buf, ELEMENT_LENGTH);
    }

    return element;
}

FLASH_CODE static void sd_dir_open(SD_STATE *state)
{
    // Append star to end of search string
    size_t search_len = strlen(state->search);
    if (search_len && state->search[search_len-1] != '*')
    {
        state->search[search_len] = '*';
        state->search[search_len + 1] = 0;
    }

    if (!dir_open(&state->start_page, state->search))
    {
        fail_to_read_sd();
    }

    state->end_page = state->start_page;
    state->page_no = 0;
    state->dir_end = false;
}

static void sd_send_prg_message(const char *message)
{
    c64_send_prg_message(message);
    c64_interface(false);
}

static void sd_send_warning_restart(const char *message, const char *filename)
{
    c64_interface_sync();
    sprint(scratch_buf, "%s\r\n\r\n%s", message, filename);
    c64_send_warning(scratch_buf);
    restart_to_menu();
}

static u8 sd_parse_file_number(char *filename, u8 *extension)
{
    u8 pos = *extension-1;
    if (pos <= 5 || filename[pos--] != ')')
    {
        return 0;
    }

    u8 number;
    if (filename[pos] >= '0' && filename[pos] <= '9')
    {
        number = filename[pos--] - '0';
    }
    else
    {
        return 0;
    }

    if (filename[pos] >= '0' && filename[pos] <= '9')
    {
        number += (filename[pos--] - '0') * 10;
    }

    if (filename[pos--] != '(' || filename[pos] != ' ')
    {
        return 0;
    }

    *extension = pos;
    return number;
}

static bool sd_generate_new_filename(char *filename, char *file_extension)
{
    u8 extension;
    u8 length = get_filename_length(filename, &extension);
    if (length <= extension)
    {
        return false;
    }

    u8 file_number = sd_parse_file_number(filename, &extension);
    if (++file_number >= 100)
    {
        return false;
    }

    if (length < (sizeof(cfg_file.file)-5))
    {
        sprint(filename + extension, " (%u).%s", file_number, file_extension);
        return true;
    }

    return false;
}

FLASH_CODE static u8 save_updated_file(u8 flags, char *filename, char *ext, bool (*write_fn)(FIL *))
{
    sd_send_prg_message("Saving updated image.");

    if (!(flags & SELECT_FLAG_OVERWRITE))
    {
        FILINFO file_info;
        do
        {
            if (!sd_generate_new_filename(filename, ext))
            {
                if (!load_cfg())
                {
                    restart_to_menu();
                }
                sd_send_warning_restart("Failed to generate new filename for", filename);
            }
        }
        while (file_stat(filename, &file_info));
    }

    FIL file;
    u8 res = 0;
    if (!file_open(&file, filename, FA_WRITE | FA_CREATE_ALWAYS) ||
        !(res = write_fn(&file)))
    {
        sd_send_warning_restart("Failed to write image", filename);
    }
    file_close(&file);
    return res;
}

FLASH_CODE static bool write_crt_file(FIL *file)
{
    return (crt_write_header(file, CRT_EASYFLASH, 1, 0, "EASYFLASH") &&
            crt_write_file(file));
}

FLASH_CODE static void sd_handle_save_updated_crt(u8 flags)
{
    sd_send_prg_message("Saving image.");
    if (!load_cfg())
    {
        restart_to_menu();
    }

    u8 banks = save_updated_file(flags, cfg_file.file, "crt", write_crt_file);
    crt_buf_valid(banks);
    save_cfg();
    restart_to_menu();
}

FLASH_CODE static bool reu_write_d64(FIL *file)
{
    return g64_to_d64(file) == DISK_STATUS_OK;
}

static bool reu_write_d81(FIL *file)
{
    u32 length = reu_d81_length();
    return file_write(file, reu_mem(), length) == length;
}

// Give filename the extension ext. True if it was changed.
static bool sd_set_extension(char *filename, const char *ext)
{
    size_t len = strlen(filename);
    size_t dot = len;
    while (dot && filename[dot-1] != '.' && filename[dot-1] != '/')
    {
        dot--;
    }
    if (dot && filename[dot-1] == '.')
    {
        const char *old = filename + dot;
        if (strlen(old) == 3 && (old[0] | 0x20) == ext[0] &&
            (old[1] | 0x20) == ext[1] && (old[2] | 0x20) == ext[2])
        {
            return false;
        }
        dot--;
    }
    else
    {
        dot = len;
    }
    if (dot + 4 >= sizeof(cfg_file.reu.file))
    {
        return false;
    }
    sprint(filename + dot, ".%s", ext);
    return true;
}

FLASH_CODE static void sd_handle_save_updated_reu(u8 flags)
{
    if (!(flags & SELECT_FLAG_CANCEL))
    {
        // A G64 in the REU (e.g. from RFDC) goes to D64 if that is lossless, else G64;
        // a D81 (RFDC1581) to D81
        const char *ext = reu_image_extension();
        if (sd_set_extension(cfg_file.reu.file, ext))
        {
            flags &= ~SELECT_FLAG_OVERWRITE;    // Other format: new file
        }
        save_updated_file(flags, cfg_file.reu.file, (char *)ext,
                          ext[1] == '6' ? reu_write_d64 :
                          ext[1] == '8' ? reu_write_d81 : reu_write_file);
    }
    reu_clear_updated();
    save_cfg();
    restart_to_menu();
}

FLASH_CODE static void sd_handle_save_updated_sram(u8 flags)
{
    if (!(flags & SELECT_FLAG_CANCEL))
    {
        save_updated_file(flags, options_filename, "ram", sram_write_file);
    }
    sram_save_req = false;
    restart_to_menu();
}

static bool sd_crt_updated(SD_STATE *state)
{
    if (cfg_file.boot_type != CFG_CRT ||
        cfg_file.crt.type != CRT_EASYFLASH ||
        !cfg_file.file[0] ||
        !crt_buf_is_updated() ||
        state->ignore_crt_updated)
    {
        return false;
    }

    state->ignore_crt_updated = true;   // Don't ask to save file again
    return true;
}

FLASH_CODE static bool sd_reu_updated(SD_STATE *state)
{
    if ((cfg_file.flags & CFG_FLAG_REU_DISABLED) ||
        cfg_file.boot_type == CFG_CRT ||
        !reu_is_updated())
    {
        return false;
    }
    reu_clear_updated();                // Don't ask to save file again
    FILINFO file_info;
    if (!chdir_reu() || !file_stat(cfg_file.reu.file, &file_info))
    {
        sprint(cfg_file.reu.file, "kff.%s", reu_image_extension());
        strcpy(cfg_file.reu.path, "/");
        dir_change("/");
    }
    return true;
}

FLASH_CODE static u8 sd_handle_dir(SD_STATE *state)
{
    if (sd_crt_updated(state))
    {
        return handle_unsaved_crt(cfg_file.file, sd_handle_save_updated_crt);
    }
    if (sd_reu_updated(state))
    {
        return handle_unsaved_image(cfg_file.reu.file, sd_handle_save_updated_reu);
    }
    if (sram_save_req)
    {
        strcpy(options_filename, cfg_file.file);
        strcpy(options_filename + strlen(options_filename) - 3, SRAM_FILE_EXTENSION);

        return handle_unsaved_image(options_filename, sd_handle_save_updated_sram);
    }

    sd_dir_open(state);

    dir_current(cfg_file.path, sizeof(cfg_file.path));
    state->in_root = format_path(scratch_buf, false);
    scratch_buf[0] = state->search[0] ? SEARCH_SUPPORTED : CLEAR_SEARCH;
    dbg("Reading path %s", cfg_file.path);

    // Search for last selected element
    FILINFO file_info;
    bool found = false;
    u8 selected_element = MAX_ELEMENTS_PAGE;

    if (cfg_file.file[0])
    {
        DIR_t first_page = state->start_page;
        while (true)
        {
            u8 element = 0;
            if (!state->in_root && state->page_no == 0)
            {
                element++;
            }

            for (; element<MAX_ELEMENTS_PAGE; element++)
            {
                if (!dir_read(&state->end_page, &file_info))
                {
                    file_info.fname[0] = 0;
                }

                if (!file_info.fname[0])
                {
                    break;
                }

                if (strcmp(cfg_file.file, file_info.fname) == 0)
                {
                    found = true;
                    break;
                }
            }

            if (found)
            {
                state->end_page = state->start_page;
                selected_element = element;
                break;
            }

            if (!file_info.fname[0])
            {
                state->start_page = first_page;
                state->end_page = first_page;
                state->page_no = 0;
                break;
            }

            state->start_page = state->end_page;
            state->page_no++;
        }
    }

    if (!found)
    {
        cfg_file.file[0] = 0;
    }
    else if (cfg_file.img.element != ELEMENT_NOT_SELECTED)
    {
        u8 file_type = get_file_type(&file_info);
        if (file_type == FILE_D64)
        {
            menu = d64_menu_init(file_info.fname);
            return menu->dir(menu->state);
        }
        else if (file_type == FILE_T64)
        {
            menu = t64_menu_init(file_info.fname);
            return menu->dir(menu->state);
        }
    }

    c64_send_data(scratch_buf, DIR_NAME_LENGTH);
    sd_send_page(state, selected_element);
    return CMD_READ_DIR;
}

FLASH_CODE static u8 sd_handle_change_dir(SD_STATE *state, char *path, bool select_old)
{
    if (select_old && !state->in_root)
    {
        u16 dir_index = 0;
        u16 len;
        for (len = 0; len < sizeof(cfg_file.path); len++)
        {
            char c = cfg_file.path[len];
            if (!c)
            {
                break;
            }
            if (c == '/')
            {
                dir_index = len+1;
            }
        }

        memcpy(cfg_file.file, cfg_file.path + dir_index, len - dir_index);
        cfg_file.file[len - dir_index] = 0;
    }
    else
    {
        cfg_file.file[0] = 0;
    }

    state->search[0] = 0;
    if (!dir_change(path))
    {
        fail_to_read_sd();
    }

    return sd_handle_dir(state);
}

FLASH_CODE static u8 sd_handle_dir_next_page(SD_STATE *state)
{
    if (!state->dir_end)
    {
        DIR_t start = state->end_page;
        state->page_no++;

        if (sd_send_page(state, MAX_ELEMENTS_PAGE) > 0)
        {
            state->start_page = start;
        }
        else
        {
            state->page_no--;
        }
    }
    else
    {
        send_page_end();
    }

    return CMD_READ_DIR_PAGE;
}

FLASH_CODE static u8 sd_handle_dir_prev_page(SD_STATE *state)
{
    if (state->page_no)
    {
        u16 target_page = state->page_no-1;
        bool not_found = false;

        sd_dir_open(state);

        u16 elements_to_skip = MAX_ELEMENTS_PAGE * target_page;
        if (elements_to_skip && !state->in_root) elements_to_skip--;

        while (elements_to_skip--)
        {
            FILINFO file_info;
            if (!dir_read(&state->end_page, &file_info))
            {
                file_info.fname[0] = 0;
            }

            if (!file_info.fname[0])
            {
                not_found = true;
                break;
            }
        }

        if (not_found)
        {
            state->end_page = state->start_page;
        }
        else
        {
            state->page_no = target_page;
            state->start_page = state->end_page;
        }

        sd_send_page(state, MAX_ELEMENTS_PAGE);
        return CMD_READ_DIR_PAGE;
    }

    return handle_page_end();
}

static u8 sd_handle_delete_file(const char *file_name)
{
    sd_send_prg_message("Deleting file.");

    if (!file_delete(file_name))
    {
        sd_send_warning_restart("Failed to delete file", file_name);
    }

    c64_interface_sync();
    return CMD_MENU;
}

static void sd_file_open(FIL *file, const char *file_name)
{
    if (!file_open(file, file_name, FA_READ))
    {
        fail_to_read_sd();
    }
}

FLASH_CODE static u8 sd_handle_crt_unsupported(u32 cartridge_type)
{
    sprint(scratch_buf, "Unsupported %s CRT type (%u)",
           cartridge_type & CRT_C128_CARTRIDGE ? "C128" : "C64",
           cartridge_type & (CRT_C128_CARTRIDGE-1));
    return handle_unsupported_ex("Unsupported", scratch_buf, cfg_file.file);
}

static bool sd_c128_only_warning(u8 flags)
{
    // Warning on a C64
    if (!(flags & SELECT_FLAG_C128) && !(flags & SELECT_FLAG_ACCEPT))
    {
        return true;
    }
    return false;
}

FLASH_CODE static u8 sd_handle_c128_only_warning(const char *file_name, u8 element)
{
    return handle_unsupported_warning("Cartridge will only work on a C128",
        file_name, element);
}

static u8 sd_handle_load(SD_STATE *state, const char *file_name, u8 file_type,
                         u8 flags, u8 element)
{
    switch (file_type)
    {
        case FILE_PRG:
        case FILE_P00:
        {
            cfg_file.img.mode =
                file_type == FILE_P00 ? PRG_MODE_P00 : PRG_MODE_PRG;
            cfg_file.boot_type = CFG_PRG;
            return CMD_WAIT_SYNC;
        }
        break;

        case FILE_ROM:
        {
            FIL file;
            sd_file_open(&file, file_name);
            crt_buf_invalidate();

            u16 len = rom_load_file(&file);
            if (len &&  // Look for C128 CRT identifier
                (memcmp("CBM", &crt_buf[0x0007], 3) == 0 ||
                 memcmp("CBM", &crt_buf[0x4007], 3) == 0))
            {
                cfg_file.crt.type = CRT_C128_NORMAL_CARTRIDGE;
                cfg_file.crt.exrom = 1;
                cfg_file.crt.game = 1;

                if (!crt_is_supported(cfg_file.crt.type))
                {
                    return sd_handle_crt_unsupported(cfg_file.crt.type);
                }

                if (sd_c128_only_warning(flags))
                {
                    return sd_handle_c128_only_warning(file_name, element);
                }
            }
            else if (len && len <= 16*1024)
            {
                cfg_file.crt.type = CRT_NORMAL_CARTRIDGE;
                cfg_file.crt.exrom = 0;
                cfg_file.crt.game = 0;
                // Look for C64 CRT identifier "CBM80"
                if (memcmp("\xc3""\xc2""\xcd""80", &crt_buf[0x0004], 5) == 0)
                {
                    if (len <= 8*1024)
                    {
                        cfg_file.crt.game = 1;
                    }
                }
                else    // Assume Ultimax
                {
                    cfg_file.crt.exrom = 1;
                    rom_mirror(len);

                    // Validate reset vector
                    u8 reset_hi = crt_buf[0x3ffd];
                    if (reset_hi < 0x80 || (reset_hi >= 0xa0 && reset_hi < 0xe0))
                    {
                        return handle_unsupported(file_name);
                    }
                }
            }
            else
            {
                return handle_unsupported(file_name);
            }

            u8 banks = ((len - 1) / 16*1024) + 1;
            crt_buf_valid(banks);
            cfg_file.crt.hw_rev = 0;
            cfg_file.crt.flags = CRT_FLAG_VIC | CRT_FLAG_ROM;
            cfg_file.boot_type = CFG_CRT;
            
            return CMD_WAIT_SYNC;
        }
        break;

        case FILE_CRT:
        {
            FIL file;
            sd_file_open(&file, file_name);

            CRT_HEADER header;
            if (!crt_load_header(&file, &header))
            {
                return handle_unsupported(file_name);
            }

            if (!crt_is_supported(header.cartridge_type))
            {
                return sd_handle_crt_unsupported(header.cartridge_type);
            }

            if (header.cartridge_type & CRT_C128_CARTRIDGE &&
                sd_c128_only_warning(flags))
            {
                return sd_handle_c128_only_warning(file_name, element);
            }

            sd_send_prg_message("Loading CRT file.");
            crt_buf_invalidate();

            u8 banks = crt_load_file(&file, file_name, header.cartridge_type);
            if (!banks)
            {
                sd_send_warning_restart("Failed to read CRT file", file_name);
            }
            
            crt_install_eapi(header.cartridge_type);

            crt_buf_valid(banks);
            u8 crt_flags = flags & SELECT_FLAG_VIC ? CRT_FLAG_VIC : CRT_FLAG_NONE;
            cfg_file.crt.type = header.cartridge_type;
            cfg_file.crt.hw_rev = header.hardware_revision;
            cfg_file.crt.exrom = header.exrom;
            cfg_file.crt.game = header.game;
            cfg_file.crt.flags = crt_flags;
            cfg_file.boot_type = CFG_CRT;
            
            return CMD_WAIT_SYNC;
        }
        break;

        case FILE_LST:
        {
            if (flags & SELECT_FLAG_VIC)
            {
                cfg_file.boot_type = CFG_TXT;
                return CMD_WAIT_SYNC;
            }

            if (!d64_load_swap_list(file_name))
            {
                return handle_unsupported(file_name);
            }
            file_name = swap_list[0];
            strcpy(cfg_file.file, file_name);
        }
        // fall through
			        
        case FILE_D64:
        {
            if (flags & SELECT_FLAG_VIC)
            {
                c64_interface(false);  // disable timer IRQ for SD writing
                d64_load_swap_list("autoswap.lst");
                d64_save_swap_list(file_name);
                restart_to_menu();
            }

            if (flags & SELECT_FLAG_MOUNT)
            {
                cfg_file.img.mode = DISK_MODE_D64;
                cfg_file.boot_type = CFG_DISK;
                return CMD_WAIT_SYNC;
            }

            if (!(flags & SELECT_FLAG_ACCEPT) && autostart_d64())
            {
                cfg_file.img.mode = DISK_MODE_D64;
                cfg_file.boot_type = CFG_DISK;
                return CMD_WAIT_SYNC;
            }

            state->search[0] = 0;
            cfg_file.img.element = 0;
            menu = d64_menu_init(file_name);
            return menu->dir(menu->state);
        }
        break;

        case FILE_T64:
        {
            if (!(flags & SELECT_FLAG_ACCEPT) && autostart_d64())
            {
                return t64_load_first(file_name);
            }

            state->search[0] = 0;
            cfg_file.img.element = 0;
            menu = t64_menu_init(file_name);
            return menu->dir(menu->state);
        }
        break;

        case FILE_TXT:
        {
            cfg_file.boot_type = CFG_TXT;
            return CMD_WAIT_SYNC;
        }
        break;

        case FILE_REU:
        {
            if (cfg_file.flags & CFG_FLAG_REU_DISABLED)
            {
                sd_send_warning_restart("REU is disabled","");
            }
            FIL file;
            sd_file_open(&file, file_name);
            sd_send_prg_message("Loading REU image.");
            reu_load_file(&file);
            g64_align();                // G64: write-ready for RFDC
            
            memcpy(cfg_file.reu.path, cfg_file.path, sizeof(cfg_file.reu.path));
            strcpy(cfg_file.reu.file, file_name);
            cfg_file.file[0] = 0;

            c64_interface(false);  // disable timer IRQ for SD writing
            save_cfg();
            delay_ms(500);
            restart_to_menu();
        }
        break;
            
        case FILE_UPD:
        {
            FIL file;
            sd_file_open(&file, file_name);

            char firmware[FW_NAME_SIZE];
            if (!(flags & SELECT_FLAG_ACCEPT))
            {
                if (!upd_load(&file, firmware))
                {
                    return handle_unsupported(file_name);
                }

                return handle_upgrade_menu(firmware, element);
            }

            sd_send_prg_message("Upgrading firmware.");
            if (upd_load(&file, firmware))
            {
                upd_program();
                save_cfg();
            }
            restart_to_menu();
        }
        break;

        default:
        {
            u8 cmd;
            if (util_open(file_name, &cmd))     // a utility opens it ('O')
            {
                return cmd;
            }
            return handle_unsupported(file_name);
        }
        break;
    }
}

static u8 sd_handle_select(SD_STATE *state, u8 flags, u8 element)
{
    u8 element_no = element;

    cfg_file.boot_type = CFG_NONE;
    cfg_file.img.element = ELEMENT_NOT_SELECTED;    // don't auto open T64/D64
    cfg_file.file[0] = 0;

    if (!state->in_root && state->page_no == 0)
    {
        if (element_no == 0)
        {
            if (flags & SELECT_FLAG_OPTIONS)
            {
                return handle_file_options("..", FILE_DIR_UP, element);
            }

            return sd_handle_change_dir(state, "..", true);
        }

        element_no--;
    }

    FILINFO file_info;
    DIR_t dir = state->start_page;
    for (u8 i=0; i<=element_no; i++)
    {
        if (!dir_read(&dir, &file_info))
        {
            fail_to_read_sd();
        }

        if (!file_info.fname[0]) // End of dir
        {
            break;
        }
    }

    dir_close(&dir);

    if (file_info.fname[0] == 0)
    {
        // File not not found
        state->search[0] = 0;
        return sd_handle_dir(state);
    }

    u8 file_type = get_file_type(&file_info);
    strcpy(cfg_file.file, file_info.fname);

    if (flags & SELECT_FLAG_OPTIONS)
    {
        return handle_file_options(file_info.fname, file_type, element);
    }

    if (file_type == FILE_DIR)
    {
        if (!(flags & SELECT_FLAG_MOUNT))
        {
            return sd_handle_change_dir(state, file_info.fname, false);
        }

        cfg_file.img.mode = DISK_MODE_FS;
        cfg_file.boot_type = CFG_DISK;
        return CMD_WAIT_SYNC;
    }

    if (flags & SELECT_FLAG_DELETE)
    {
        return sd_handle_delete_file(file_info.fname);
    }

    // Disk images and unknown files: a utility may convert them first ('M')
    if (file_type == FILE_D64 || file_type == FILE_UNKNOWN)
    {
        u8 mount = util_mount(&file_info);
        if (mount == UTIL_MOUNT_ERROR)
        {
            return handle_unsupported_ex("Mount", "Could not convert", file_info.fname);
        }
        if (mount == UTIL_MOUNT_NEW)
        {
            file_type = get_file_type(&file_info);
        }
    }

    if (!(flags & SELECT_FLAG_MOUNT) && file_type == FILE_PRG)
    {
        cfg_file.img.mode = DISK_MODE_FS;
        cfg_file.boot_type = CFG_DISK;
        return CMD_WAIT_SYNC;
    }

    return sd_handle_load(state, file_info.fname, file_type, flags, element);
}

FLASH_CODE static u8 sd_handle_dir_up(SD_STATE *state, bool root)
{
    if (root)
    {
        return sd_handle_change_dir(state, "/", false);
    }

    return sd_handle_change_dir(state, "..", true);
}

static const MENU sd_menu = {
    .state = &sd_state,
    .dir = (u8 (*)(void *))sd_handle_dir,
    .dir_up = (u8 (*)(void *, bool))sd_handle_dir_up,
    .prev_page = (u8 (*)(void *))sd_handle_dir_prev_page,
    .next_page = (u8 (*)(void *))sd_handle_dir_next_page,
    .select = (u8 (*)(void *, u8, u8))sd_handle_select
};

static const MENU *sd_menu_init(void)
{
    chdir_last();
    sd_state.page_no = 0;
    sd_state.dir_end = true;

    return &sd_menu;
}
