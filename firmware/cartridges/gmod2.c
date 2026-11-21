/*
 * Copyright (c) 2026 Lroby74 & Claude Opus 5.0 Code
 * Based on the cartridge handlers by Kim Jørgensen, and on the GMod2 and
 * M93C86 emulation in VICE by Groepaz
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

/*****************************************************************************/

/*
 * "GMod2" (CRT type 60) by Individual Computers.
 *
 * 512k of flash as 64 pages of 8k, plus an M93C86 serial EEPROM - 16 kbit,
 * 1024 words of 16 bit - where the games keep their saves.
 *
 * One write only register at $de00, mirrored over the whole $de00-$deff range:
 *
 *   bit 0-5   8k rom bank
 *   bit 4     EEPROM data input
 *   bit 5     EEPROM clock
 *   bit 6     EXROM (0 = cartridge visible) and EEPROM chip select (1 = on)
 *   bit 7     flash write enable
 *
 * Reading $de00 gives the EEPROM data output in bit 7, while the chip is
 * selected.  Note that the ROM and the EEPROM are never both reachable: bit 6
 * either shows the ROM at $8000 or selects the EEPROM.
 *
 * The flash write mode - bit 7 and bit 6 both set, ultimax at $e000 - is
 * accepted but the flash itself is not emulated: that mode belongs to the
 * GMod2 flash tool, not to the games.
 *
 * See http://wiki.icomp.de/wiki/GMod2
 */

/******************************************************************************
* The M93C86 serial EEPROM
*
* The game clocks the bits in and out one at a time through the register, so
* the whole protocol has to live in the bus handler.  It is cheap: a couple of
* shifts per write to $de00.
******************************************************************************/
#define GMOD2_EEPROM_SIZE   2048    // 16 kbit, 1024 words of 16 bit
#define GMOD2_EEPROM_WORDS  (GMOD2_EEPROM_SIZE / 2)
#define GMOD2_EEPROM_MASK   (GMOD2_EEPROM_WORDS - 1)

static u8 *gmod2_eeprom = crt_eep_buf;

// Commands, from the M93C86 data sheet
#define EE_NONE         0
#define EE_CMD00        1
#define EE_WRITE        2
#define EE_READ         3
#define EE_ERASE        4
#define EE_WEN          5
#define EE_WDS          6
#define EE_ERAL         7
#define EE_WRAL         8
#define EE_READ_DUMMY   9
#define EE_READ_DATA    10
#define EE_IS_BUSY      11
#define EE_IS_READY     12

typedef struct
{
    u32 cs;
    u32 clock;
    u32 din;
    u32 dout;
    u32 in;
    u32 in_count;
    u32 out;
    u32 out_count;
    u32 cmd;
    u32 addr;
    u32 write_enable;
} gmod2_ee_state_t;

static gmod2_ee_state_t gmod2_ee;

FORCE_INLINE void gmod2_ee_reset_input(void)
{
    gmod2_ee.in = 0;
    gmod2_ee.in_count = 0;
}

static void gmod2_ee_finish_cmd(void)
{
    gmod2_ee.cmd = EE_NONE;
    gmod2_ee_reset_input();
}

static void gmod2_ee_write_word_at(u32 word_addr, u32 word_val)
{
    u32 idx = word_addr << 1;
    gmod2_eeprom[idx] = (u8)(word_val >> 8);
    gmod2_eeprom[idx + 1] = (u8)word_val;
}

static void gmod2_ee_commit_change(void)
{
    gmod2_ee_reset_input();
    eeprom_changed();
}

static void gmod2_ee_store_words(u32 start_word, u32 count, u32 word_val)
{
    if (!gmod2_ee.write_enable)
    {
        gmod2_ee_finish_cmd();
        return;
    }

    for (u32 i = 0; i < count; i++)
    {
        gmod2_ee_write_word_at(start_word + i, word_val);
    }

    gmod2_ee_commit_change();
}

FORCE_INLINE u32 gmod2_eeprom_read(void)
{
    if (!gmod2_ee.cs)
    {
        return 0;
    }

    if (gmod2_ee.cmd == EE_IS_BUSY)
    {
        // The software gets to see one busy state, then ready.  Not quite what
        // the real chip does, but it is what the games look for
        gmod2_ee.cmd = EE_IS_READY;
        return 0;
    }

    if (gmod2_ee.cmd == EE_IS_READY)
    {
        gmod2_ee.cmd = EE_NONE;
        return 1;
    }

    return gmod2_ee.dout;
}

FORCE_INLINE void gmod2_eeprom_select(u32 value)
{
    // Every instruction starts with a rising edge on chip select, with the
    // clock held low
    if (!gmod2_ee.cs && value && !gmod2_ee.clock)
    {
        gmod2_ee_reset_input();
    }
    else if (gmod2_ee.cs && !value)
    {
        // A write or erase gets going on the falling edge of chip select, and
        // then reports busy
        if (gmod2_ee.cmd == EE_WRITE || gmod2_ee.cmd == EE_WRAL ||
            gmod2_ee.cmd == EE_ERAL)
        {
            gmod2_ee.cmd = EE_IS_BUSY;
        }
    }

    gmod2_ee.cs = value;

    if (!value && (gmod2_ee.cmd == EE_READ || gmod2_ee.cmd == EE_READ_DUMMY ||
                   gmod2_ee.cmd == EE_READ_DATA))
    {
        // A read is dropped when chip select goes low
        gmod2_ee.cmd = EE_NONE;
    }
}

FORCE_INLINE void gmod2_eeprom_clock(u32 value)
{
    // One bit is taken from the data input on every rising edge of the clock
    if (gmod2_ee.cs && value && !gmod2_ee.clock)
    {
        u32 cmd = gmod2_ee.cmd;

        if (cmd == EE_READ_DUMMY || cmd == EE_READ_DATA)
        {
            if (cmd == EE_READ_DUMMY)
            {
                gmod2_ee.out = gmod2_eeprom[gmod2_ee.addr << 1];
                gmod2_ee.out_count = 0;
                gmod2_ee.cmd = EE_READ_DATA;
            }
            else if (gmod2_ee.out_count == 8)
            {
                gmod2_ee.out = gmod2_eeprom[(gmod2_ee.addr << 1) + 1];
            }
            else if (gmod2_ee.out_count == 16)
            {
                // A read runs on into the next word by itself
                gmod2_ee.addr = (gmod2_ee.addr + 1) & GMOD2_EEPROM_MASK;
                gmod2_ee.out = gmod2_eeprom[gmod2_ee.addr << 1];
                gmod2_ee.out_count = 0;
            }

            gmod2_ee.dout = (gmod2_ee.out >> 7) & 1;
            gmod2_ee.out <<= 1;
            gmod2_ee.out_count++;
        }
        else
        {
            u32 in = (gmod2_ee.in << 1) | gmod2_ee.din;
            u32 cnt = gmod2_ee.in_count + 1;
            gmod2_ee.in = in;
            gmod2_ee.in_count = cnt;

            if (cnt == 1) // Start bit
            {
                if (!gmod2_ee.din)
                {
                    gmod2_ee_reset_input();
                }
            }
            else if (cnt == 3) // Two command bits
            {
                if (in >= 0x04 && in <= 0x07)
                {
                    gmod2_ee.cmd = EE_CMD00 + (in - 0x04);
                }
            }
            else if (cnt == 5) // Five command bits
            {
                if (cmd == EE_CMD00 && in >= 0x10 && in <= 0x13)
                {
                    u32 sub = in - 0x10;
                    gmod2_ee.cmd = EE_WDS + sub;
                    if (sub == 3)
                    {
                        // The chip enables writing here already,
                        // at the fifth bit, not only once the
                        // command is complete
                        gmod2_ee.write_enable = 1;
                    }
                }
            }
            else if (cnt == 13) // Command and address
            {
                u32 addr = in & GMOD2_EEPROM_MASK;

                if (cmd == EE_READ)
                {
                    gmod2_ee.addr = addr;
                    gmod2_ee.cmd = EE_READ_DUMMY;
                    gmod2_ee_reset_input();
                }
                else if (cmd == EE_WDS || cmd == EE_WEN)
                {
                    gmod2_ee.write_enable = (cmd == EE_WEN) ? 1u : 0u;
                    gmod2_ee_finish_cmd();
                }
                else if (cmd == EE_ERASE)
                {
                    gmod2_ee.addr = addr;
                    gmod2_ee_store_words(addr, 1, 0xffffu);
                }
                else if (cmd == EE_ERAL)
                {
                    gmod2_ee_store_words(0, GMOD2_EEPROM_WORDS, 0xffffu);
                }
            }
            else if (cnt == 29) // Command, address and one word of data
            {
                if (cmd == EE_WRITE)
                {
                    u32 addr = (in >> 16) & GMOD2_EEPROM_MASK;
                    gmod2_ee.addr = addr;
                    gmod2_ee_store_words(addr, 1, in);
                }
                else if (cmd == EE_WRAL)
                {
                    gmod2_ee_store_words(0, GMOD2_EEPROM_WORDS, in);
                }
            }
        }
    }

    gmod2_ee.clock = value;
}

/******************************************************************************
* C64 bus read callback
******************************************************************************/
FORCE_INLINE bool gmod2_read_handler(u32 control, u32 addr)
{
    if ((control & (C64_ROML|C64_ROMH)) != (C64_ROML|C64_ROMH))
    {
        C64_DATA_WRITE(crt_ptr[addr & 0x1fff]);
        return true;
    }

    if (!(control & C64_IO1) && gmod2_ee.cs)
    {
        // Only bit 7 comes from the cartridge
        C64_DATA_WRITE(gmod2_eeprom_read() << 7);
        return true;
    }

    return false;
}

/******************************************************************************
* C64 bus write callback
******************************************************************************/
FORCE_INLINE void gmod2_write_handler(u32 control, u32 addr, u32 data)
{
    // The register is mirrored over $de00-$deff, so the address is ignored
    if (!(control & C64_IO1))
    {
        crt_ptr = crt_banks[data & 0x3f];

        if ((data & 0xc0) == 0xc0)
        {
            // Flash write mode.  The flash is not emulated, but the mapping is
            // what the GMod2 flash tool expects to see
            C64_CRT_CONTROL(STATUS_LED_ON|CRT_PORT_ULTIMAX);
        }
        else if (!(data & 0x40))
        {
            // ROM at $8000-$9fff
            C64_CRT_CONTROL(STATUS_LED_ON|CRT_PORT_8K);
        }
        else
        {
            // The EEPROM is selected and the ROM is out of the way
            C64_CRT_CONTROL(STATUS_LED_OFF|CRT_PORT_NONE);
        }

        u32 cs = (data >> 6) & 1;
        gmod2_eeprom_select(cs);

        if (cs)
        {
            gmod2_ee.din = (data >> 4) & 1;
            gmod2_eeprom_clock((data >> 5) & 1);
        }
    }
}

static void gmod2_init(void)
{
    if (eeprom_size == 0) { eeprom_size = 2*1024; }

    memset(&gmod2_ee, 0, sizeof(gmod2_ee));
    C64_CRT_CONTROL(STATUS_LED_ON|CRT_PORT_8K);
}

C64_BUS_HANDLER(gmod2)