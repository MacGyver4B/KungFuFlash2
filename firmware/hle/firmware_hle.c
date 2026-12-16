/*
 * Kung Fu Flash 2 high-level emulation (HLE) for VICE
 *
 * The firmware compiled as one translation unit for the host (like main.c),
 * with the hardware layer replaced by hle_hal.c and the cartridge handlers
 * replaced by hle_cartridge.c.
 *
 * All data of this translation unit (.data/.bss) is reset by kff2hle_lib.c on
 * a firmware restart, like an MCU reset on the real hardware. Buffers in
 * the .uninit/.sram sections (REU, menu signature, ...) survive it.
 *
 * Altered source version of the Kung Fu Flash 2 firmware.
 */

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
// Before print.h, which defines isdigit() as a macro: with mingw (Windows)
// <ctype.h> would otherwise be included after it and fail to compile
#include <ctype.h>
#undef isdigit     // print.h defines its own
#include "common.h"
#include "commands.h"
#include "file_types.h"
#include "memory.c"
#include "hle_hal.c"
#include "print.c"
#include "fatfs.c"
#include "filesystem.c"
#include "file_types.c"
#include "hle_cartridge.c"
#include "commands.c"
#include "disk_drive.h"
#include "menu.c"
#include "disk_drive.c"

/******************************************************************************
* Interface to kff2hle_lib.c
******************************************************************************/
u8 *kff2hle_fw_ram(void)
{
    return crt_ram_buf;
}

u8 *kff2hle_fw_buf(void)
{
    return dat_buf;
}

void kff2hle_fw_main(void)
{
    configure_system();
    log_print("\nKFF2 HLE started\n");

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

    utilities_init();               // HLE - utilities linked in (utilities.c)
    autoload_reu();

    if (!auto_boot() || no_autostart_prg())
    {
        c64_disable();
        c64_launcher_enable();
        menu_loop();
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

    // Nothing to do for the firmware: wait for the menu button or a reset
    menu_button_enable();
    while (true)
    {
        hle_wait(HLE_EVENTS, 0);
    }
}
