/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Mean Hamster Software
 *
 * Sort the display without modifying FAT entries or the cached CRT. The next
 * 128 names use the upper part of the menu data buffer. Its first 4 KiB remain
 * reserved for the live KFF launcher transport. Larger directories are scanned
 * again at each batch boundary, so there is no directory-size cutoff. Cursors
 * keep their full last name, making copied page/selection cursors independent.
 */
#define SD_SORT_BATCH 128
#define SD_SORT_OFFSET (4 * 1024)
#define SD_SORT_COLD __attribute__((section(".flash"), noinline))
_Static_assert(SD_SORT_BATCH * sizeof(FILINFO) <= sizeof(dat_buf) - SD_SORT_OFFSET,
               "SD sort buffer");
_Static_assert(DIR_NAME_LENGTH + MAX_ELEMENTS_PAGE * ELEMENT_LENGTH + 1 <= SD_SORT_OFFSET,
               "SD menu transport must not overlap sorting");

typedef struct
{
    FILINFO after;
    u32 start;
    u16 count;
    bool valid;
    bool complete;
} SD_SORT_CACHE;
__attribute__((section(".sram2.3"))) static SD_SORT_CACHE sd_sort_cache;
#define sd_sort_items ((FILINFO *)(dat_buf + SD_SORT_OFFSET))

static SD_SORT_COLD int sd_directory_compare(const FILINFO *a, const FILINFO *b)
{
    bool ad = (a->fattrib & AM_DIR) != 0, bd = (b->fattrib & AM_DIR) != 0;
    const unsigned char *an = (const unsigned char *)a->fname;
    const unsigned char *bn = (const unsigned char *)b->fname;
    if (ad != bd) return ad ? -1 : 1;
    while (true)
    {
        unsigned char ac = *an++, bc = *bn++;
        if (ac >= 'a' && ac <= 'z') ac -= 'a' - 'A';
        if (bc >= 'a' && bc <= 'z') bc -= 'a' - 'A';
        if (ac != bc) return ac < bc ? -1 : 1;
        if (!ac) return strcmp(a->fname, b->fname);
    }
}

static SD_SORT_COLD bool sd_directory_open(SD_DIRECTORY *dir, const char *pattern)
{
    memset(dir, 0, sizeof(*dir));
    sd_sort_cache.valid = false;
    return dir_open(&dir->root, pattern);
}

static SD_SORT_COLD bool sd_directory_fill(const SD_DIRECTORY *dir)
{
    DIR_t scan = dir->root;
    FILINFO info;
    u32 candidates = 0;
    sd_sort_cache.valid = false;
    sd_sort_cache.count = 0;
    sd_sort_cache.start = dir->index;
    sd_sort_cache.after = dir->after;
    while (true)
    {
        if (!dir_read(&scan, &info)) return false;
        if (!info.fname[0]) break;
        if (dir->after.fname[0] && sd_directory_compare(&info, &dir->after) <= 0) continue;
        candidates++;
        u16 lo = 0, hi = sd_sort_cache.count;
        while (lo < hi)
        {
            u16 mid = (lo + hi) / 2;
            if (sd_directory_compare(&info, &sd_sort_items[mid]) < 0) hi = mid;
            else lo = mid + 1;
        }
        if (lo == SD_SORT_BATCH) continue;
        if (sd_sort_cache.count < SD_SORT_BATCH) sd_sort_cache.count++;
        for (u16 at = sd_sort_cache.count - 1; at > lo; at--)
            sd_sort_items[at] = sd_sort_items[at - 1];
        sd_sort_items[lo] = info;
    }
    sd_sort_cache.complete = candidates <= SD_SORT_BATCH;
    sd_sort_cache.valid = true;
    return true;
}

static SD_SORT_COLD bool sd_directory_read(SD_DIRECTORY *dir, FILINFO *info)
{
    u32 offset = dir->index - sd_sort_cache.start;
    bool cached = sd_sort_cache.valid && offset <= sd_sort_cache.count;
    if (cached)
    {
        const FILINFO *before = offset ? &sd_sort_items[offset - 1] : &sd_sort_cache.after;
        cached = !strcmp(dir->after.fname, before->fname) &&
                 !((dir->after.fattrib ^ before->fattrib) & AM_DIR);
    }
    if (!cached || (offset == sd_sort_cache.count && !sd_sort_cache.complete))
    {
        if (!sd_directory_fill(dir)) return false;
        offset = 0;
    }
    if (offset == sd_sort_cache.count)
    {
        info->fname[0] = 0;
        return true;
    }
    *info = sd_sort_items[offset];
    dir->after = *info;
    dir->index++;
    return true;
}

static SD_SORT_COLD bool sd_directory_close(SD_DIRECTORY *dir)
{
    sd_sort_cache.valid = false;
    return dir_close(&dir->root);
}
