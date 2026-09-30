/*
 * Copyright (c) 2026 Kung Fu Flash 2 contributors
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

// Type 85 retains its seven bank bits and bit 7 cartridge-disable control.
#define MD16_LOGICAL_BANKS 128
#define MD16_CACHE_SLOTS BANKED_CACHE_SLOTS
#define MD16_BANK_SIZE BANKED_BANK_SIZE
void magic_desk_16_handler(void);

FORCE_INLINE bool magic_desk_16_read_handler(u32 control, u32 addr)
{
    if ((control & (C64_ROML|C64_ROMH)) != (C64_ROML|C64_ROMH))
    {
        C64_DATA_WRITE(crt_ptr[addr & 0x3fff]);
        return true;
    }
    return false;
}

FORCE_INLINE void magic_desk_16_write_handler(u32 control, u32 addr, u32 data)
{
    (void)addr;
    if (control & C64_IO1) return;
    if (data & 0x80)
    {
        C64_CRT_CONTROL(STATUS_LED_OFF|CRT_PORT_NONE);
        return;
    }
    banked_crt_select_bank(data & banked_crt_bank_mask);
    if (banked_crt_refill_state == BANKED_REFILL_IDLE && !banked_crt_fatal_error)
        C64_CRT_CONTROL(STATUS_LED_ON|CRT_PORT_16K);
}

static void magic_desk_16_init(void)
{
    if (!banked_crt_started)
    {
        banked_crt_fatal_error = true;
        C64_CRT_CONTROL(C64_DMA_HIGH|STATUS_LED_OFF|CRT_PORT_NONE);
        return;
    }
    C64_CRT_CONTROL(C64_DMA_HIGH|STATUS_LED_ON|CRT_PORT_16K);
}
C64_BUS_HANDLER(magic_desk_16)
