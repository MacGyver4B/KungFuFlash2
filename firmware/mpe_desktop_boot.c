/* OS-only reset handoff. Nothing is written to the user's saved KFF config.
 * Only explicit launch intents are executed; reset returns to the launcher. */
#include "../mpe/include/VMDesktopDiskPath.h"
enum { HOS_BOOT_NATIVE=1, HOS_BOOT_DESKTOP=2, HOS_BOOT_CLASSIC=3, HOS_BOOT_BASIC=4 };
typedef struct { u32 magic, action, checksum; CFG_FILE desktop; char target[256]; } HosBoot;
__attribute__((section(".uninit"))) static HosBoot hos_boot;
static u32 hos_boot_checksum(void){return kfm_crc(&hos_boot.desktop,sizeof(hos_boot)-offsetof(HosBoot,desktop))^hos_boot.action;}
static bool hos_boot_valid(void){return hos_boot.magic==0x31424f48u&&hos_boot.checksum==hos_boot_checksum();}
static void hos_boot_seal(u32 action){hos_boot.action=action;hos_boot.checksum=hos_boot_checksum();__DSB();hos_boot.magic=0x31424f48u;__DSB();}
static void hos_boot_remember(void){
    hos_boot.magic=0;memset(&hos_boot,0,sizeof hos_boot);hos_boot.desktop=cfg_file;hos_boot_seal(HOS_BOOT_DESKTOP);
}
/* A removed/damaged remembered desktop must not override restart-to-menu
 * indefinitely. A failed native target retains its one-time desktop return. */
__attribute__((section(".flash"),noinline)) static void hos_boot_load_failed(void){
    if(hos_boot_valid()&&cfg_file.boot_type==CFG_MPE&&
       !strcmp(cfg_file.path,hos_boot.desktop.path)&&!strcmp(cfg_file.file,hos_boot.desktop.file))hos_boot.magic=0;
}
/* -1: ordinary upstream startup; 0: explicit Classic; 1: OS/native target. */
__attribute__((section(".flash"),noinline)) static int hos_boot_select(void){
    if(!hos_boot_valid())return -1;
    const u32 action=hos_boot.action;
    if(action==HOS_BOOT_CLASSIC||action==HOS_BOOT_DESKTOP){hos_boot.magic=0;return 0;}
    if(action!=HOS_BOOT_NATIVE&&action!=HOS_BOOT_DESKTOP&&action!=HOS_BOOT_BASIC){hos_boot.magic=0;return -1;}
    cfg_file=hos_boot.desktop;
    hos_boot.magic=0; /* Consume the explicit action before launching its target. */
    if(action==HOS_BOOT_BASIC){cfg_file.boot_type=CFG_BASIC;}
    if(action==HOS_BOOT_NATIVE){
        char image[256];uint16_t entry=0;int disk=hos_disk_path(hos_boot.target,image,sizeof image,&entry);
        if(disk<0){hos_boot.magic=0;return -1;}
        const char *target=disk?image:hos_boot.target;
        const char *slash=strrchr(target,'/');
        if(!slash||!slash[1]){hos_boot.magic=0;return -1;}
        size_t length=slash-target;if(!length)length=1;
        memcpy(cfg_file.path,target,length);cfg_file.path[length]=0;
        strcpy(cfg_file.file,slash+1);
        const char *ext=strrchr(cfg_file.file,'.');
        cfg_file.boot_type=ext&&((ext[1]|32)=='m')&&((ext[2]|32)=='p')&&((ext[3]|32)=='e')?CFG_MPE:CFG_PRG;
        cfg_file.img.mode=PRG_MODE_PRG;
        if(disk){cfg_file.boot_type=CFG_DISK;cfg_file.img.mode=DISK_MODE_D64;cfg_file.img.element=entry?(u16)(entry+1):1;}
        /* No persistent desktop return after this explicit native launch. */
    }
    invalidate_menu_signature();return 1;
}
