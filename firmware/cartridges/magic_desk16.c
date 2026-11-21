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

/*
 * "Magic Desk 16K" (CRT type 85), also known as Magic Desk 2.
 * https://github.com/crystalct/MagicDesk2
 *
 * ROM is always mapped in at $8000-$bfff (16k game config) and there is a
 * single write only register at $de00, mirrored over the whole $de00-$deff
 * range:
 *
 *   bit 0-6   16k bank number
 *   bit 7     1 = cartridge disabled
 *
 * The cartridge supports up to 128 banks (2 MB) and only the first 64 banks
 * fit in the CRT buffer, so the banks above that are paged in from the SD card
 * when the C64 asks for them - see crt_swap.c
 */

/******************************************************************************
* C64 bus write callback
******************************************************************************/
FORCE_INLINE void magic_desk16_write_handler(u32 control, u32 addr, u32 data)
{
    // The register is mirrored over $de00-$deff, so the address is ignored
    if (!(control & C64_IO1))
    {
        if (data & 0x80)
        {
            // Disable cartridge.  No point in fetching a bank the C64 has just
            // switched away from
            C64_CRT_CONTROL(STATUS_LED_OFF|CRT_PORT_NONE);
        }
        else
        {
            // Enable cartridge
            C64_CRT_CONTROL(STATUS_LED_ON|CRT_PORT_16K);
            // Select bank and swap in cache if required
            crt_select_bank(data & 0x7f);
        }
    }
}

static void magic_desk16_init(void)
{
    C64_CRT_CONTROL(STATUS_LED_ON|CRT_PORT_16K);
}

// ROML and ROMH are served from the selected 16k bank, as for a normal cartridge
C64_BUS_HANDLER_READ(magic_desk16, crt_read_handler)
