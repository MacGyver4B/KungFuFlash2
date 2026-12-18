/*
 * D64 <-> G64 in the REU and RFDC capture <-> G64 (included from loader.c)
 *
 * The conversion itself is the utility g64conv.r.arm (utilities/g64conv/), loaded
 * into the SRD SRAM at start-up (utilities.c). Here are the calls into it and
 * what the firmware needs without it: name checks and loading an REU image by
 * name (a .REU or .G64 loads without the utility, a .D64 needs it).
 */

#include "rfdc_layout.h"

// Entry point of g64conv.r.arm, NULL if the utility (or this entry, in an
// older version) is missing
FLASH_CODE static void * g64conv(G64C_ENTRY entry)
{
    const UTIL_HEADER *util = util_find("g64conv");
    if (!util || util->entries <= entry)
    {
        wrn("Utility g64conv.r.arm missing (entry %u)", entry);
        return NULL;
    }
    return util->entry[entry];
}

static u8 d64_to_g64(FIL *file, u32 size)
{
    u8 (*f)(FIL *, u32) = g64conv(G64C_D64_TO_G64);
    return f ? f(file, size) : DISK_STATUS_UNSUPPORTED;
}

// Write the G64 in the REU as D64 to file. Returns a DISK_STATUS_*.
FLASH_CODE static u8 g64_to_d64(FIL *file)
{
    u8 (*f)(FIL *) = g64conv(G64C_G64_TO_D64);
    return f ? f(file) : DISK_STATUS_UNSUPPORTED;
}

// True if the G64 in the REU can be saved as D64 without losses
static bool g64_is_lossless(void)
{
    bool (*f)(void) = g64conv(G64C_IS_LOSSLESS);
    return f ? f() : false;
}

// Make the G64 in the REU write-ready for RFDC (no effect on other images)
FLASH_CODE static void g64_align(void)
{
    void (*f)(void) = g64conv(G64C_ALIGN);
    if (f)
    {
        f();
    }
}

// R-G: RFDC capture -> G64 at the start of the REU
static u8 rfdc_cap_to_g64(void)
{
    u8 (*f)(void) = g64conv(G64C_CAP_TO_G64);
    return f ? f() : DISK_STATUS_UNSUPPORTED;
}

// R-A: G64 at the start of the REU -> RFDC capture and info block
static u8 rfdc_g64_to_cap(void)
{
    u8 (*f)(void) = g64conv(G64C_G64_TO_CAP);
    return f ? f() : DISK_STATUS_UNSUPPORTED;
}

// R-N: disk name from the BAM of the G64 in the REU ("DISK" without utility)
static void rfdc_disk_name(char *out)
{
    void (*f)(char *) = g64conv(G64C_DISK_NAME);
    if (f)
    {
        f(out);
    }
    else
    {
        strcpy(out, "DISK");
    }
}

static bool is_d64_name(const char *name)
{
    size_t len = strlen(name);
    return len > 4 && name[len-4] == '.' &&
           (name[len-3] | 0x20) == 'd' && name[len-2] == '6' && name[len-1] == '4';
}

static bool is_d81_name(const char *name)
{
    size_t len = strlen(name);
    return len > 4 && name[len-4] == '.' &&
           (name[len-3] | 0x20) == 'd' && name[len-2] == '8' && name[len-1] == '1';
}

// Load an REU image by name: D64 is converted to G64 (needs g64conv.r.arm), a D81
// (RFDC1581) is loaded as it is to the start of the REU, everything else is loaded as it is.
// Returns a DISK_STATUS_*.
FLASH_CODE static u8 reu_load_named(const char *name)
{
    if (is_d81_name(name))
    {
        FIL file;
        if (!file_open(&file, name, FA_READ))
        {
            return DISK_STATUS_NOT_FOUND;
        }
        FSIZE_t size = f_size(&file);
        if (size != D81_SIZE && size != D81_SIZE_ERRORS)
        {
            file_close(&file);
            return DISK_STATUS_MISMATCH;
        }
        reu_load_file(&file);
        if (size == D81_SIZE)   // no error table: all sectors OK (1), not old REU content
        {
            memset(reu_mem() + D81_SIZE, 1, D81_SIZE_ERRORS - D81_SIZE);
        }
        return DISK_STATUS_OK;
    }

    if (is_d64_name(name) && !g64conv(G64C_D64_TO_G64))
    {
        return DISK_STATUS_UNSUPPORTED;
    }

    FIL file;
    if (!file_open(&file, name, FA_READ))
    {
        return DISK_STATUS_NOT_FOUND;
    }

    u8 status = DISK_STATUS_OK;
    if (is_d64_name(name))
    {
        status = d64_to_g64(&file, f_size(&file));
        reu_clear_updated();
    }
    else
    {
        reu_load_file(&file);
        g64_align();                // G64: write-ready for RFDC
    }
    return status;
}
