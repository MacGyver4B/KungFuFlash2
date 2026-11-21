/*
 * Copyright (c) 2026 Holger Gryska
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

#define EEPROM_FILE_EXTENSION    "eep"
#define SRAM_FILE_EXTENSION      "ram"

// Save file stays open for as long as the cartridge is running
static FIL  eeprom_save_file;
static bool eeprom_save_open;

// Written by the bus handler, read by the main loop
__attribute__((__section__(".uninit")))
static volatile bool sram_save_req, eeprom_save_req;  // true for save request
static volatile bool eeprom_save_held;  // true if C64 is stopped via DMA

__attribute__((__section__(".uninit")))
static u32 sram_size, eeprom_size;

// Combined 128kB buffer for CRT RAM
static inline u8* ram_buf_ptr(u32 i)
{
    return (i < sizeof(crt_ram_buf) ? &crt_ram_buf[i] : &dat_buf[i - sizeof(crt_ram_buf)]);
}
#define ram_buf(i) (*ram_buf_ptr(i))

/******************************************************************************
 * EEPROM file handling
 ******************************************************************************/
static void crt_mem_init(void)
{
    sram_save_req    = false;
    sram_size        = 0;
    eeprom_save_open = false;
    eeprom_save_req  = false;
    eeprom_save_held = false;
    eeprom_size      = 0;
    
    memset(crt_ram_buf, 0x00, sizeof(crt_ram_buf));
    memset(dat_buf,     0x00, sizeof(dat_buf));
    memset(crt_eep_buf, 0xff, sizeof(crt_eep_buf));
}

static void crt_mem_open(const char *file_name)
{
    strcpy(scratch_buf, file_name);
    strcpy(scratch_buf + strlen(file_name) - 3, SRAM_FILE_EXTENSION);
    
    file_open(&eeprom_save_file, scratch_buf, FA_READ);

    u32 len = file_read(&eeprom_save_file, crt_ram_buf, sizeof(crt_ram_buf));
    if (len == sizeof(crt_ram_buf))
    {
        len += file_read(&eeprom_save_file, dat_buf, sizeof(dat_buf));
    }
    file_close(&eeprom_save_file);
    
    if (len) { sram_size = len; }

    strcpy(scratch_buf + strlen(file_name) - 3, EEPROM_FILE_EXTENSION);
    if (file_open(&eeprom_save_file, scratch_buf, FA_READ|FA_WRITE|FA_OPEN_ALWAYS))
    {
        eeprom_save_open = true;
    }

    len = file_read(&eeprom_save_file, crt_eep_buf, sizeof(crt_eep_buf));
    if (len) { eeprom_size = len; }
}

// EEPROM has been changed. Main loop saves file while the c64 runs in case of
// fast DMA SD access. Otherwise C64 is stopped until file is written.
FORCE_INLINE void eeprom_changed(void)
{
    if (!eeprom_save_req)
    {
        eeprom_save_req = true;
        if (!disk_write_in_background())
        {
            eeprom_save_held = true;
            c64_hold_for_sd();
        }
    }
}

// SRAM has been changed. File saved after pressing menu button
FORCE_INLINE void sram_changed(void)
{
    sram_save_req = true;
}

// Copy RAM buffer to crt_buf to free up dat_buf for KFF
static void crt_sram_copy(void)
{
        if (power_on_reset) { sram_save_req = false; }

        if (sram_save_req)
        {
            memcpy(crt_buf, crt_ram_buf, sizeof(crt_ram_buf));
            memcpy(crt_buf + sizeof(crt_ram_buf), dat_buf, sizeof(dat_buf));
        }        
}

static bool sram_write_file(FIL *file)
{
    u32 len = file_write(file, crt_buf, sram_size);
    return len == sram_size;
}

/******************************************************************************
 * EEPROM service routine for main loop. Does nothing until EEPROM write
 ******************************************************************************/
FORCE_INLINE void eeprom_service(void)
{
    if (!eeprom_save_req || (eeprom_save_held && !c64_held_for_sd()))
    {
        return;
    }

    // EEPROM changes during file writing will require another save
    eeprom_save_req = false;
    COMPILER_BARRIER();

    if (eeprom_save_open)
    {
        if (!file_seek(&eeprom_save_file, 0) ||
            file_write(&eeprom_save_file, crt_eep_buf, eeprom_size) != eeprom_size ||
            !file_sync(&eeprom_save_file))
        {
            err("Failed to write the EEPROM save file");
            eeprom_save_open = false;
        }
    }

    if (eeprom_save_held)
    {
        eeprom_save_held = false;
        c64_release_after_sd();
    }
}