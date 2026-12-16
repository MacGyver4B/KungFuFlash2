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

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include "common.h"
#include "commands.h"
#include "file_types.h"
#include "runtime.c"
#include "memory.c"
#include "hal.c"
#include "print.c"
#include "fatfs.c"
#include "filesystem.c"
#include "file_types.c"
#include "cartridge.c"
#include "commands.c"
#include "disk_drive.h"
#include "menu.c"
#include "disk_drive.c"
#include "eapi.c"
#include "diagnostic.c"

int main(void)
{
    configure_system();
    log_print("\nSystem configured\n");

    while (!mount_sd_card())
    {
        if (!c64_interface_active())
        {
            c64_launcher_enable();
            c64_send_message("Please insert a FAT formatted SD card");
        }
        else
        {
            delay_ms(1000);
        }
    }
    
    crt_swap_init();                // bank table for CRTs over 1 MB (crt_swap.c)
    utilities_init();               // ARM utilities from /utilities into the SRD SRAM
    autoload_reu();
	// Copy RAM buffer to crt_buf to free up dat_buf for KFF
    crt_sram_copy();

    if (!auto_boot() || no_autostart_prg())
    {
        c64_disable();
        c64_launcher_enable();
        menu_loop();
    }

    if (cfg_file.boot_type == CFG_CRT || cfg_file.boot_type == CFG_DISK)
    {
#if !(LOG_USB)
        // Disable all interrupts besides the C64 bus handler beyond this point
        // to ensure consistent response times
        usb_disable();
#endif
    }

    if (!c64_set_mode())
    {
        c64_disable();
        restart_to_menu();
    }

    if (cfg_file.boot_type == CFG_TXT)
    {
        start_text_reader();
        restart_to_menu();
    }
    else if (cfg_file.boot_type == CFG_DISK)
    {
        disk_loop();
    }
    else if (cfg_file.boot_type == CFG_CRT &&
             cfg_file.crt.type == CRT_EASYFLASH)
    {
        eapi_loop();
    }
    else if (cfg_file.boot_type == CFG_DIAG)
    {
        diag_loop();
    }

    dbg("In main loop...");
    while (true)
    {
        // Read cartridge bank from SD card if C64 is waiting for one
        crt_swap_service();

        // Save EEPROM content if CRT has written it
        eeprom_service();

        // Forward data from USB to C64
        if (usb_gotc() && ef3_can_putc())
        {
            ef3_putc(usb_getc());
        }

        // Forward data from C64 to USB
        if (ef3_gotc() && usb_can_putc())
        {
            usb_putc(ef3_getc());
        }
    }
}