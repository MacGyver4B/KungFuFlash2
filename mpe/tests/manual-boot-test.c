/* SPDX-License-Identifier: MIT
 * Execute the exported production startup/config/reset-intent functions. */
#include <assert.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include "../include/kff_mpe.h"
typedef uint8_t u8;typedef uint16_t u16;typedef uint32_t u32;
enum {CFG_NONE,CFG_CRT,CFG_PRG,CFG_DISK,CFG_BASIC,CFG_DIAG,CFG_MPE};
enum {PRG_MODE_PRG,DISK_MODE_D64};
typedef struct {u32 boot_type;char path[256],file[256];struct {u16 mode,element;} img;} CFG_FILE;
static CFG_FILE cfg_file,saved;
#define __DSB() ((void)0)
#define CFG_FILENAME "/.KFF2.cfg"
#define FA_WRITE 1
#define FA_CREATE_ALWAYS 2
#define dbg(...) ((void)0)
#define wrn(...) ((void)0)
typedef int FIL;
static unsigned writes;
static bool menu_pressed,signature;
static void load_cfg(void){cfg_file=saved;}
static bool menu_signature(void){return signature;}
static bool menu_button_pressed(void){return menu_pressed;}
static void invalidate_menu_signature(void){signature=false;}
static void menu_button_enable(void){}
static bool file_open(FIL *f,const char *path,u8 flags){(void)f;(void)path;(void)flags;return true;}
static unsigned file_write(FIL *f,const void *p,unsigned bytes){(void)f;assert(bytes==sizeof saved);saved=*(const CFG_FILE*)p;writes++;return bytes;}
static void file_close(FIL *f){(void)f;}
#include "../../firmware/mpe_desktop_boot.c"
#include "manual-loader-under-test.h"
int main(void){
  memset(&saved,0,sizeof saved);saved.boot_type=CFG_CRT;strcpy(saved.path,"/");strcpy(saved.file,"native.crt");
  assert(auto_boot()&&cfg_file.boot_type==CFG_CRT);
  saved.boot_type=CFG_PRG;assert(auto_boot()&&cfg_file.boot_type==CFG_PRG);
  saved.boot_type=CFG_MPE;strcpy(saved.file,"HAMSTEROS.MPE");assert(!auto_boot());
  saved.boot_type=CFG_CRT;strcpy(saved.file,"native.crt");cfg_file=saved;cfg_file.boot_type=CFG_MPE;
  strcpy(cfg_file.file,"MONKEY.MPE");assert(save_cfg()&&writes==0&&saved.boot_type==CFG_CRT&&!strcmp(saved.file,"native.crt"));
  /* Reset inside a manually launched desktop consumes the remembered record. */
  hos_boot_remember();assert(hos_boot_valid());assert(!auto_boot()&&!hos_boot_valid());assert(auto_boot());
  /* Explicit desktop-to-native handoff runs once, including .MPE targets. */
  for(unsigned mpe=0;mpe<2;mpe++){
    cfg_file.boot_type=CFG_MPE;strcpy(cfg_file.path,"/");strcpy(cfg_file.file,"HAMSTEROS.MPE");hos_boot_remember();
    strcpy(hos_boot.target,mpe?"/games/MONKEY.MPE":"/games/native.prg");hos_boot_seal(HOS_BOOT_NATIVE);
    assert(auto_boot()&&cfg_file.boot_type==(mpe?CFG_MPE:CFG_PRG)&&!hos_boot_valid());
    assert(auto_boot()&&cfg_file.boot_type==CFG_CRT);
  }
  cfg_file.boot_type=CFG_MPE;hos_boot_remember();hos_boot_seal(HOS_BOOT_BASIC);
  assert(auto_boot()&&cfg_file.boot_type==CFG_BASIC&&!hos_boot_valid());assert(auto_boot()&&cfg_file.boot_type==CFG_CRT);
  cfg_file.boot_type=CFG_MPE;hos_boot_remember();hos_boot.target[0]^=1;assert(!hos_boot_valid());assert(auto_boot()&&cfg_file.boot_type==CFG_CRT);
  signature=true;assert(!auto_boot());
  puts("PASS manual MPE: saved native startup, old saved MPE suppression, no MPE persistence, reset recovery, stale records and consumed explicit PRG/MPE/BASIC handoffs");
}
