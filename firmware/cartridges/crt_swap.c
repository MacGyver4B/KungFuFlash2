/*
 * Copyright (c) 2026 Lroby74 & Claude Opus 5.0 Code
 * Based on the cartridge handlers by Kim Jørgensen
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
 * Cartridge banks paged in from the SD card
 *
 * The CRT image buffer holds 64 banks of 16k (1 MB), but cartridges
 * may have up to 256 banks (4 MB). The banks that do not fit are
 * read from the SD card when the C64 asks for them:
 *
 *  - the bus handler looks the bank up in crt_swap_ptr[].  When the bank is in
 *    memory - the normal case - this costs one extra load and one branch
 *    compared to the fixed crt_banks[] look-up;
 *  - when it is not, the C64 is halted with the DMA line, the way the REU does
 *    it, and the bus handler is switched off so the whole MCU is available for
 *    the SD card read;
 *  - the main loop picks the request up, reads the 16k bank into the least
 *    recently used slot, switches the bus handler back on and releases the C64.
 *    When the CRT file is in one piece on the SD card, which it nearly always
 *    is, the bank is read with a single SD card command.
 *
 * A game only ever touches a part of its banks, so after the first seconds
 * everything it uses is in memory and no further reads take place.
 *
 * When the cartridge has 64 banks or less, crt_swap_ptr[] simply holds the same
 * pointers as crt_banks[] and nothing else in here is ever used.
 ******************************************************************************/

#define CRT_SWAP_SLOTS      64
#define CRT_SWAP_MAX_BANKS  256
#define CRT_SWAP_NO_BANK    0xffff

// Bank number -> where the bank is in the image buffer, NULL when not in memory.
// Banks 64-127 mirror the low banks until crt_swap_setup() says otherwise, so
// the table is safe to use even if the image was never loaded by this firmware
static u8 *crt_swap_ptr[CRT_SWAP_MAX_BANKS] =
{
    CRT_BANK(0),
    CRT_BANK(1),
    CRT_BANK(2),
    CRT_BANK(3),
    CRT_BANK(4),
    CRT_BANK(5),
    CRT_BANK(6),
    CRT_BANK(7),
    CRT_BANK(8),
    CRT_BANK(9),
    CRT_BANK(10),
    CRT_BANK(11),
    CRT_BANK(12),
    CRT_BANK(13),
    CRT_BANK(14),
    CRT_BANK(15),
    CRT_BANK(16),
    CRT_BANK(17),
    CRT_BANK(18),
    CRT_BANK(19),
    CRT_BANK(20),
    CRT_BANK(21),
    CRT_BANK(22),
    CRT_BANK(23),
    CRT_BANK(24),
    CRT_BANK(25),
    CRT_BANK(26),
    CRT_BANK(27),
    CRT_BANK(28),
    CRT_BANK(29),
    CRT_BANK(30),
    CRT_BANK(31),
    CRT_BANK(32),
    CRT_BANK(33),
    CRT_BANK(34),
    CRT_BANK(35),
    CRT_BANK(36),
    CRT_BANK(37),
    CRT_BANK(38),
    CRT_BANK(39),
    CRT_BANK(40),
    CRT_BANK(41),
    CRT_BANK(42),
    CRT_BANK(43),
    CRT_BANK(44),
    CRT_BANK(45),
    CRT_BANK(46),
    CRT_BANK(47),
    CRT_BANK(48),
    CRT_BANK(49),
    CRT_BANK(50),
    CRT_BANK(51),
    CRT_BANK(52),
    CRT_BANK(53),
    CRT_BANK(54),
    CRT_BANK(55),
    CRT_BANK(56),
    CRT_BANK(57),
    CRT_BANK(58),
    CRT_BANK(59),
    CRT_BANK(60),
    CRT_BANK(61),
    CRT_BANK(62),
    CRT_BANK(63),
    CRT_BANK(0),
    CRT_BANK(1),
    CRT_BANK(2),
    CRT_BANK(3),
    CRT_BANK(4),
    CRT_BANK(5),
    CRT_BANK(6),
    CRT_BANK(7),
    CRT_BANK(8),
    CRT_BANK(9),
    CRT_BANK(10),
    CRT_BANK(11),
    CRT_BANK(12),
    CRT_BANK(13),
    CRT_BANK(14),
    CRT_BANK(15),
    CRT_BANK(16),
    CRT_BANK(17),
    CRT_BANK(18),
    CRT_BANK(19),
    CRT_BANK(20),
    CRT_BANK(21),
    CRT_BANK(22),
    CRT_BANK(23),
    CRT_BANK(24),
    CRT_BANK(25),
    CRT_BANK(26),
    CRT_BANK(27),
    CRT_BANK(28),
    CRT_BANK(29),
    CRT_BANK(30),
    CRT_BANK(31),
    CRT_BANK(32),
    CRT_BANK(33),
    CRT_BANK(34),
    CRT_BANK(35),
    CRT_BANK(36),
    CRT_BANK(37),
    CRT_BANK(38),
    CRT_BANK(39),
    CRT_BANK(40),
    CRT_BANK(41),
    CRT_BANK(42),
    CRT_BANK(43),
    CRT_BANK(44),
    CRT_BANK(45),
    CRT_BANK(46),
    CRT_BANK(47),
    CRT_BANK(48),
    CRT_BANK(49),
    CRT_BANK(50),
    CRT_BANK(51),
    CRT_BANK(52),
    CRT_BANK(53),
    CRT_BANK(54),
    CRT_BANK(55),
    CRT_BANK(56),
    CRT_BANK(57),
    CRT_BANK(58),
    CRT_BANK(59),
    CRT_BANK(60),
    CRT_BANK(61),
    CRT_BANK(62),
    CRT_BANK(63),
    CRT_BANK(0),
    CRT_BANK(1),
    CRT_BANK(2),
    CRT_BANK(3),
    CRT_BANK(4),
    CRT_BANK(5),
    CRT_BANK(6),
    CRT_BANK(7),
    CRT_BANK(8),
    CRT_BANK(9),
    CRT_BANK(10),
    CRT_BANK(11),
    CRT_BANK(12),
    CRT_BANK(13),
    CRT_BANK(14),
    CRT_BANK(15),
    CRT_BANK(16),
    CRT_BANK(17),
    CRT_BANK(18),
    CRT_BANK(19),
    CRT_BANK(20),
    CRT_BANK(21),
    CRT_BANK(22),
    CRT_BANK(23),
    CRT_BANK(24),
    CRT_BANK(25),
    CRT_BANK(26),
    CRT_BANK(27),
    CRT_BANK(28),
    CRT_BANK(29),
    CRT_BANK(30),
    CRT_BANK(31),
    CRT_BANK(32),
    CRT_BANK(33),
    CRT_BANK(34),
    CRT_BANK(35),
    CRT_BANK(36),
    CRT_BANK(37),
    CRT_BANK(38),
    CRT_BANK(39),
    CRT_BANK(40),
    CRT_BANK(41),
    CRT_BANK(42),
    CRT_BANK(43),
    CRT_BANK(44),
    CRT_BANK(45),
    CRT_BANK(46),
    CRT_BANK(47),
    CRT_BANK(48),
    CRT_BANK(49),
    CRT_BANK(50),
    CRT_BANK(51),
    CRT_BANK(52),
    CRT_BANK(53),
    CRT_BANK(54),
    CRT_BANK(55),
    CRT_BANK(56),
    CRT_BANK(57),
    CRT_BANK(58),
    CRT_BANK(59),
    CRT_BANK(60),
    CRT_BANK(61),
    CRT_BANK(62),
    CRT_BANK(63),
    CRT_BANK(0),
    CRT_BANK(1),
    CRT_BANK(2),
    CRT_BANK(3),
    CRT_BANK(4),
    CRT_BANK(5),
    CRT_BANK(6),
    CRT_BANK(7),
    CRT_BANK(8),
    CRT_BANK(9),
    CRT_BANK(10),
    CRT_BANK(11),
    CRT_BANK(12),
    CRT_BANK(13),
    CRT_BANK(14),
    CRT_BANK(15),
    CRT_BANK(16),
    CRT_BANK(17),
    CRT_BANK(18),
    CRT_BANK(19),
    CRT_BANK(20),
    CRT_BANK(21),
    CRT_BANK(22),
    CRT_BANK(23),
    CRT_BANK(24),
    CRT_BANK(25),
    CRT_BANK(26),
    CRT_BANK(27),
    CRT_BANK(28),
    CRT_BANK(29),
    CRT_BANK(30),
    CRT_BANK(31),
    CRT_BANK(32),
    CRT_BANK(33),
    CRT_BANK(34),
    CRT_BANK(35),
    CRT_BANK(36),
    CRT_BANK(37),
    CRT_BANK(38),
    CRT_BANK(39),
    CRT_BANK(40),
    CRT_BANK(41),
    CRT_BANK(42),
    CRT_BANK(43),
    CRT_BANK(44),
    CRT_BANK(45),
    CRT_BANK(46),
    CRT_BANK(47),
    CRT_BANK(48),
    CRT_BANK(49),
    CRT_BANK(50),
    CRT_BANK(51),
    CRT_BANK(52),
    CRT_BANK(53),
    CRT_BANK(54),
    CRT_BANK(55),
    CRT_BANK(56),
    CRT_BANK(57),
    CRT_BANK(58),
    CRT_BANK(59),
    CRT_BANK(60),
    CRT_BANK(61),
    CRT_BANK(62),
    CRT_BANK(63)
};

// Slot number -> the bank it holds, CRT_SWAP_NO_BANK when the slot is free
static u16 crt_swap_owner[CRT_SWAP_SLOTS];

// Bank number -> when the C64 last selected it, for the least recently used
// slot to be found
static u32 crt_swap_used[CRT_SWAP_MAX_BANKS];
static u32 crt_swap_clock;

// Bank number -> where its 16k image starts in the CRT file, 0 when the CRT
// has no such bank
static u32 crt_swap_offset[CRT_SWAP_MAX_BANKS];

// The bank the C64 has asked for and we do not have.  Written by the bus
// handler, read by the main loop
static volatile u16 crt_swap_wanted = CRT_SWAP_NO_BANK;

// The CRT file stays open for as long as the cartridge is running
static FIL crt_swap_file;
static bool crt_swap_enabled;

// Where the CRT file starts on the SD card when it is in one piece, 0 when it
// is not.  A bank does not start on a sector boundary, so FatFs would need
// three SD card commands for it; read directly it is one, into this buffer
static LBA_t crt_swap_first_sector;

#define CRT_SWAP_BUF_SECTORS    (16*1024/512 + 1)
__attribute__((__section__(".sram2.4"), __aligned__(32)))
static u8 crt_swap_buf[CRT_SWAP_BUF_SECTORS * 512];

// Which banks were in memory the last time this cartridge ran, kept in a small
// file next to the CRT.
//
// Reading a bank stops the C64 for a millisecond or more, tens of raster
// lines.  On a loading screen nobody notices; in the middle of a game with
// raster interrupts it can wreck the display for good.  So the banks the game
// actually uses are read back BEFORE the C64 is started - it is still held in
// reset at that point, so it costs nothing at all - and then no bank has to be
// read while the game is running.

/******************************************************************************
* Called while the CRT image is being loaded
******************************************************************************/
static void crt_swap_init(void)
{
    crt_swap_enabled = false;
    crt_swap_wanted = CRT_SWAP_NO_BANK;
    crt_swap_clock = CRT_SWAP_SLOTS;
    crt_swap_first_sector = 0;

    for (u32 i=0; i<CRT_SWAP_MAX_BANKS; i++)
    {
        crt_swap_offset[i] = 0;
        crt_swap_used[i] = 0;
        // Banks 64-127 mirror the low banks, as they did before this file
        // existed.  crt_swap_setup() overrides this when the cartridge really
        // has more than 64 banks
        crt_swap_ptr[i] = crt_banks[i & (CRT_SWAP_SLOTS - 1)];
    }

    for (u32 i=0; i<CRT_SWAP_SLOTS; i++)
    {
        crt_swap_owner[i] = CRT_SWAP_NO_BANK;
    }
}

// Remember where a bank is in the CRT file.  Only whole 16k banks at $8000 can
// be read back later, which is what a Magic Desk 16K cartridge has
static void crt_swap_note_bank(u32 bank, u32 start_address, u32 image_size,
                               u32 file_offset)
{
    if (bank < CRT_SWAP_MAX_BANKS && start_address == 0x8000 &&
        image_size == 16*1024)
    {
        crt_swap_offset[bank] = file_offset;
    }
}

/******************************************************************************
* Called when the CRT image has been loaded.  Returns the number of banks that
* will be paged in from the SD card, or 0 when the cartridge fits in memory
******************************************************************************/
static u8 crt_swap_setup(const char *file_name)
{
    u8 banks = 0;
    for (u32 bank=CRT_SWAP_SLOTS; bank<CRT_SWAP_MAX_BANKS; bank++)
    {
        if (crt_swap_offset[bank])
        {
            banks = bank + 1;
        }
    }

    if (!banks)
    {
        return 0;
    }

    // Every bank we may have to read back has to be in the file
    for (u32 bank=0; bank<banks; bank++)
    {
        if (!crt_swap_offset[bank])
        {
            wrn("Bank %u is not a whole 16k bank - no SD card paging", bank);
            return 0;
        }
    }

    if (!file_open(&crt_swap_file, file_name, FA_READ))
    {
        return 0;
    }
    crt_swap_first_sector = file_contiguous_sector(&crt_swap_file);

    // The low banks are in memory already.  Give the high ones the lowest
    // priority, so that the loader in bank 0 is the last to be thrown out
    for (u32 slot=0; slot<CRT_SWAP_SLOTS; slot++)
    {
        crt_swap_owner[slot] = slot;
        crt_swap_used[slot] = (CRT_SWAP_SLOTS - 1) - slot;
    }

    for (u32 bank=CRT_SWAP_SLOTS; bank<CRT_SWAP_MAX_BANKS; bank++)
    {
        crt_swap_ptr[bank] = NULL;
    }

    crt_swap_enabled = true;

    log_print("Paging %u banks from the SD card\n", banks);
    return banks;
}

/******************************************************************************
 * Stopping the C64 while its bank is fetched
 *
 * The C64 cannot go on while the bank it asked for is not there.  The DMA line
 * is handled the way the REU does it: the DMA handler takes over the bus
 * interrupt before the line goes low, and lets the C64 go at the end of a CPU
 * cycle with the bus handler already back, so that the very next cycle is
 * served.  In between the bus interrupt is off, which gives the whole MCU to the
 * bank.  The C64 is not running, so nothing is missed.
 *
 * Used for fetching a cartridge bank and for writing EEPROM save file when
 * the SD card cannot be written with the C64 running.
 ******************************************************************************/
#define C64_HOLD_IDLE       0
#define C64_HOLD_REQUESTED  1
#define C64_HOLD_HELD       2
#define C64_HOLD_RELEASE    3

static volatile u8 c64_hold_state;

void c64_hold_dma_handler(void);

FORCE_INLINE void c64_hold_for_sd(void)
{
    if ((C64_CONTROL_READ() & (C64_BA|C64_WRITE)) == (C64_BA|C64_WRITE))
    {
        return;
    }
    
    c64_hold_handler = C64_HANDLER;
    c64_hold_state = C64_HOLD_REQUESTED;
    COMPILER_BARRIER();

    // Halt the C64 the way the REU does
    C64_INSTALL_HANDLER(c64_hold_dma_handler);
    C64_DMA_HANDLER_ENABLE();
    C64_CRT_CONTROL(C64_DMA_LOW|STATUS_LED_OFF);
}

// The main loop can go ahead once the C64 has stopped and the bus handler is off
static inline bool c64_held_for_sd(void)
{
    return c64_hold_state == C64_HOLD_HELD;
}

static void c64_release_after_sd(void)
{
    c64_hold_state = C64_HOLD_RELEASE;
    COMPILER_BARRIER();

    // The DMA handler lets the C64 go
    c64_dma_interface_enable_no_config();
}

FORCE_INLINE void c64_hold_dma_bus_handler(void)
{
    u8 state = c64_hold_state;

    // Wait for the end of the CPU cycle
    u32 phi2_low = DWT->COMP1;
    COMPILER_BARRIER();
    WAIT_UNTIL(phi2_low);

    if (state == C64_HOLD_REQUESTED)
    {
        // The C64 has stopped. Give the whole MCU to the bank switch
        C64_INTERFACE_DISABLE();
        c64_hold_state = C64_HOLD_HELD;
    }
    else if (state == C64_HOLD_RELEASE)
    {
        // The bus handler has to be running before the C64 is let go or the
        // first cycle after the DMA line is released would not be served
        C64_HANDLER_ENABLE();
        C64_INSTALL_HANDLER(c64_hold_handler);
        c64_hold_state = C64_HOLD_IDLE;

        // We have to wait until the end of the CPU cycle to release DMA
        C64_CRT_CONTROL(C64_DMA_HIGH|STATUS_LED_ON);
    }
}

C64_DMA_BUS_HANDLER(c64_hold)

/******************************************************************************
 * C64 bus handler side: select bank and swap in cache if required
 ******************************************************************************/
FORCE_INLINE void crt_select_bank(u32 bank)
{
    u8 *bank_ptr = crt_swap_ptr[bank];
    crt_swap_used[bank] = ++crt_swap_clock;

    if (bank_ptr)
    {
        crt_ptr = bank_ptr;
    }
    else
    {
        crt_swap_wanted = (u16)bank;
        c64_hold_for_sd();
    }
}

/******************************************************************************
 * Main loop side: read the bank the C64 is waiting for
 ******************************************************************************/
static bool crt_swap_load(u32 bank, u8 *buf)
{
    u32 offset = crt_swap_offset[bank];
    if (!crt_swap_first_sector)
    {
        return file_seek(&crt_swap_file, offset) &&
               file_read(&crt_swap_file, buf, 16*1024) == 16*1024;
    }

    // The sectors the bank is in, with one SD card command
    u32 skip = offset % 512;
    u32 sectors = (skip + 16*1024 + 511) / 512;
    DRESULT res = disk_read(0, crt_swap_buf,
                            crt_swap_first_sector + offset / 512, sectors);

    if (res != RES_OK)
    {
        return false;
    }

    memcpy(buf, crt_swap_buf + skip, 16*1024);
    return true;
}

static u8 *crt_swap_read_bank(u32 bank)
{
    if (bank >= CRT_SWAP_MAX_BANKS || !crt_swap_offset[bank])
    {
        return NULL;
    }

    // A free slot, or the one whose bank was used longest ago
    u32 slot = 0;
    u32 oldest = 0xffffffff;
    for (u32 i=0; i<CRT_SWAP_SLOTS; i++)
    {
        u16 owner = crt_swap_owner[i];
        if (owner == CRT_SWAP_NO_BANK)
        {
            slot = i;
            break;
        }

        if (crt_swap_used[owner] < oldest)
        {
            oldest = crt_swap_used[owner];
            slot = i;
        }
    }

    u16 old_bank = crt_swap_owner[slot];
    if (old_bank != CRT_SWAP_NO_BANK)
    {
        crt_swap_ptr[old_bank] = NULL;
    }
    crt_swap_owner[slot] = CRT_SWAP_NO_BANK;

    u8 *buf = CRT_BANK(slot);
    if (!crt_swap_load(bank, buf))
    {
        err("Failed to read CRT bank %u from the SD card", bank);
        return NULL;
    }

    crt_swap_owner[slot] = (u16)bank;
    crt_swap_ptr[bank] = buf;
    return buf;
}

/******************************************************************************
 * Called from the main loop.  Does nothing at all unless the C64 is waiting,
 * or the bank list is due to be written
 ******************************************************************************/
FORCE_INLINE void crt_swap_service(void)
{
    u32 bank = crt_swap_wanted;
    if (bank == CRT_SWAP_NO_BANK && (!c64_held_for_sd()))
    {
        return;
    }

    u8 *buf = crt_swap_read_bank(bank);
    if (buf)
    {
        crt_ptr = buf;
    }
    // On a read error the C64 keeps the bank it had.  A frozen C64 would be
    // worse than a wrong bank

    crt_swap_wanted = CRT_SWAP_NO_BANK;
    c64_release_after_sd();
}
