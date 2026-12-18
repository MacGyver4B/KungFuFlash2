/*
 * Utilities (utility_api.h): load ARM images from /utilities into the SRD
 * SRAM, relocate them and find them by name. Included from loader.c.
 *
 * Resident utilities (*.r.arm) are loaded at start-up, packed from the
 * start of the SRD SRAM. All others are loaded when needed into the rest
 * (util_area), one at a time. A utility is checked before use: magic, API
 * version, size, item table, CRC-32 (of the image as linked) and the
 * relocations. A missing or broken utility only disables its functions.
 */

static const UTIL_HEADER *util_resident[UTIL_MAX_RESIDENT];
static u8 util_resident_count;
static u32 util_area;                   // Start of the area for the others
static const UTIL_HEADER *util_loaded;  // Utility in that area (or NULL)

// Request of c64_start_prg(), handled when the entry returns
static bool util_start_prg;

static const UTIL_FAT util_fat =
{
    .move_window = move_window,
    .sync_window = sync_window,
    .dir_sdi = dir_sdi,
    .dir_next = dir_next,
    .dir_read = fatfs_dir_read,
    .get_fileinfo = get_fileinfo,
    .f_opendir = f_opendir,
    .f_closedir = f_closedir
};

static void util_c64_send_message(const char *text)
{
    c64_send_message(text);
}

static void util_c64_send_warning(const char *text)
{
    c64_send_warning(text);
}

static void util_log(const char *fmt, ...)
{
#if (VERB >= V_LOG)
    va_list args;
    print("[UTL] ");
    va_start(args, fmt);
    vkprint(fmt, args, put_char);
    va_end(args);
    put_char('\n');
#endif
}

static void util_timer_start(void)
{
    cyccnt_timer_start();
}

static bool util_timer_elapsed_ms(u32 ms)
{
    return cyccnt_timer_elapsed_ms(ms);
}

static bool util_cfg_boot_menu(void)
{
    cfg_file.boot_type = CFG_NONE;
    return save_cfg();
}

static u8 * util_reu_mem(void)
{
    return reu_mem();
}

static void util_reu_clear_updated(void)
{
    reu_clear_updated();
}

FLASH_CODE static bool util_dir_create(const char *path)
{
    FRESULT res = f_mkdir(path);
    return res == FR_OK || res == FR_EXIST;
}

_Static_assert(sizeof(UTIL_TIME) == sizeof(RTC_TIME), "UTIL_TIME != RTC_TIME");

static bool util_rtc_get(UTIL_TIME *time)
{
    return rtc_get((RTC_TIME *)time);
}

FLASH_CODE static void util_rtc_set(const UTIL_TIME *time)
{
    rtc_set((const RTC_TIME *)time);
}

FLASH_CODE static void util_c64_start_prg(const char *file, bool drive_emulation)
{
    if (strlen(file) >= sizeof(cfg_file.file) ||
        !dir_current(cfg_file.path, sizeof(cfg_file.path)))
    {
        return;
    }

    strcpy(cfg_file.file, file);
    cfg_file.img.element = 0;
    if (drive_emulation)
    {
        cfg_file.img.mode = DISK_MODE_FS;
        cfg_file.boot_type = CFG_DISK;
    }
    else
    {
        cfg_file.img.mode = PRG_MODE_PRG;
        cfg_file.boot_type = CFG_PRG;
    }
    util_start_prg = true;
}

static const UTIL_SERVICES util_services =
{
    .api_version = UTIL_API_VERSION,
    .fat = &util_fat,

    .c64_send_message = util_c64_send_message,
    .c64_send_warning = util_c64_send_warning,
    .c64_send_cancel_message = c64_send_cancel_message,
    .c64_send_text_wait = c64_send_text_wait,
    .c64_interface = c64_interface,
    .c64_interface_sync = c64_interface_sync,
    .sprint = sprint,
    .log = util_log,

    .timer_start = util_timer_start,
    .timer_elapsed_ms = util_timer_elapsed_ms,

    .cfg_boot_menu = util_cfg_boot_menu,
    .restart_to_menu = restart_to_menu,
    .fail_to_read_sd = fail_to_read_sd,

    .buf1 = dat_buf,
    .buf1_size = sizeof(dat_buf),
    .buf2 = crt_ram_buf,
    .buf2_size = sizeof(crt_ram_buf),

    .file_open = file_open,
    .file_read = file_read,
    .file_write = file_write,
    .file_close = file_close,

    .dir_create = util_dir_create,
    .rtc_get = util_rtc_get,
    .rtc_set = util_rtc_set,
    .c64_start_prg = util_c64_start_prg,

    .reu_mem = util_reu_mem,
    .reu_clear_updated = util_reu_clear_updated,
    .reu_g64_length = reu_g64_length
};

// Path of a file in /utilities (path: sizeof(UTIL_DIR) + FF_MAX_LFN + 1)
static void util_path(char *path, const char *file)
{
    strcpy(path, UTIL_DIR "/");
    strcpy(path + sizeof(UTIL_DIR), file);
}

// Files in /utilities matching pattern, in directory order (folders skipped)
static bool util_dir_skip(DIR *dir, FILINFO *info, FRESULT res)
{
    while (res == FR_OK && info->fname[0] && (info->fattrib & AM_DIR))
    {
        res = f_findnext(dir, info);
    }
    return res == FR_OK && info->fname[0];
}

FLASH_CODE static bool util_dir_first(DIR *dir, FILINFO *info, const char *pattern)
{
    return util_dir_skip(dir, info, f_findfirst(dir, info, UTIL_DIR, pattern));
}

FLASH_CODE static bool util_dir_next(DIR *dir, FILINFO *info)
{
    return util_dir_skip(dir, info, f_findnext(dir, info));
}

static u32 util_crc32(const u8 *data, u32 len)
{
    u32 crc = 0xffffffff;
    while (len--)
    {
        crc ^= *data++;
        for (u8 i=0; i<8; i++)
        {
            crc = (crc >> 1) ^ (0xedb88320 & -(crc & 1));
        }
    }
    return ~crc;
}

// Resident: the file name ends in ".r.arm"
FLASH_CODE static bool util_is_resident(const char *file_name)
{
    size_t len = strlen(file_name);
    return len > 6 && file_name[len-6] == '.' && (file_name[len-5] | 0x20) == 'r' &&
           file_name[len-4] == '.';
}

// Problem with the header of a utility file of file_len bytes, NULL if ok
FLASH_CODE static const char * util_check(const UTIL_HEADER *head, u32 file_len)
{
    if (head->magic != UTIL_MAGIC || head->api_version < 2 ||
        head->api_version > UTIL_API_VERSION)
    {
        return "no utility or unsupported API version";
    }

    u32 image = file_len - head->relocs * 4;
    if (head->link_addr != UTIL_SRD_BASE || head->size > UTIL_SRD_SIZE ||
        head->size < sizeof(*head) + head->entries * sizeof(void *) ||
        head->relocs > head->size / 4 || file_len < head->relocs * 4 ||
        image < sizeof(*head) || image > head->size)
    {
        return "bad size";
    }

    if (head->items > UTIL_MAX_ITEMS)
    {
        return "bad item table";
    }
    for (u32 i=0; i<head->items; i++)
    {
        if (head->item[i].entry >= head->entries)
        {
            return "item without entry point";
        }
    }
    return NULL;
}

#ifdef KFF2HLE
#include "hle_utilities.c"    // HLE: the utilities built for the host
#else
// Read and check the header at the start of a utility file
FLASH_CODE static bool util_read_header(const char *file_name, UTIL_HEADER *head)
{
    char path[sizeof(UTIL_DIR) + FF_MAX_LFN + 1];
    util_path(path, file_name);

    FIL file;
    if (!file_open(&file, path, FA_READ))
    {
        return false;
    }

    bool ok = file_read(&file, head, sizeof(*head)) == sizeof(*head) &&
              !util_check(head, f_size(&file));
    file_close(&file);
    return ok;
}

// Load a utility file to addr (at most max bytes) and relocate it. Returns
// the header in the SRD SRAM, NULL on error (the area is cleared then).
FLASH_CODE static UTIL_HEADER * util_load(const char *file_name, u32 addr, u32 max)
{
    char path[sizeof(UTIL_DIR) + FF_MAX_LFN + 1];
    util_path(path, file_name);

    FIL file;
    if (!file_open(&file, path, FA_READ))
    {
        return NULL;
    }

    UTIL_HEADER head;
    u32 file_len = f_size(&file);
    const char *error = file_read(&file, &head, sizeof(head)) == sizeof(head) ?
        util_check(&head, file_len) : "file too short";
    if (!error && head.size > max)
    {
        error = "no room in the SRD SRAM";
    }

    // Image incl. bss; the file holds the image up to the bss, then the
    // relocations
    UTIL_HEADER *util = (UTIL_HEADER *)addr;
    if (!error)
    {
        memset(util, 0, head.size);
        memcpy(util, &head, sizeof(head));
        u32 rest = file_len - head.relocs * 4 - sizeof(head);
        if (file_read(&file, (u8 *)util + sizeof(head), rest) != rest)
        {
            error = "read error";
        }
        else
        {
            u32 crc = util->crc;
            util->crc = 0;
            if (util_crc32((const u8 *)util, util->size) != crc)
            {
                error = "CRC error";
            }
            util->crc = crc;
        }
    }

    // Words with absolute addresses: + difference to the link address
    u32 delta = addr - head.link_addr;
    for (u32 done = 0; !error && done < head.relocs; )
    {
        u32 offset[32];
        u32 n = head.relocs - done < 32 ? head.relocs - done : 32;
        if (file_read(&file, offset, n * 4) != n * 4)
        {
            error = "read error";
            break;
        }
        for (u32 i=0; i<n; i++)
        {
            if (offset[i] > head.size - 4 || (offset[i] & 3))
            {
                error = "bad relocation";
                break;
            }
            *(u32 *)(addr + offset[i]) += delta;
        }
        done += n;
    }
    file_close(&file);

    if (error)
    {
        wrn("%s: %s", file_name, error);
        memset(util, 0, head.size <= max ? head.size : max);
        return NULL;
    }

    // Code was written as data: make sure the CPU fetches the new bytes
    __DSB();
    SCB_InvalidateICache();
    __ISB();

    util->init(&util_services);
    log("Utility %s v%u at %x", util->name, util->util_version, addr);
    return util;
}
#endif

FLASH_CODE static const UTIL_HEADER * util_find_resident(const char *name)
{
    for (u8 i=0; i<util_resident_count; i++)
    {
        if (strcmp(util_resident[i]->name, name) == 0)
        {
            return util_resident[i];
        }
    }
    return NULL;
}

// Utility of a file in /utilities: resident, already in the area, or
// loaded into the area now. head: the header read from the file.
FLASH_CODE static const UTIL_HEADER * util_get(const char *file_name, const UTIL_HEADER *head)
{
    const UTIL_HEADER *util = util_find_resident(head->name);
    if (util)
    {
        return util;
    }

    if (util_loaded && util_loaded->crc == head->crc &&
        strcmp(util_loaded->name, head->name) == 0)
    {
        return util_loaded;
    }

    util_loaded = util_load(file_name, util_area,
                            UTIL_SRD_BASE + UTIL_SRD_SIZE - util_area);
    return util_loaded;
}

// Utility by name (the name in its header, not the file name)
FLASH_CODE static const UTIL_HEADER * util_find(const char *name)
{
    const UTIL_HEADER *util = util_find_resident(name);
    if (util || (util_loaded && strcmp(util_loaded->name, name) == 0))
    {
        return util ? util : util_loaded;
    }

    DIR dir;
    FILINFO info;
    UTIL_HEADER head;
    for (bool ok = util_dir_first(&dir, &info, "*.arm"); ok; ok = util_dir_next(&dir, &info))
    {
        if (util_read_header(info.fname, &head) && strcmp(head.name, name) == 0)
        {
            util = util_get(info.fname, &head);
            break;
        }
    }
    f_closedir(&dir);
    return util;
}

// After an entry of a utility ran from the menu: back to the menu, or start
// the program requested with c64_start_prg()
FLASH_CODE static u8 util_entry_done(void)
{
    if (!util_start_prg)
    {
        save_cfg();         // the menu comes back in the same folder
        restart_to_menu();
    }

    util_start_prg = false;
    if (!c64_interface_active())
    {
        c64_interface_sync();
    }
    return CMD_WAIT_SYNC;
}

FLASH_CODE static void utilities_init(void)
{
#ifndef KFF2HLE
    // The SRD SRAM has no clock after reset (RM0455, RCC_AHB4ENR.SRDSRAMEN)
    RCC->AHB4ENR |= RCC_AHB4ENR_SRDSRAMEN;
    (void)RCC->AHB4ENR;
#endif

    u32 addr = UTIL_SRD_BASE;
    DIR dir;
    FILINFO info;
    for (bool ok = util_dir_first(&dir, &info, "*.arm"); ok; ok = util_dir_next(&dir, &info))
    {
        UTIL_HEADER head;
        if (!util_is_resident(info.fname) || util_resident_count >= UTIL_MAX_RESIDENT ||
            !util_read_header(info.fname, &head) || util_find_resident(head.name))
        {
            continue;
        }

        const UTIL_HEADER *util = util_load(info.fname, addr,
                                            UTIL_SRD_BASE + UTIL_SRD_SIZE - addr);
        if (util)
        {
            util_resident[util_resident_count++] = util;
            addr += (util->size + 7) & ~7;
        }
    }
    f_closedir(&dir);

    util_area = addr;
}
