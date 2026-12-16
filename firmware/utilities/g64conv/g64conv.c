/*
 * g64conv.r.arm - D64 <-> G64 in the REU, RFDC capture <-> G64
 * (utility in the SRD SRAM, see utility_api.h)
 *
 * R-L:NAME.D64 builds a G64 image at the start of the REU, the way the
 * 1541 DOS formats a disk: per sector sync, header, gap, sync, data block,
 * gap; track length by speed zone (7692/7142/6666/6250 bytes at 300 rpm),
 * ID from the BAM. 35 or 40 tracks depending on the size of the D64.
 * An error table in the D64 is reproduced (20, 21, 22, 23, 27, 29).
 *
 * R-S:NAME.D64 writes the G64 in the REU as D64, but only if this is
 * lossless: every sector found once with valid header, ID and checksums.
 * Tracks 36-40 count if they hold data (40 track D64). Otherwise the
 * command fails (status 75) and no file is written.
 *
 * Layout of the G64 (docufolder pet-iec-bridge/k3-kopierer/ENTWURF-v9.md):
 * 84 half tracks, maximum track size 7928, track n at a fixed slot of
 * 2 + 7928 bytes from $2AC, speed zone values instead of offsets.
 */

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include "common.h"
#include "ff.h"
#include "utility_api.h"
#ifndef KFF2HLE
#include "runtime.c"                 // memcpy & co. (no C library in the image)
#endif

typedef enum
{
    DISK_STATUS_OK          = 00,       // values as in disk_drive.h
    DISK_STATUS_WRITE_ERROR = 25,
    DISK_STATUS_NOT_FOUND   = 62,
    DISK_STATUS_MISMATCH    = 64,
    DISK_STATUS_NOT_READY   = 74,
    DISK_STATUS_NOT_LOSSLESS = 75
} DISK_STATUS;

#define REU_SIZE        (1024 * 1024)

// Firmware services (utility_api.h)
static const UTIL_SERVICES *svc;
#define reu_mem()               svc->reu_mem()
#define reu_clear_updated()     svc->reu_clear_updated()
#define reu_g64_length()        svc->reu_g64_length()
#define file_open(f, n, m)      svc->file_open(f, n, m)
#define file_read(f, b, n)      svc->file_read(f, b, n)
#define file_write(f, b, n)     svc->file_write(f, b, n)
#define file_close(f)           svc->file_close(f)

static u32 reu_get_u32(const u8 *reu, u32 offset)
{
    return reu[offset] | (reu[offset+1] << 8) |
           (reu[offset+2] << 16) | (reu[offset+3] << 24);
}


#define G64_TRACKS      84
#define G64_MAX_SIZE    7928
#define G64_DATA        (0x0c + G64_TRACKS * 8)
#define G64_SLOT        (2 + G64_MAX_SIZE)

#define D64_SECTORS_35  683
#define D64_SECTORS_40  768
#define D64_TEMP        (512 * 1024)    // D64 in the upper half of the REU

static const u8 gcr_enc[16] =
{
    0x0a, 0x0b, 0x12, 0x13, 0x0e, 0x0f, 0x16, 0x17,
    0x09, 0x19, 0x1a, 0x1b, 0x0d, 0x1d, 0x1e, 0x15
};

static u8 d64_sectors(u8 track)
{
    return track <= 17 ? 21 : track <= 24 ? 19 : track <= 30 ? 18 : 17;
}

static u8 d64_zone(u8 track)
{
    return track <= 17 ? 3 : track <= 24 ? 2 : track <= 30 ? 1 : 0;
}

static u16 d64_track_size(u8 track)
{
    static const u16 size[4] = {6250, 6666, 7142, 7692};
    return size[d64_zone(track)];
}

static u32 d64_offset(u8 track, u8 sector)
{
    u32 offset = 0;
    for (u8 t=1; t<track; t++)
    {
        offset += d64_sectors(t);
    }
    return (offset + sector) * 256;
}

static u32 d64_index(u8 track, u8 sector)
{
    return d64_offset(track, sector) / 256;
}

/* --- encoding -------------------------------------------------------- */

typedef struct
{
    u8 *out;
    u16 pos;
} G64_TRACK;

static void g64_put(G64_TRACK *t, u8 value, u16 count)
{
    while (count--)
    {
        t->out[t->pos++] = value;
    }
}

// 4 bytes -> 5 GCR bytes
static void g64_gcr4(G64_TRACK *t, const u8 *in)
{
    u8 n[8];
    for (u8 i=0; i<4; i++)
    {
        n[i*2] = gcr_enc[in[i] >> 4];
        n[i*2+1] = gcr_enc[in[i] & 0x0f];
    }

    u64 bits = 0;
    for (u8 i=0; i<8; i++)
    {
        bits = (bits << 5) | n[i];
    }
    for (int i=4; i>=0; i--)
    {
        t->out[t->pos++] = (u8)(bits >> (i * 8));
    }
}

static void g64_gcr(G64_TRACK *t, const u8 *in, u16 len)
{
    for (u16 i=0; i<len; i+=4)
    {
        g64_gcr4(t, in + i);
    }
}

static void g64_sector(G64_TRACK *t, u8 track, u8 sector, const u8 *data,
                       u8 id1, u8 id2, u8 error, u8 gap)
{
    u8 buf[260];

    // D64 error codes: 2 = 20, 3 = 21, 4 = 22, 5 = 23, 9 = 27, 11 = 29
    u8 sync = error == 3 ? 0x55 : 0xff;
    if (error == 11)
    {
        id1 ^= 0xff;
        id2 ^= 0xff;
    }

    buf[0] = 0x08;
    buf[1] = sector ^ track ^ id2 ^ id1;
    buf[2] = sector;
    buf[3] = track;
    buf[4] = id2;
    buf[5] = id1;
    buf[6] = 0x0f;
    buf[7] = 0x0f;
    if (error == 9)
    {
        buf[1] ^= 0xff;
    }

    if (error == 2)     // Header not found
    {
        g64_put(t, 0x55, 5 + 10);
    }
    else
    {
        g64_put(t, sync, 5);
        g64_gcr(t, buf, 8);
    }
    g64_put(t, 0x55, 9);

    buf[0] = error == 4 ? 0x00 : 0x07;
    u8 chk = 0;
    for (u16 i=0; i<256; i++)
    {
        buf[i+1] = data[i];
        chk ^= data[i];
    }
    buf[257] = error == 5 ? chk ^ 0xff : chk;
    buf[258] = 0;
    buf[259] = 0;

    g64_put(t, sync, 5);
    g64_gcr(t, buf, 260);
    g64_put(t, 0x55, gap);
}

static void g64_put_u32(u8 *p, u32 value)
{
    p[0] = value;
    p[1] = value >> 8;
    p[2] = value >> 16;
    p[3] = value >> 24;
}

// Build a G64 from a D64 file of size bytes. Returns a DISK_STATUS_*.
static u8 d64_to_g64(FIL *file, u32 size)
{
    u8 tracks;
    bool errors;
    switch (size)
    {
        case D64_SECTORS_35 * 256:          tracks = 35; errors = false; break;
        case D64_SECTORS_35 * 257:          tracks = 35; errors = true;  break;
        case D64_SECTORS_40 * 256:          tracks = 40; errors = false; break;
        case D64_SECTORS_40 * 257:          tracks = 40; errors = true;  break;
        default:
            file_close(file);
            return DISK_STATUS_MISMATCH;
    }

    u8 *reu = reu_mem();
    if (!reu)
    {
        file_close(file);
        return DISK_STATUS_NOT_READY;
    }

    u8 *d64 = reu + D64_TEMP;
    u32 len = file_read(file, d64, size);
    file_close(file);
    if (len != size)
    {
        return DISK_STATUS_NOT_FOUND;
    }

    u32 sectors = tracks == 35 ? D64_SECTORS_35 : D64_SECTORS_40;
    const u8 *err = errors ? d64 + sectors * 256 : NULL;
    const u8 *bam = d64 + d64_offset(18, 0);
    u8 id1 = bam[0xa2], id2 = bam[0xa3];

    memset(reu, 0, D64_TEMP);
    memcpy(reu, "GCR-1541", 8);
    reu[8] = 0;
    reu[9] = G64_TRACKS;
    reu[10] = G64_MAX_SIZE & 0xff;
    reu[11] = G64_MAX_SIZE >> 8;

    for (u8 track=1; track<=tracks; track++)
    {
        u32 slot = G64_DATA + (track - 1) * G64_SLOT;
        u8 nsec = d64_sectors(track);
        u16 tsize = d64_track_size(track);
        u16 gap = (tsize - nsec * 354) / nsec;      // 354 = sector without gap

        G64_TRACK t = {.out = reu + slot + 2, .pos = 0};
        for (u8 s=0; s<nsec; s++)
        {
            u32 index = d64_index(track, s);
            g64_sector(&t, track, s, d64 + index * 256, id1, id2,
                       err ? err[index] : 1, gap);
        }
        g64_put(&t, 0x55, tsize - t.pos);           // Rest of the track

        reu[slot] = tsize & 0xff;
        reu[slot + 1] = tsize >> 8;
        g64_put_u32(reu + 0x0c + (track - 1) * 2 * 4, slot);
        g64_put_u32(reu + 0x0c + G64_TRACKS * 4 + (track - 1) * 2 * 4,
                    d64_zone(track));
    }

    memset(d64, 0, size);       // No D64 left in the upper half
    return DISK_STATUS_OK;
}

/* --- decoding -------------------------------------------------------- */

static const u8 *g64_dec_data;
static u32 g64_dec_bits;            // Bits per revolution

static inline u8 g64_bit(u32 pos)
{
    pos %= g64_dec_bits;
    return (g64_dec_data[pos >> 3] >> (7 - (pos & 7))) & 1;
}

static s8 gcr_dec(u8 value)
{
    for (u8 i=0; i<16; i++)
    {
        if (gcr_enc[i] == value)
        {
            return i;
        }
    }
    return -1;
}

// Decode len bytes from bit position pos. False on an invalid GCR code.
static bool g64_decode(u32 pos, u8 *out, u16 len)
{
    for (u16 i=0; i<len; i++)
    {
        u8 n[2];
        for (u8 h=0; h<2; h++)
        {
            u8 v = 0;
            for (u8 b=0; b<5; b++)
            {
                v = (v << 1) | g64_bit(pos++);
            }
            s8 d = gcr_dec(v);
            if (d < 0)
            {
                return false;
            }
            n[h] = d;
        }
        out[i] = (n[0] << 4) | n[1];
    }
    return true;
}

// Next end of a sync (10 or more 1 bits) after bit pos, within limit bits.
// Returns the bit after the sync or -1.
static s32 g64_next_sync(u32 pos, u32 limit)
{
    u32 ones = 0;
    for (u32 i=0; i<limit; i++)
    {
        if (g64_bit(pos + i))
        {
            ones++;
        }
        else
        {
            if (ones >= 10)
            {
                return (pos + i) % g64_dec_bits;
            }
            ones = 0;
        }
    }
    return -1;
}

static const u8 * g64_track(const u8 *reu, u8 halftrack, u16 *len)
{
    u32 offset = reu_get_u32(reu, 0x0c + halftrack * 4);
    if (!offset || offset + 2 > D64_TEMP)
    {
        *len = 0;
        return NULL;
    }
    *len = reu[offset] | (reu[offset + 1] << 8);
    if (!*len || offset + 2 + *len > D64_TEMP)
    {
        *len = 0;
        return NULL;
    }
    return reu + offset + 2;
}

// Decode a track into the D64 at d64. True if all sectors are there, once,
// with valid header, ID and checksums.
static bool g64_track_to_d64(const u8 *reu, u8 track, u8 id1, u8 id2,
                             u8 *d64, bool *empty)
{
    u16 len;
    g64_dec_data = g64_track(reu, (track - 1) * 2, &len);
    *empty = true;
    if (!g64_dec_data)
    {
        return false;
    }
    g64_dec_bits = len * 8;

    u8 nsec = d64_sectors(track);
    u32 found = 0;
    s32 pos = g64_next_sync(0, g64_dec_bits);
    if (pos < 0)
    {
        return false;       // No sync at all: empty track
    }
    *empty = false;

    // Two revolutions from the first sync - a sector over the end of the
    // track is decoded as well
    u32 start = pos, done = 0;
    while (done < g64_dec_bits)
    {
        u8 hdr[8];
        if (g64_decode(pos, hdr, 8) && hdr[0] == 0x08 && hdr[3] == track &&
            hdr[2] < nsec && (hdr[1] ^ hdr[2] ^ hdr[3] ^ hdr[4] ^ hdr[5]) == 0)
        {
            if (hdr[4] != id2 || hdr[5] != id1)
            {
                return false;       // ID mismatch: not lossless
            }

            s32 dpos = g64_next_sync(pos + 80, 100 * 8);
            u8 data[260];
            if (dpos < 0 || !g64_decode(dpos, data, 260) || data[0] != 0x07)
            {
                return false;
            }
            u8 chk = 0;
            for (u16 i=1; i<=256; i++)
            {
                chk ^= data[i];
            }
            if (chk != data[257])
            {
                return false;
            }

            u32 bit = 1 << hdr[2];
            if (!(found & bit))
            {
                found |= bit;
                memcpy(d64 + d64_offset(track, hdr[2]), data + 1, 256);
            }
        }

        s32 next = g64_next_sync(pos, g64_dec_bits);
        if (next < 0)
        {
            break;
        }
        done += (next - pos + g64_dec_bits) % g64_dec_bits;
        if (next == (s32)start)
        {
            break;
        }
        pos = next;
    }

    return found == (1u << nsec) - 1;
}

static bool g64_track_has_sync(const u8 *reu, u8 halftrack)
{
    u16 len;
    g64_dec_data = g64_track(reu, halftrack, &len);
    if (!g64_dec_data)
    {
        return false;
    }
    g64_dec_bits = len * 8;
    return g64_next_sync(0, g64_dec_bits) >= 0;
}

// Decode the G64 in the REU into a D64 in the upper half of the REU
// (D64_TEMP). Returns a DISK_STATUS_*; *size is the D64 size on success.
static u8 g64_decode_d64(u32 *size)
{
    u8 *reu = reu_mem();
    u32 g64_len = reu_g64_length();
    if (!reu || !g64_len || g64_len > D64_TEMP)
    {
        return DISK_STATUS_NOT_LOSSLESS;
    }

    // Half tracks and tracks beyond 40 must be empty
    for (u8 ht=0; ht<reu[9] && ht<G64_TRACKS; ht++)
    {
        if ((ht & 1 || ht >= 80) && g64_track_has_sync(reu, ht))
        {
            return DISK_STATUS_NOT_LOSSLESS;
        }
    }

    // ID from the BAM (track 18 sector 0) - decode track 18 first with
    // the ID of its own first header
    u8 *d64 = reu + D64_TEMP;
    memset(d64, 0, D64_SECTORS_40 * 256);

    u16 len;
    g64_dec_data = g64_track(reu, 34, &len);
    if (!g64_dec_data)
    {
        return DISK_STATUS_NOT_LOSSLESS;
    }
    g64_dec_bits = len * 8;
    s32 pos = g64_next_sync(0, g64_dec_bits);
    u8 hdr[8];
    u8 id1 = 0, id2 = 0;
    for (u8 i=0; pos >= 0 && i<50; i++)
    {
        if (g64_decode(pos, hdr, 8) && hdr[0] == 0x08)
        {
            id2 = hdr[4];
            id1 = hdr[5];
            break;
        }
        pos = g64_next_sync(pos, g64_dec_bits);
    }

    u8 tracks = 35;
    u8 status = DISK_STATUS_OK;
    for (u8 track=1; track<=40; track++)
    {
        bool empty;
        bool ok = g64_track_to_d64(reu, track, id1, id2, d64, &empty);
        if (track <= 35)
        {
            if (!ok)
            {
                status = DISK_STATUS_NOT_LOSSLESS;
                break;
            }
        }
        else if (!empty)
        {
            if (!ok)
            {
                status = DISK_STATUS_NOT_LOSSLESS;
                break;
            }
            tracks = 40;
        }
    }

    if (status == DISK_STATUS_OK)
    {
        // 36-40: all or nothing
        for (u8 track=36; tracks == 40 && track<=40; track++)
        {
            bool empty;
            if (!g64_track_to_d64(reu, track, id1, id2, d64, &empty))
            {
                status = DISK_STATUS_NOT_LOSSLESS;
            }
        }
    }

    *size = (tracks == 35 ? D64_SECTORS_35 : D64_SECTORS_40) * 256;
    return status;      // D64 left in D64_TEMP - the caller clears it
}

// Write the G64 in the REU as D64 to file. Returns a DISK_STATUS_*.
static u8 g64_to_d64(FIL *file)
{
    u32 size;
    u8 status = g64_decode_d64(&size);
    if (status == DISK_STATUS_OK &&
        file_write(file, reu_mem() + D64_TEMP, size) != size)
    {
        status = DISK_STATUS_WRITE_ERROR;
    }
    memset(reu_mem() + D64_TEMP, 0, D64_SECTORS_40 * 256);
    return status;
}

// True if the G64 in the REU can be saved as D64 without losses
static bool g64_is_lossless(void)
{
    u32 size;
    bool ok = reu_g64_length() && g64_decode_d64(&size) == DISK_STATUS_OK;
    if (reu_mem())
    {
        memset(reu_mem() + D64_TEMP, 0, D64_SECTORS_40 * 256);
    }
    return ok;
}

/* --- write-ready G64 ------------------------------------------------- */

/*
 * RFDC writes a G64 sector by sector and expects every byte after a sync
 * to start on a byte boundary, as the 1541 reads it (the byte counter
 * restarts when the sync ends). G64 files from nibblers or other tools
 * are often not aligned like this. g64_align() rebuilds every track:
 * the stream starts with a sync, each sync is extended by 0-7 one bits
 * so that the data after it starts on a byte boundary, and the track ends
 * on a byte boundary (pad bits are ones and join the first sync).
 * The aligned image is written with fixed slots of 2 + 7928 bytes per
 * track in the order of the half tracks; tracks without a sync are copied
 * as they are. Images larger than half the REU are left unchanged.
 */

typedef struct
{
    u8 *out;
    u32 bit;
    u32 max_bits;
} G64_BITS;

static bool g64_put_bit(G64_BITS *b, u8 bit)
{
    if (b->bit >= b->max_bits)
    {
        return false;
    }
    u8 mask = 0x80 >> (b->bit & 7);
    if (bit)
    {
        b->out[b->bit >> 3] |= mask;
    }
    else
    {
        b->out[b->bit >> 3] &= ~mask;
    }
    b->bit++;
    return true;
}

// Align one track from src (len bytes) to dest (at most G64_MAX_SIZE).
// Returns the new length or 0 if the track has no sync or does not fit.
static u16 g64_align_track(const u8 *src, u16 len, u8 *dest)
{
    g64_dec_data = src;
    g64_dec_bits = len * 8;

    // Start of the first sync: end of a sync, then back over its ones
    s32 end = g64_next_sync(0, g64_dec_bits);
    if (end < 0)
    {
        return 0;
    }
    u32 start = end;
    while (g64_bit(start - 1 + g64_dec_bits))
    {
        start = (start - 1 + g64_dec_bits) % g64_dec_bits;
        if (start == (u32)end)
        {
            return 0;       // All ones
        }
    }

    G64_BITS b = {.out = dest, .bit = 0, .max_bits = G64_MAX_SIZE * 8};
    u32 ones = 0;
    for (u32 i=0; i<g64_dec_bits; i++)
    {
        u8 bit = g64_bit(start + i);
        if (bit)
        {
            ones++;
            if (!g64_put_bit(&b, 1))
            {
                return 0;
            }
            continue;
        }
        if (ones >= 10)
        {
            // End of a sync: pad with ones up to a byte boundary
            while (b.bit & 7)
            {
                if (!g64_put_bit(&b, 1))
                {
                    return 0;
                }
            }
        }
        ones = 0;
        if (!g64_put_bit(&b, 0))
        {
            return 0;
        }
    }
    while (b.bit & 7)           // Pad bits join the first sync
    {
        if (!g64_put_bit(&b, 1))
        {
            return 0;
        }
    }
    return b.bit / 8;
}

static void g64_align(void)
{
    u8 *reu = reu_mem();
    u32 len = reu_g64_length();
    if (!reu || !len || len > D64_TEMP)
    {
        return;
    }

    u8 *src = reu + D64_TEMP;           // Copy of the original image
    memcpy(src, reu, len);

    u8 tracks = src[9] < G64_TRACKS ? src[9] : G64_TRACKS;
    memset(reu, 0, D64_TEMP);
    memcpy(reu, src, 0x0c);
    reu[9] = G64_TRACKS;
    reu[10] = G64_MAX_SIZE & 0xff;
    reu[11] = G64_MAX_SIZE >> 8;

    u32 slot = G64_DATA;
    for (u8 ht=0; ht<tracks; ht++)
    {
        // Speed zone table: zone values kept, per-byte speed data (offset)
        // replaced by the zone of the track
        u32 speed = reu_get_u32(src, 0x0c + src[9] * 4 + ht * 4);
        g64_put_u32(reu + 0x0c + G64_TRACKS * 4 + ht * 4,
                    speed <= 3 ? speed : d64_zone(ht / 2 + 1));

        u16 tlen;
        const u8 *t = g64_track(src, ht, &tlen);
        if (!t)
        {
            continue;
        }
        if (slot + G64_SLOT > D64_TEMP)
        {
            break;
        }

        u16 new_len = tlen <= G64_MAX_SIZE ? g64_align_track(t, tlen, reu + slot + 2) : 0;
        if (!new_len)
        {
            // No sync or too long: copy unchanged (cut to the slot)
            new_len = tlen <= G64_MAX_SIZE ? tlen : G64_MAX_SIZE;
            memcpy(reu + slot + 2, t, new_len);
        }
        reu[slot] = new_len & 0xff;
        reu[slot + 1] = new_len >> 8;
        g64_put_u32(reu + 0x0c + ht * 4, slot);
        slot += G64_SLOT;
    }
    memset(src, 0, len);
}

/* --- RFDC capture <-> G64 (R-G, R-A) ---------------------------------
 *
 * RFDC (REU Fast Disk Copy) keeps what it reads as a "capture": per track
 * at RFDC_CAP + track * $2000, S pairs of header (10 GCR bytes) and data
 * block (325 GCR bytes), in three phase sections with the bases 0, S*113
 * and S*224; phase p holds the bytes p, p+3, ... of every block (header
 * 4/3/3, data 109/108/108). The info block at RFDC_INFO holds "RFDC", a
 * version (2), ID1, ID2, the number of tracks (35 or 40) and used[0..40]
 * (1 = track is in the capture). Tracks 36-40 (40 track images, e.g.
 * TransWarp) lie up to $B1FFF.
 *
 * R-G builds the G64 at the start of the REU from the capture (tracks with
 * used[] set), like the 1541 DOS lays out a track: sync, header, gap 9,
 * sync, data block, gap by zone, rest $55 up to the zone's track length.
 * R-A does the reverse for a (write-ready) G64: blocks after real syncs
 * (at least 10 one bits), S pairs from the first header, a missing data
 * block stays $55. Sets used[] and the ID from the first header of 18.
 */

#include "rfdc_layout.h"

static const u8 rfdc_gap[4] = {13, 16, 21, 12};     // by d64_zone()

static u32 rfdc_cap_offset(u8 track, u8 nh, u8 nd, u8 phase)
{
    u32 base = RFDC_CAP + track * 0x2000;
    u8 s = d64_sectors(track);
    if (phase == 0)
    {
        return base + nh * 4 + nd * 109;
    }
    return base + (phase == 1 ? s * 113 : s * 224) + nh * 3 + nd * 108;
}

// Block nh/nd (header if hdr) of the capture -> out, or out -> capture
static void rfdc_block(u8 *reu, u8 track, u8 nh, u8 nd, bool hdr,
                       u8 *buf, bool to_cap)
{
    u16 len = hdr ? RFDC_HDR : RFDC_DATA;
    u32 p[3];
    for (u8 i=0; i<3; i++)
    {
        p[i] = rfdc_cap_offset(track, nh, nd, i);
    }
    for (u16 j=0; j<len; j++)
    {
        u32 addr = p[j % 3] + j / 3;
        if (to_cap)
        {
            reu[addr] = buf[j];
        }
        else
        {
            buf[j] = reu[addr];
        }
    }
}

static bool rfdc_info_valid(const u8 *reu)
{
    return memcmp(reu + RFDC_INFO, "RFDC", 4) == 0 && reu[RFDC_INFO + 4] == 2;
}

// R-G: capture -> G64 at the start of the REU
static u8 rfdc_cap_to_g64(void)
{
    u8 *reu = reu_mem();
    if (!rfdc_info_valid(reu))
    {
        return DISK_STATUS_NOT_FOUND;
    }
    const u8 *used = reu + RFDC_INFO + RFDC_INFO_USED;

    memset(reu, 0, G64_DATA);
    memcpy(reu, "GCR-1541", 8);
    reu[8] = 0;
    reu[9] = G64_TRACKS;
    reu[10] = G64_MAX_SIZE & 0xff;
    reu[11] = G64_MAX_SIZE >> 8;

    static u8 blk[RFDC_DATA];
    for (u8 track=1; track<=40; track++)
    {
        if (!used[track])
        {
            continue;
        }
        u8 s = d64_sectors(track);
        u16 size = d64_track_size(track);
        u32 slot = G64_DATA + (track - 1) * G64_SLOT;
        G64_TRACK t = {reu + slot + 2, 0};

        // Blocks alternate; the type of the first comes from its first byte
        bool hdr = reu[rfdc_cap_offset(track, 0, 0, 0)] == 0x52;
        u8 nh = 0, nd = 0;
        for (u8 k=0; k<2*s; k++)
        {
            g64_put(&t, 0xff, 5);
            rfdc_block(reu, track, nh, nd, hdr, blk, false);
            for (u16 j=0; j<(hdr ? RFDC_HDR : RFDC_DATA); j++)
            {
                t.out[t.pos++] = blk[j];
            }
            if (hdr)
            {
                g64_put(&t, 0x55, 9);
                nh++;
            }
            else
            {
                g64_put(&t, 0x55, rfdc_gap[d64_zone(track)]);
                nd++;
            }
            hdr = !hdr;
        }
        if (t.pos < size)
        {
            g64_put(&t, 0x55, size - t.pos);
        }
        reu[slot] = size & 0xff;
        reu[slot + 1] = size >> 8;

        u8 half = (track - 1) * 2;
        g64_put_u32(reu + 0x0c + half * 4, slot);
        g64_put_u32(reu + 0x0c + G64_TRACKS * 4 + half * 4, d64_zone(track));
    }
    return DISK_STATUS_OK;
}

// R-A: G64 at the start of the REU -> capture and info block
static u8 rfdc_g64_to_cap(void)
{
    u8 *reu = reu_mem();
    if (memcmp(reu, "GCR-1541", 8) != 0)
    {
        return DISK_STATUS_NOT_FOUND;
    }

    static u8 info[RFDC_INFO_SIZE];
    memset(info, 0, sizeof(info));
    memcpy(info, "RFDC", 4);
    info[4] = 2;
    u8 *used = info + RFDC_INFO_USED;

    static u16 bpos[64];
    static u8 btype[64];
    static u8 buf[RFDC_DATA];
    for (u8 track=1; track<=40; track++)
    {
        u16 len;
        const u8 *data = g64_track(reu, (track - 1) * 2, &len);
        if (!data || !len)
        {
            continue;
        }

        // Blocks: first byte after a sync ($FF after a byte ending in 11)
        u8 n = 0;
        bool sync = false;
        u8 prev = data[len - 1];
        for (u16 i=0; i<len && n<64; i++)
        {
            u8 b = data[i];
            if (b == 0xff)
            {
                if (!sync && (prev & 3) == 3)
                {
                    sync = true;
                }
            }
            else if (sync)
            {
                sync = false;
                bpos[n] = i;
                btype[n] = b == 0x52 ? 0 : b == 0x55 ? 1 : 2;
                n++;
            }
            prev = b;
        }

        u8 s = d64_sectors(track);
        memset(reu + RFDC_CAP + track * 0x2000, 0x55, s * 335);

        u8 bi;
        for (bi=0; bi<n && btype[bi] != 0; bi++);
        if (bi == n)
        {
            continue;               // no header - capture stays $55
        }
        used[track] = 1;

        for (u8 nh=0; nh<s; nh++)
        {
            for (u16 j=0; j<RFDC_HDR; j++)
            {
                buf[j] = data[(bpos[bi] + j) % len];
            }
            rfdc_block(reu, track, nh, nh, true, buf, true);
            if (track == 18 && nh == 0)
            {
                // Header GCR: 08 chk sec trk id2 id1 - nibbles 8..11
                u8 nib[12];
                u32 bits = 0;
                u8 nbits = 0, k = 0;
                for (u8 j=0; j<RFDC_HDR && k<12; j++)
                {
                    bits = (bits << 8) | buf[j];
                    nbits += 8;
                    while (nbits >= 5 && k < 12)
                    {
                        s8 v = gcr_dec((bits >> (nbits - 5)) & 0x1f);
                        nib[k++] = v < 0 ? 0 : v;
                        nbits -= 5;
                    }
                }
                info[6] = (nib[8] << 4) | nib[9];   // ID2
                info[5] = (nib[10] << 4) | nib[11]; // ID1
            }
            bi = (bi + 1) % n;
            if (btype[bi] == 1)
            {
                for (u16 j=0; j<RFDC_DATA; j++)
                {
                    buf[j] = data[(bpos[bi] + j) % len];
                }
                rfdc_block(reu, track, nh + 1, nh, false, buf, true);  // header nh is before it
                bi = (bi + 1) % n;
            }
            for (u8 m=0; m<2 && btype[bi] != 0; m++)
            {
                bi = (bi + 1) % n;
            }
        }
    }

    info[7] = 35;
    for (u8 track=36; track<=40; track++)
    {
        if (used[track])
        {
            info[7] = 40;
        }
    }
    memcpy(reu + RFDC_INFO, info, sizeof(info));
    return DISK_STATUS_OK;
}

// R-N: disk name from the BAM (track 18, sector 0) of the G64 in the REU,
// only the readable part usable as a file name: letters, digits and - + . _
// (shifted letters count as letters), space runs become one '_', no '_' or
// '.' at either end. "DISK" if nothing is left or there is no BAM.
static void rfdc_disk_name(char *out)
{
    strcpy(out, "DISK");
    u8 *reu = reu_mem();
    u16 len;
    g64_dec_data = reu ? g64_track(reu, 34, &len) : NULL;
    if (!g64_dec_data)
    {
        return;
    }
    g64_dec_bits = len * 8;

    s32 pos = g64_next_sync(0, g64_dec_bits);
    for (u32 done = 0; pos >= 0 && done < g64_dec_bits; )
    {
        u8 hdr[8];
        if (g64_decode(pos, hdr, 8) && hdr[0] == 0x08 && hdr[2] == 0 && hdr[3] == 18)
        {
            s32 dpos = g64_next_sync(pos + 80, 100 * 8);
            u8 data[1 + 0xa0];
            if (dpos < 0 || !g64_decode(dpos, data, sizeof(data)) || data[0] != 0x07)
            {
                return;
            }

            u8 n = 0;
            bool gap = false;
            for (u8 i=0; i<16; i++)
            {
                u8 c = data[1 + 0x90 + i];
                if (c == 0xa0)
                {
                    break;                  // padding: end of the name
                }
                if (c >= 0xc1 && c <= 0xda)
                {
                    c -= 0x80;              // shifted letter
                }
                bool ok = (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                          c == '-' || c == '+' || c == '.' || c == '_';
                if (c == ' ')
                {
                    gap = n > 0;
                }
                else if (ok)
                {
                    if (gap)
                    {
                        out[n++] = '_';
                        gap = false;
                    }
                    out[n++] = c;
                }
            }
            while (n && (out[n - 1] == '_' || out[n - 1] == '.'))
            {
                n--;
            }
            u8 skip = 0;
            while (skip < n && (out[skip] == '_' || out[skip] == '.'))
            {
                skip++;
            }
            if (n > skip)
            {
                memmove(out, out + skip, n - skip);
                out[n - skip] = 0;
            }
            else
            {
                strcpy(out, "DISK");
            }
            return;
        }

        s32 next = g64_next_sync(pos, g64_dec_bits);
        if (next < 0)
        {
            break;
        }
        done += (next - pos + g64_dec_bits) % g64_dec_bits;
        pos = next;
    }
}


/******************************************************************************
* Utility header - must be the first thing in the image (section .util_header)
******************************************************************************/
static void g64conv_init(const UTIL_SERVICES *services)
{
    svc = services;
}

__attribute__((section(".util_header"), used))
const UTIL_HEADER util_header_g64conv =
{
    .magic = UTIL_MAGIC,
    .api_version = UTIL_API_VERSION,
    .util_version = 1,
    .link_addr = UTIL_SRD_BASE,
    .size = 0,                  // set by mkutil.py
    .crc = 0,                   // set by mkutil.py
    .relocs = 0,                // set by mkutil.py
    .name = "g64conv",
    .init = g64conv_init,
    .entries = G64C_ENTRIES,
    .entry =
    {
        [G64C_D64_TO_G64]   = (void *)d64_to_g64,
        [G64C_G64_TO_D64]   = (void *)g64_to_d64,
        [G64C_IS_LOSSLESS]  = (void *)g64_is_lossless,
        [G64C_ALIGN]        = (void *)g64_align,
        [G64C_CAP_TO_G64]   = (void *)rfdc_cap_to_g64,
        [G64C_G64_TO_CAP]   = (void *)rfdc_g64_to_cap,
        [G64C_DISK_NAME]    = (void *)rfdc_disk_name
    }
};
