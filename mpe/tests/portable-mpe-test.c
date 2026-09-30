/* SPDX-License-Identifier: MIT
 * Execute the production package reader; no engine or renderer source needed. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../include/kff_package.h"
static KfpReader reader;
static int read_file(void *context,uint32_t offset,void *out,uint32_t bytes){
    return !fseek((FILE*)context,(long)offset,SEEK_SET)&&fread(out,1,bytes,(FILE*)context)==bytes;
}
int main(int argc,char **argv){
    assert(argc==3);FILE *file=fopen(argv[1],"rb");assert(file);
    assert(!fseek(file,0,SEEK_END));long bytes=ftell(file);assert(bytes>0);
    int accepted=kfp_mount(&reader,read_file,file,(uint32_t)bytes);
    if(!strcmp(argv[2],"reject")){assert(!accepted);fclose(file);puts("PASS portable package rejected before execution");return 0;}
    assert(accepted);
    const KfpHeader *header=&reader.header;
    assert(kfp_verify(&reader,header->client_offset,header->client_bytes,header->client_crc));
    assert(kfp_verify(&reader,header->module_offset,header->module_bytes,header->module_crc));
    KfmHeader module;assert(read_file(file,header->module_offset,&module,sizeof module));
    assert(kfm_header_valid(&module,header->module_bytes)&&kfp_module_matches(header,&module));
    uint8_t block[4096];uint32_t crc=~0u;int damaged=0;
    for(uint32_t at=0;at<header->game_bytes;){
        uint32_t count=header->game_bytes-at;if(count>sizeof block)count=sizeof block;
        if(!kfp_game_read(&reader,at,block,count)){damaged=1;break;}
        crc=mpm_crc_step(crc,block,count);at+=count;
    }
    if(!strcmp(argv[2],"bad-game")){assert(damaged);fclose(file);puts("PASS corrupt portable game block rejected");return 0;}
    assert(!strcmp(argv[2],"accept")&&!damaged&&~crc==header->game_crc);
    assert(!kfp_game_read(&reader,header->game_bytes,block,1));
    if(header->game_bytes>4097){assert(kfp_game_read(&reader,4093,block,10));assert(kfp_game_read(&reader,0,block,1));}
    fclose(file);puts("PASS native package CRCs, ABI, full content, cache refills and bounds");return 0;
}
