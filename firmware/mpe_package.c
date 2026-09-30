/* SPDX-License-Identifier: MIT
 * Included by loader.c. Open once before starting the client, then retain the
 * file for bounded game reads. Call with the bus quiesced around SD access. */
#include "../mpe/include/kff_package.h"
#include "../mpe/include/kff_doom.h"
/* Separate from dat_buf and from the AXI module arena. Mount initializes it. */
__attribute__((section(".sram2.2"),aligned(32))) static KfpReader mpe_package;
static FIL mpe_package_file;
static bool mpe_package_open;
static KfdHeader mpe_doom;
static bool mpe_package_is_doom(void){return !memcmp(mpe_package.header.game_id,"DOOM",5);}
static bool mpe_package_is_sci(void){return !memcmp(mpe_package.header.game_id,"SQ3",4)||!memcmp(mpe_package.header.game_id,"LSL2",5)||!memcmp(mpe_package.header.game_id,"COLONEL",8);}
static bool mpe_package_is_loom(void){return !memcmp(mpe_package.header.game_id,"LOOM",5);}
static bool mpe_package_is_desktop(void){return !memcmp(mpe_package.header.game_id,"HAMSTEROS",10);}
static int mpe_package_read(void *context,u32 offset,void *data,u32 bytes){
    FIL *f=(FIL*)context;UINT got=0;
    if(offset>f_size(f)||bytes>f_size(f)-offset)return 0;
    return f_lseek(f,offset)==FR_OK&&f_read(f,data,bytes,&got)==FR_OK&&got==bytes;
}
/* Package admission runs before the client/bus starts. Keep this cold loader
 * in flash so adding a game identity does not consume cycle-critical ITCM. */
__attribute__((section(".flash"),noinline)) static u16 load_mpe_prg(void){
    if(mpe_package_open){f_close(&mpe_package_file);mpe_package_open=false;}
    if(!cfg_file.file[0]||!chdir_last()||f_open(&mpe_package_file,cfg_file.file,FA_READ)!=FR_OK)return 0;
    bool ok=kfp_mount(&mpe_package,mpe_package_read,&mpe_package_file,(u32)f_size(&mpe_package_file));
    const KfpHeader *h=&mpe_package.header;
    memset(&mpe_doom,0,sizeof mpe_doom);
    if(ok&&mpe_package_is_doom())ok=kfp_game_read(&mpe_package,0,&mpe_doom,sizeof mpe_doom)&&kfd_header_valid(&mpe_doom,h->game_bytes);
    if(ok)ok=mpe_package_read(&mpe_package_file,h->client_offset,dat_buf,h->client_bytes)&&
        kfm_crc(dat_buf,h->client_bytes)==h->client_crc&&dat_buf[0]==1&&dat_buf[1]==8;
    if(!ok){f_close(&mpe_package_file);return 0;}
    mpe_package_open=true;return (u16)h->client_bytes;
}
