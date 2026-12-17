/*
 * Kung Fu Flash 2 high-level emulation (HLE) for VICE
 *
 * Replacement for cartridges/cartridge.c. VICE handles the KFF registers
 * ($DE00-$DEFF) itself on the shared KFF RAM and data buffer; cartridges
 * selected in the launcher are emulated by VICE (cartridge_attach).
 *
 * Altered source version of the Kung Fu Flash 2 firmware.
 */

#include <stdlib.h>
#include "cartridge.h"

/******************************************************************************
* KFF registers (same layout as cartridges/kff.c)
******************************************************************************/
#define KFF_BUF (dat_buf)
#define KFF_RAM (crt_ram_buf)

#define KFF_COMMAND (*((volatile u8*)(KFF_RAM + 1)))
#define KFF_READ_PTR (*((u16*)(KFF_RAM + 4)))
#define KFF_WRITE_PTR (*((u16*)(KFF_RAM + 6)))
#define KFF_ID (*((u8*)(KFF_RAM + 9)))

static void kff_set_command(u8 cmd)
{
    KFF_READ_PTR = 0;
    KFF_WRITE_PTR = 0;

    COMPILER_BARRIER();
    KFF_COMMAND = cmd;
}

static bool kff_get_reply(u8 cmd, u8 *reply)
{
    *reply = KFF_COMMAND;
    if (cmd != *reply)
    {
        KFF_READ_PTR = 0;
        KFF_WRITE_PTR = 0;
        return true;
    }

    // No reply yet: let the C64 run (instead of busy waiting)
    hle_yield();
    return false;
}

static u8 kff_receive_byte(void)
{
    return KFF_BUF[KFF_READ_PTR++];
}

static void kff_send_byte(u8 data)
{
    KFF_BUF[KFF_WRITE_PTR++] = data;
}

static void kff_init(void)
{
    C64_CRT_CONTROL(STATUS_LED_ON|CRT_PORT_ULTIMAX);

    KFF_ID = KFF_ID_VALUE;
    kff_set_command(CMD_NONE);
}

/******************************************************************************
* REU: the REU of VICE instead of crt_buf
******************************************************************************/
#define REU_SIZE    (1024*1024)

static inline bool hle_reu_allowed(void)
{
    return !(cfg_file.flags & CFG_FLAG_REU_DISABLED) &&
           cfg_file.boot_type != CFG_CRT;
}

// The REU of VICE, or crt_buf as on the KFF2 if VICE has no 1 MB REU (REU
// disabled in the settings, cartridge running)
static u8 * hle_vice_reu(void)
{
    uint32_t size = 0;
    u8 *mem = HOST->reu_mem(&size);
    if (!mem && hle_reu_allowed())
    {
        HOST->reu_enable(1);
        mem = HOST->reu_mem(&size);
    }

    return (mem && size >= REU_SIZE) ? mem : NULL;
}

static u8 * reu_mem(void)
{
    u8 *mem = hle_vice_reu();
    return mem ? mem : crt_buf;
}

static inline bool reu_is_updated(void)
{
    return hle_vice_reu() ? HOST->reu_dirty(0) != 0 : crt_buf_header.updated;
}

static inline void reu_clear_updated(void)
{
    if (hle_vice_reu())
    {
        HOST->reu_dirty(1);
    }
    crt_buf_header.updated = false;
}

/******************************************************************************
* Modes of the firmware: only the REU matters for VICE. The REU of VICE stays
* enabled while allowed, as disabling it would lose its content (crt_buf
* keeps it on the real hardware)
******************************************************************************/
static u8 *crt_ptr;

static void kff_handler(void) {}
static void kff_reu_handler(void) {}
static void reu_handler(void) {}
static void ef3_handler(void) {}

static void hle_install_handler(void (*handler)(void))
{
    HOST->reu_enable(hle_reu_allowed() ? 1 : 0);

    if (handler == ef3_handler)
    {
        hle_log("KFF2 HLE: EasyFlash 3/USB mode is not emulated");
    }
}

#define C64_INSTALL_HANDLER(handler) hle_install_handler(handler)

static void kff_reu_init(void)
{
    kff_init();
}

static void reu_init(void)
{
}

static void ef_init(void)
{
    kff_init();
}

static inline u8 ef3_getc(void)
{
    return 0;
}

static inline void ef3_putc(u8 c)
{
    (void)c;
}

static inline bool ef3_can_putc(void)
{
    return true;
}

/******************************************************************************
* Cartridges: VICE emulates them (cartridge_attach)
******************************************************************************/
#define EEPROM_FILE_EXTENSION    "eep"
#define SRAM_FILE_EXTENSION      "ram"

static bool sram_save_req;
static u32 sram_size, eeprom_size;
static bool clear_ram_on_start;

static void crt_swap_init(void) {}
static void crt_mem_init(void) {}
static void crt_mem_open(const char *file_name) { (void)file_name; }
static void crt_swap_note_bank(u32 bank, u32 start_address, u32 image_size,
                               u32 pos)
{
    (void)bank; (void)start_address; (void)image_size; (void)pos;
}
static u8 crt_swap_setup(const char *file_name) { (void)file_name; return 0; }
static void crt_install_handler(CFG_CRT_HEADER *crt_header) { (void)crt_header; }
static void c64_clear_ram(void) {}

static bool sram_write_file(FIL *file)
{
    (void)file;
    return false;
}

// All cartridge types are handed to VICE
static bool crt_is_supported(u32 cartridge_type)
{
    (void)cartridge_type;
    return true;
}

static void hle_put_u16be(u8 *p, u32 v)
{
    p[0] = v >> 8;
    p[1] = v;
}

static void hle_put_u32be(u8 *p, u32 v)
{
    p[0] = v >> 24;
    p[1] = v >> 16;
    p[2] = v >> 8;
    p[3] = v;
}

// Wrap a plain ROM file (.bin/.rom) into a generic CRT image
static u32 hle_rom_to_crt(u8 *crt, const u8 *rom, u32 len, bool ultimax)
{
    memset(crt, 0, 0x40);
    memcpy(crt, "C64 CARTRIDGE   ", 16);
    hle_put_u32be(crt + 0x10, 0x40);
    hle_put_u16be(crt + 0x14, 0x0100);       // Version 1.0
    crt[0x18] = ultimax ? 1 : 0;                // EXROM
    crt[0x19] = (ultimax || len > 8*1024) ? 0 : 1;  // GAME
    memcpy(crt + 0x20, "KFF2 HLE ROM", 12);

    u32 pos = 0x40;
    for (u32 i=0; i<len; i+=8*1024)
    {
        u32 size = len - i > 8*1024 ? 8*1024 : len - i;
        u16 addr = i ? (ultimax ? 0xe000 : 0xa000) :
                       ((ultimax && len <= 8*1024) ? 0xe000 : 0x8000);
        memcpy(crt + pos, "CHIP", 4);
        hle_put_u32be(crt + pos + 4, size + 0x10);
        hle_put_u16be(crt + pos + 8, 0);        // ROM
        hle_put_u16be(crt + pos + 10, 0);       // Bank
        hle_put_u16be(crt + pos + 12, addr);
        hle_put_u16be(crt + pos + 14, size);
        memcpy(crt + pos + 16, rom + i, size);
        pos += size + 0x10;
    }

    return pos;
}

static bool chdir_last(void);

// Start the selected CRT (or ROM) file in VICE
static bool hle_start_crt(void)
{
    if (!cfg_file.file[0] || !chdir_last())
    {
        return false;
    }

    FIL file;
    if (!file_open(&file, cfg_file.file, FA_READ))
    {
        return false;
    }

    u32 size = f_size(&file);
    bool rom = (cfg_file.crt.flags & CRT_FLAG_ROM) != 0;
    if (!size || (rom && size > 16*1024))
    {
        file_close(&file);
        return false;
    }

    u8 *buf = malloc(rom ? 0x40 + 2*0x10 + size : size);
    u8 *rom_buf = rom ? malloc(size) : NULL;
    if (!buf || (rom && !rom_buf))
    {
        free(buf);
        free(rom_buf);
        file_close(&file);
        return false;
    }

    bool ok = file_read(&file, rom ? rom_buf : buf, size) == size;
    file_close(&file);

    if (ok && rom)
    {
        bool ultimax = cfg_file.crt.game == 0 && cfg_file.crt.exrom == 1;
        size = hle_rom_to_crt(buf, rom_buf, size, ultimax);
    }

    HOST->reu_enable(0);    // No REU with cartridges, like the real hardware
    ok = ok && HOST->cartridge_attach(buf, size) == 0;
    free(buf);
    free(rom_buf);

    if (ok)
    {
        // A reset of the C64 restarts the cartridge in VICE, not the firmware
        hle_crt_attached = true;
        c64_reset_detect_disable();
    }

    return ok;
}

/******************************************************************************
* Misc. hardware helpers
******************************************************************************/
#define __REV(x)    __builtin_bswap32(x)
#define __REV16(x)  __builtin_bswap16(x)

#define MODIFY_REG(REG, CLEARMASK, SETMASK) \
    ((REG) = (((REG) & (~(CLEARMASK))) | (SETMASK)))

static u64 hle_cyccnt_start;

static inline void cyccnt_timer_start(void)
{
    hle_cyccnt_start = hle_clk();
}

static inline bool cyccnt_timer_elapsed_ms(u32 ms)
{
    return hle_clk() - hle_cyccnt_start >= hle_ms_to_clk(ms);
}

static u32 hle_control_read(void)
{
    unsigned int buttons = HOST->buttons();
    return ((buttons & KFF2HLE_BTN_MENU) ? MENU_BTN : 0) |
           ((buttons & KFF2HLE_BTN_SPECIAL) ? SPECIAL_BTN : 0) | C64_RESET;
}

#define C64_CONTROL_READ() hle_control_read()
