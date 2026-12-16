/*
 * D64 <-> G64 in the REU (included from loader.c)
 *
 * The conversion itself is the utility g64conv.r.arm (utilities/g64conv/), loaded
 * into the SRD SRAM at start-up (utilities.c). Here are the calls into it and
 * what the firmware needs without it: name checks and loading an REU image by
 * name (a .REU or .G64 loads without the utility, a .D64 needs it).
 */

// Entry point of g64conv.r.arm, NULL if the utility (or this entry, in an
// older version) is missing
static void * g64conv(G64C_ENTRY entry)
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
static u8 g64_to_d64(FIL *file)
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

static bool is_d64_name(const char *name)
{
    size_t len = strlen(name);
    return len > 4 && name[len-4] == '.' &&
           (name[len-3] | 0x20) == 'd' && name[len-2] == '6' && name[len-1] == '4';
}

// Load an REU image by name: D64 is converted to G64 (needs g64conv.r.arm),
// everything else is loaded as it is. Returns a DISK_STATUS_*.
static u8 reu_load_named(const char *name)
{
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
    }
    return status;
}
