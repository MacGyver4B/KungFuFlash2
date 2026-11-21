/*
 * Copyright (c) 2026 natas666 und Holger Gryska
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

static u8 mdp_eeprom_mask;

// $de01 Page register, $de03 Control register (bit 0: SRAM half, bit 5: SRAM/EEPROM select)
static u8 mdp_page_reg;
static u8 mdp_ctrl_reg;

/******************************************************************************
* C64 bus read callback
******************************************************************************/
FORCE_INLINE bool mdp_read_handler(u32 control, u32 addr)
{
    if (!(control & C64_ROML))
    {
        C64_DATA_WRITE(crt_ptr[addr & 0x1fff]);
        return true;
    }

    if (!(control & C64_IO2))
    {
        if (mdp_ctrl_reg & 0x20)
        {
            // Bit 5 = 1 -> SRAM active, bit 0 selects 64K bank 0/1
            u32 i = (mdp_page_reg << 8) | (addr & 0xff);
            if ((mdp_ctrl_reg & 0x01) == 0)
            {
                C64_DATA_WRITE(crt_ram_buf[i]);
            }
            else
            {
                C64_DATA_WRITE(dat_buf[i]);
            }
        }
        else
        {
            // Bit 5 = 0 -> EEPROM active, page masked to the loaded chip size
            C64_DATA_WRITE(crt_eep_buf[((mdp_page_reg & mdp_eeprom_mask) << 8) | (addr & 0xff)]);
        }
        return true;
    }

    return false;
}

/******************************************************************************
* C64 bus write callback
******************************************************************************/
FORCE_INLINE void mdp_write_handler(u32 control, u32 addr, u32 data)
{
    if (!(control & C64_IO1))
    {     
        switch (addr & 0xff)
        {
            case 0x00:  // $de00 Bank register (unchanged from magic_desk.c)
            {
                if (!(data & 0x80))
                {
                    // Enable cartridge
                    C64_CRT_CONTROL(STATUS_LED_ON|CRT_PORT_8K);

                    crt_ptr = crt_banks[(data >> 1) & 0x3f];
                    if (data & 0x01)
                    {
                        // Use ROMH location for odd banks
                        crt_ptr += 0x2000;
                    }
                }
                else
                {
                    // Disable cartridge
                    C64_CRT_CONTROL(STATUS_LED_OFF|CRT_PORT_NONE);
                }
            }
            return;

            case 0x01:  // $de01 Page register
            {
                mdp_page_reg = (u8)data;
            }
            return;

            case 0x03:  // $de03 Control register
            {
                mdp_ctrl_reg = (u8)data;
            }
            return;
        }
        return;
    }

    if (!(control & C64_IO2))
    {
        if (mdp_ctrl_reg & 0x20)
        {
			// Bit 5 = 1 -> SRAM active, bit 0 selects 64K bank 0/1
            u32 i = (mdp_page_reg << 8) | (addr & 0xff);
            if ((mdp_ctrl_reg & 0x01) == 0)
            {
                crt_ram_buf[i] = (u8)data;
            }
            else
            {
                dat_buf[i] = (u8)data;
            }
            sram_changed();
        }
        else
        {
            crt_eep_buf[((mdp_page_reg & mdp_eeprom_mask) << 8) | (addr & 0xff)] = (u8)data;
            eeprom_changed();
        }
        return;
    }
}

static void mdp_init(void)
{
    if (sram_size == 0)
    {
        sram_size = 128*1024;
        ram_buf(128*1024 - 1) = 0xF1;
        ram_buf(128*1024 - 2) = 0xCA;
    }
    if (eeprom_size == 0)
    {
        eeprom_size = 32*1024;
        crt_eep_buf[32*1024 - 1] = 0xF1;
        crt_eep_buf[32*1024 - 2] = 0xCA;
    }

    mdp_page_reg = 0;
    mdp_ctrl_reg = 0;   // Bit 5 = 0 -> EEPROM active by default, matches power-on behavior
    mdp_eeprom_mask = (eeprom_size >> 8) - 1;
    
    C64_CRT_CONTROL(STATUS_LED_ON|CRT_PORT_8K);
}

C64_BUS_HANDLER(mdp)