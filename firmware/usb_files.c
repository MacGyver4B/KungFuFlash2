/*
 * SD card access over USB while the launcher runs (ef3usb p, g and d sd).
 * Included from menu.c.
 *
 * The PC starts with "EFSTART:PUT", "EFSTART:GET" or "EFSTART:DIR" and a 0 -
 * the same handshake as the EF3 menu commands. These three are handled here,
 * without the C64; any other start is kept and passed on to the EF3 USB
 * loader of the launcher (usbf_replay).
 *
 * Numbers are little endian. Paths are relative to the current directory of
 * the launcher, or absolute with a leading '/' (code page 437 like FatFs).
 * Each answer starts with the marker A5 'KFFSD' - the PC skips anything before
 * it (the rest of an earlier command it stopped reading). Status byte: 0 = OK,
 * else an USBF_ERR_ value. If the PC stops reading, the firmware gives up
 * after 2 s.
 *
 * PUT: PC: dir length, dir, name length, name, size (4)  KFF: status
 *      then per block of up to 4096 bytes: PC: data  KFF: status
 *      PC: sum of all bytes (4)  KFF: status (file deleted on a wrong sum)
 * GET: PC: path length, path  KFF: status, size (4)
 *      then per block of up to 4096 bytes: KFF: data  PC: 0 (go on)
 *      KFF: sum of all bytes (4)
 * DIR: PC: flags (bit 0 recursive), path length, path  KFF: status
 *      then per entry: type (0 file, 1 directory), size (4), name length, name
 *      (path below the listed directory), end: type $ff and the status
 */

#define USBF_BLOCK          4096
#define USBF_PATH_SIZE      256
#define USBF_TIMEOUT_MS     2000
#define USBF_DIR_DEPTH      8

#define USBF_ERR_OPEN       1
#define USBF_ERR_WRITE      2
#define USBF_ERR_READ       3
#define USBF_ERR_SUM        4
#define USBF_ERR_TIMEOUT    5
#define USBF_ERR_PATH       6
#define USBF_OK_DIR_CREATED 0x80    // put: OK, target directory created

// Bytes of a start that is not ours - passed on to the launcher first
static u8 usbf_replay_buf[12];
static u8 usbf_replay_len, usbf_replay_pos;

// Block buffer and paths - the scratch buffer is free while the launcher waits
#define USBF_DATA   ((u8 *)scratch_buf + 4096)
#define USBF_PATH   ((char *)scratch_buf + 8192)
#define USBF_PATH2  ((char *)scratch_buf + 8192 + USBF_PATH_SIZE)

static bool usbf_getc(u8 *ch)
{
    cyccnt_timer_start();
    while (!usb_gotc())
    {
        if (cyccnt_timer_elapsed_ms(USBF_TIMEOUT_MS))
        {
            return false;
        }
    }

    *ch = usb_getc();
    return true;
}

static bool usbf_read(void *buffer, size_t size)
{
    u8 *ptr = (u8 *)buffer;
    while (size--)
    {
        if (!usbf_getc(ptr++))
        {
            return false;
        }
    }

    return true;
}

static bool usbf_gone;      // the PC stopped reading: drop the rest

// A new command from the PC while one is still sending (the user broke off
// ef3usb and started it again): stop sending, the new command comes next
static void usbf_check_new_command(void)
{
    static u8 count;
    if (!(++count & 15) && usb_gotc())
    {
        usbf_gone = true;
    }
}

static void usbf_putc(u8 ch)
{
    if (usbf_gone)
    {
        return;
    }

    cyccnt_timer_start();
    bool kicked = false;
    while (!usb_can_putc())
    {
        if (!kicked && cyccnt_timer_elapsed_ms(20))
        {
            usb_tx_kick();      // send chain stopped (aborted read on the PC)?
            kicked = true;
        }
        if (cyccnt_timer_elapsed_ms(USBF_TIMEOUT_MS) || usb_gotc())
        {
            usbf_gone = true;   // PC stopped reading, or sent a new command
            return;
        }
    }

    usb_putc(ch);
}

static void usbf_write(const void *buffer, size_t size)
{
    const u8 *ptr = (const u8 *)buffer;
    while (size--)
    {
        usbf_putc(*ptr++);
    }
}

static void usbf_write_u32(u32 value)
{
    usbf_write(&value, 4);
}

// Length byte and string from the PC into buffer (zero terminated)
static bool usbf_read_string(char *buffer)
{
    u8 len;
    if (!usbf_getc(&len) || !usbf_read(buffer, len))
    {
        return false;
    }

    buffer[len] = 0;
    return true;
}

static u32 usbf_sum(const u8 *data, size_t size, u32 sum)
{
    while (size--)
    {
        sum += *data++;
    }

    return sum;
}

// Create the missing directories of path (up to len), like mkdir -p.
// Returns 0 (all there), 1 (created) or -1 (error)
static int usbf_make_dirs(char *path, size_t len)
{
    int created = 0;
    for (size_t i = 1; i <= len; i++)
    {
        if (i < len && path[i] != '/')
        {
            continue;
        }

        char c = path[i];
        path[i] = 0;
        FRESULT res = f_mkdir(path);
        path[i] = c;
        if (res == FR_OK)
        {
            created = 1;
        }
        else if (res != FR_EXIST)
        {
            return -1;
        }
    }

    return created;
}

static void usbf_put(void)
{
    char *name = USBF_PATH2;
    char *path = USBF_PATH;
    u32 size, sum = 0, pc_sum;

    if (!usbf_read_string(path) || !usbf_read_string(name) ||
        !usbf_read(&size, 4))
    {
        return;
    }

    size_t len = strlen(path);
    if (len && path[len-1] != '/' && len + 1 < USBF_PATH_SIZE)
    {
        path[len++] = '/';
    }
    if (len + strlen(name) >= USBF_PATH_SIZE)
    {
        usbf_putc(USBF_ERR_PATH);
        return;
    }
    strcpy(path + len, name);

    // Target directory (without the last '/') is created when missing
    int created = 0;
    if (len > 1)
    {
        created = usbf_make_dirs(path, len - 1);
        if (created < 0)
        {
            usbf_putc(USBF_ERR_PATH);
            return;
        }
    }

    FIL file;
    if (!file_open(&file, path, FA_WRITE|FA_CREATE_ALWAYS))
    {
        usbf_putc(USBF_ERR_OPEN);
        return;
    }
    usbf_putc(created ? USBF_OK_DIR_CREATED : 0);

    u8 status = 0;
    for (u32 done = 0; done < size; )
    {
        u32 block = size - done < USBF_BLOCK ? size - done : USBF_BLOCK;
        if (!usbf_read(USBF_DATA, block))
        {
            status = USBF_ERR_TIMEOUT;
            break;
        }

        sum = usbf_sum(USBF_DATA, block, sum);
        if (!status && file_write(&file, USBF_DATA, block) != block)
        {
            status = USBF_ERR_WRITE;    // receive the rest, then report
        }

        done += block;
        usbf_putc(status);
    }

    if (status != USBF_ERR_TIMEOUT && !usbf_read(&pc_sum, 4))
    {
        status = USBF_ERR_TIMEOUT;
    }
    if (!status && pc_sum != sum)
    {
        status = USBF_ERR_SUM;
    }

    file_close(&file);
    if (status)
    {
        file_delete(path);
    }

    if (status != USBF_ERR_TIMEOUT)
    {
        usbf_putc(status);
    }
}

static void usbf_get(void)
{
    char *path = USBF_PATH;
    if (!usbf_read_string(path))
    {
        return;
    }

    FIL file;
    if (!file_open(&file, path, FA_READ))
    {
        usbf_putc(USBF_ERR_OPEN);
        return;
    }

    u32 size = f_size(&file), sum = 0;
    usbf_putc(0);
    usbf_write_u32(size);

    for (u32 done = 0; done < size; )
    {
        u32 block = size - done < USBF_BLOCK ? size - done : USBF_BLOCK;
        if (file_read(&file, USBF_DATA, block) != block)
        {
            memset(USBF_DATA, 0, block);    // the sum tells the PC
            sum++;
        }

        sum = usbf_sum(USBF_DATA, block, sum);
        usbf_write(USBF_DATA, block);
        done += block;
        if (usbf_gone)
        {
            break;
        }

        u8 ack;
        if (!usbf_getc(&ack) || ack)
        {
            file_close(&file);
            return;
        }
    }

    usbf_write_u32(sum);
    file_close(&file);
}

// One directory; path holds the directory, prefix the part sent to the PC
static u8 usbf_dir_list(char *path, size_t prefix, bool recursive, u8 depth)
{
    DIR dir;
    FILINFO info;
    u8 status = 0;

    if (f_opendir(&dir, path) != FR_OK)
    {
        return USBF_ERR_OPEN;
    }

    size_t len = strlen(path);
    while (!usbf_gone && f_readdir(&dir, &info) == FR_OK && info.fname[0])
    {
        usbf_check_new_command();
        if (info.fname[0] == '.' || (info.fattrib & (AM_HID|AM_SYS)))
        {
            continue;
        }

        size_t name_len = strlen(info.fname);
        size_t sep = (len && path[len-1] != '/') ? 1 : 0;
        if (len + sep + name_len >= USBF_PATH_SIZE)
        {
            status = USBF_ERR_PATH;
            continue;
        }
        if (sep)
        {
            path[len] = '/';
        }
        strcpy(path + len + sep, info.fname);

        const char *shown = path + prefix;
        if (*shown == '/')
        {
            shown++;
        }
        size_t shown_len = strlen(shown);

        bool is_dir = (info.fattrib & AM_DIR) != 0;
        usbf_putc(is_dir ? 1 : 0);
        usbf_write_u32(is_dir ? 0 : (u32)info.fsize);
        usbf_putc((u8)shown_len);
        usbf_write(shown, shown_len);

        if (is_dir && recursive && depth < USBF_DIR_DEPTH)
        {
            u8 sub = usbf_dir_list(path, prefix, true, depth + 1);
            if (sub)
            {
                status = sub;
            }
        }

        path[len] = 0;
    }

    f_closedir(&dir);
    return status;
}

static void usbf_dir(void)
{
    char *path = USBF_PATH;
    u8 flags;
    if (!usbf_getc(&flags) || !usbf_read_string(path))
    {
        return;
    }

    if (!path[0])
    {
        strcpy(path, ".");
    }

    DIR dir;
    if (f_opendir(&dir, path) != FR_OK)
    {
        usbf_putc(USBF_ERR_OPEN);
        return;
    }
    f_closedir(&dir);
    usbf_putc(0);

    // Names below the listed directory: cut its path and the '/' after it
    size_t prefix = strlen(path);
    u8 status = usbf_dir_list(path, prefix, flags & 1, 0);

    usbf_putc(0xff);
    usbf_putc(status);
}

// The PC sent something while the launcher runs. Our commands are handled
// here (true), anything else is kept for the EF3 USB loader (false).
// TST: measuring aid for the USB path to the PC. Sends size bytes of 32-bit
// counter words (little endian) as fast as possible, the same way as DIR
static void usbf_test(void)
{
    u32 size;
    if (!usbf_read(&size, 4))
    {
        return;
    }

    usbf_putc(0);
    for (u32 i = 0; i < size / 4 && !usbf_gone; i++)
    {
        usbf_check_new_command();
        usbf_write_u32(i);
    }
}

// MNU: answer, then start the launcher again so it reads the directory anew
static void usbf_menu(void)
{
    usbf_putc(0);
    usb_flush();
    restart_to_menu();
}

static bool usbf_command(void)
{
    static const char start[] = "EFSTART:";
    u8 *buf = usbf_replay_buf;
    u8 len = 0;

    usbf_replay_len = 0;
    usbf_replay_pos = 0;

    // Read as long as it can still be one of ours
    while (len < sizeof(usbf_replay_buf))
    {
        if (!usbf_getc(&buf[len]))
        {
            break;
        }
        len++;

        if (len <= 8 && buf[len-1] != (u8)start[len-1])
        {
            break;
        }
    }

    if (len == sizeof(usbf_replay_buf) && buf[11] == 0)
    {
        static const u8 marker[6] = {0xa5, 'K', 'F', 'F', 'S', 'D'};
        const char *cmd = (const char *)buf + 8;
        void (*handler)(void) = !memcmp(cmd, "PUT", 3) ? usbf_put :
                                !memcmp(cmd, "GET", 3) ? usbf_get :
                                !memcmp(cmd, "DIR", 3) ? usbf_dir :
                                !memcmp(cmd, "MNU", 3) ? usbf_menu :
                                !memcmp(cmd, "TST", 3) ? usbf_test : NULL;
        if (handler)
        {
            usbf_gone = false;
            usbf_write(marker, sizeof(marker));
            handler();
            return true;
        }
    }

    usbf_replay_len = len;
    return false;
}

// Bytes kept by usbf_command go to the C64 first (main loop)
static bool usbf_replay(void)
{
    if (usbf_replay_pos >= usbf_replay_len)
    {
        return false;
    }

    if (ef3_can_putc())
    {
        ef3_putc(usbf_replay_buf[usbf_replay_pos++]);
    }

    return true;
}
