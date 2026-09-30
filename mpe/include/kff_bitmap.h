/* SPDX-License-Identifier: MIT
 * P23 classic multicolor bitmap packet. Two screen/bitmap banks, with fixed
 * background 0 and color RAM 15, need no raster palette or sprite updates. */
#ifndef KFF_BITMAP_H
#define KFF_BITMAP_H
#include <stdint.h>
#define KFM_BITMAP_FLAG 0x80u
#define KFM_BITMAP_BYTES 9000u
#define KFM_BITMAP_CHUNKS 71u
#define KFM_BITMAP_PACKET_BYTES (13u + 3u * KFM_BITMAP_CHUNKS + KFM_BITMAP_BYTES + 1u)
static inline uint32_t kfm_bitmap_chunk_bytes(uint32_t id) {
    return id == 62 ? 64u : id == 70 ? 104u : 128u;
}
static inline uint32_t kfm_bitmap_chunk_offset(uint32_t id) {
    return id < 63 ? id * 128u : 8000u + (id - 63u) * 128u;
}
static inline uint32_t kfm_bitmap_chunk_address(uint32_t id, uint32_t bank) {
    return id < 63 ? (bank ? 0xa000u : 0x6000u) + id * 128u
                   : (bank ? 0x8c00u : 0x4400u) + (id - 63u) * 128u;
}
#endif
