/* SPDX-License-Identifier: MIT
 * Synthetic original-data-free packages exercise the production KFP reader. */
#include <assert.h>
#include <stdio.h>
#include "../include/kff_package.h"
static unsigned char image[5000];static unsigned bytes;static int short_read;
static int read_at(void *ctx,uint32_t at,void *dst,uint32_t count){(void)ctx;if(short_read||at>bytes||count>bytes-at)return 0;memcpy(dst,image+at,count);return 1;}
static void fixture(unsigned version){
  memset(image,0,sizeof image);KfpHeader *p=(KfpHeader*)image;
  *p=(KfpHeader){.magic=KFP_MAGIC,.version=version,.header_bytes=128,.platform=KFP_PLATFORM,.client_offset=128,.client_bytes=3,.module_offset=131,.module_bytes=66,.game_offset=197,.game_bytes=32,.block_bytes=4096};
  strcpy(p->game_id,"MONKEY");image[128]=1;image[129]=8;image[130]=0x60;
  KfmHeader h={.magic=KFM_MAGIC,.abi=KFM_ABI,.header_bytes=64,.code_bytes=2,.entry=KFM_CODE_BASE|1,.code_base=KFM_CODE_BASE,.data_base=KFM_DATA_BASE};
  image[195]=0x70;image[196]=0x47;h.payload_crc=kfm_crc(image+195,2);h.header_crc=kfm_crc(&h,sizeof h);memcpy(image+131,&h,sizeof h);
  unsigned at=version==1?201:213;for(unsigned i=0;i<32;i++)image[at+i]=(unsigned char)(i*17+3);
  uint32_t crc=kfm_crc(image+at,32);
  if(version==1)memcpy(image+197,&crc,4);
  else {uint32_t entry[4]={at,0x80000020,32,crc};memcpy(image+197,entry,16);p->reserved[0]=kfm_crc(entry,16);}
  bytes=at+32;p->file_bytes=bytes;p->client_crc=kfm_crc(image+128,3);p->module_crc=kfm_crc(image+131,66);p->game_crc=crc;p->header_crc=kfm_crc(p,128);
}
int main(void){static KfpReader reader;unsigned char data[32];
  for(unsigned version=1;version<=2;version++){
    fixture(version);assert(kfp_mount(&reader,read_at,0,bytes));
    assert(kfp_verify(&reader,128,3,reader.header.client_crc)&&kfp_verify(&reader,131,66,reader.header.module_crc));
    KfmHeader h;memcpy(&h,image+131,sizeof h);assert(kfm_header_valid(&h,66)&&kfp_module_matches(&reader.header,&h));
    assert(kfp_game_read(&reader,3,data,29)&&data[0]==54&&data[28]==(unsigned char)(31*17+3));
    assert(!kfp_game_read(&reader,31,data,2));
    image[bytes-1]^=1;kfp_cache_clear(&reader);assert(!kfp_game_read(&reader,0,data,32));
    fixture(version);image[20]^=1;assert(!kfp_mount(&reader,read_at,0,bytes));
    fixture(version);short_read=1;assert(!kfp_mount(&reader,read_at,0,bytes));short_read=0;
    fixture(version);assert(!kfp_mount(&reader,read_at,0,bytes-1));
  }
  fixture(2);image[197]^=1;assert(!kfp_mount(&reader,read_at,0,bytes));
  puts("PASS production KFP1 v1/v2 reader: executable/member CRCs, module ABI, bounded reads, damaged content/index/header and short/truncated files");
}
