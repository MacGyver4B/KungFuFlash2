/* SPDX-License-Identifier: MIT
 * MHS read-only, bounded-memory alphabetical SD browser. */
typedef struct
{
    DIR_t root;
    FILINFO after;
    u32 index;
} SD_DIRECTORY;

static bool sd_directory_open(SD_DIRECTORY *dir, const char *pattern);
static bool sd_directory_read(SD_DIRECTORY *dir, FILINFO *info);
static bool sd_directory_close(SD_DIRECTORY *dir);
