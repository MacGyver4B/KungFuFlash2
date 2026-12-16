/*
 * Utilities in the HLE build (included from utilities.c instead of the
 * loader). The ARM images cannot run on the host, so the utilities are built
 * for the host and linked in; a file in /utilities only tells which one is
 * available, like on the KFF2: "dirsort.arm" -> the utility named "dirsort".
 * The header (items, entries) comes from the host build, the file content is
 * not used.
 */
extern const UTIL_HEADER util_header_g64conv;
extern const UTIL_HEADER util_header_dirsort;
extern const UTIL_HEADER util_header_apitest;

static const UTIL_HEADER * const hle_utils[] =
{
    &util_header_g64conv,
    &util_header_dirsort,
    &util_header_apitest
};

// Host build for a file name: its name without ".r.arm"/".arm"
static const UTIL_HEADER * hle_util_of_file(const char *file_name)
{
    size_t len = strlen(file_name);
    len -= util_is_resident(file_name) ? 6 : 4;
    for (u32 i=0; i<sizeof(hle_utils)/sizeof(hle_utils[0]); i++)
    {
        const char *name = hle_utils[i]->name;
        if (strlen(name) == len && strncasecmp(name, file_name, len) == 0)
        {
            return hle_utils[i];
        }
    }

    wrn("%s: no host build of this utility", file_name);
    return NULL;
}

static bool util_read_header(const char *file_name, UTIL_HEADER *head)
{
    const UTIL_HEADER *util = hle_util_of_file(file_name);
    if (util)
    {
        *head = *util;      // without entry[], like the header in a file
    }
    return util != NULL;
}

static UTIL_HEADER * util_load(const char *file_name, u32 addr, u32 max)
{
    const UTIL_HEADER *util = hle_util_of_file(file_name);
    if (util)
    {
        util->init(&util_services);
        log("Utility %s v%u (host build)", util->name, util->util_version);
    }
    return (UTIL_HEADER *)util;
}
