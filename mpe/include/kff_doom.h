/* SPDX-License-Identifier: MIT
 * KFD1 stores the unchanged converted WAD and optional PAL/NTSC SID streams
 * inside the block-checked KFP1 game member. Offsets are relative to KFD1. */
#ifndef KFF_DOOM_H
#define KFF_DOOM_H
#include <stdint.h>
#define KFD_MAGIC 0x3144464bu
typedef struct {
    uint32_t magic,version,header_bytes,file_bytes;
    uint32_t wad_offset,wad_bytes,pal_offset,pal_bytes,ntsc_offset,ntsc_bytes;
    uint32_t reserved[6];
} KfdHeader;
static inline int kfd_header_valid(const KfdHeader *h,uint32_t bytes){
    if(sizeof(*h)!=64||h->magic!=KFD_MAGIC||h->version!=1||
       h->header_bytes!=64||h->file_bytes!=bytes||bytes<80||
       h->wad_offset!=64||h->wad_bytes<16||h->wad_bytes>bytes-64)return 0;
    if(h->pal_offset!=64+h->wad_bytes||h->pal_bytes>bytes-h->pal_offset||
       h->ntsc_offset!=h->pal_offset+h->pal_bytes||
       h->ntsc_bytes!=bytes-h->ntsc_offset)return 0;
    if((h->pal_bytes&&(h->pal_bytes<60||h->pal_bytes>32+60000*28||(h->pal_bytes-32)%28))||
       (h->ntsc_bytes&&(h->ntsc_bytes<60||h->ntsc_bytes>32+60000*28||(h->ntsc_bytes-32)%28)))return 0;
    for(unsigned i=0;i<6;i++)if(h->reserved[i])return 0;
    return 1;
}
#endif
