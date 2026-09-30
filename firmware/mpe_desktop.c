/* Desktop services run in foreground with the existing checked SD handoff. */
#include "../mpe/include/kff_desktop.h"
#include "mpe_desktop_update.h"
static DIR hos_dir;
static bool hos_path_valid(const char *p){
    if(!p||p[0]!='/')return false;
    unsigned n=0;for(;p[n]&&n<256;n++)if(p[n]=='\\'||p[n]==':'||(p[n]=='.'&&p[n+1]=='.'))return false;
    return n>0&&n<256;
}
#include "mpe_desktop_files.c"
__attribute__((section(".flash"))) static s32 hos_list(const char *path,u32 offset,KfmDesktopFile *entries,u32 capacity){
    if(!mpe_package_is_desktop()||!hos_path_valid(path)||!entries||!capacity||capacity>64)return -1;
    mpe_storage_begin();FRESULT result=f_opendir(&hos_dir,path);u32 skipped=0,count=0;
    if(result==FR_OK){
        while(count<capacity){FILINFO entry;result=f_readdir(&hos_dir,&entry);if(result!=FR_OK||!entry.fname[0])break;
            if(!strcmp(entry.fname,".")||!strcmp(entry.fname,"..")||(entry.fattrib&(AM_HID|AM_SYS)))continue;
            /* Never expose a truncated name that would open the wrong path. */
            if(strlen(entry.fname)>=sizeof(entries[count].name))continue;
            if(skipped++<offset)continue;
            memset(&entries[count],0,sizeof(entries[count]));strcpy(entries[count].name,entry.fname);
            entries[count].size=(u32)entry.fsize;entries[count].directory=(entry.fattrib&AM_DIR)!=0;count++;
        }
        f_closedir(&hos_dir);
    }
    mpe_storage_end();return result==FR_OK?(s32)count:-1;
}
__attribute__((section(".flash"))) static s32 hos_launch(const char *path){
    if(!mpe_package_is_desktop()||!hos_path_valid(path)||!hos_boot_valid())return -1;
    /* BASIC is a transient native launch; keep the desktop return intent. */
    if(!strcmp(path,"/@basic")){hos_boot_seal(HOS_BOOT_BASIC);system_restart();return -1;}
    char image[256];uint16_t entry=0;int disk=hos_disk_path(path,image,sizeof image,&entry);if(disk<0)return -1;
    const char *target=disk?image:path;
    const char *ext=strrchr(target,'.');if(!ext)return -2;
    char suffix[5]={0};if(strlen(ext)!=4)return -2;
    for(unsigned i=0;i<4;i++){char c=ext[i];suffix[i]=c>='a'&&c<='z'?c-32:c;}
    if(!disk&&strcmp(suffix,".PRG")&&strcmp(suffix,".MPE"))return -2;
    mpe_storage_begin();FILINFO info;FRESULT result=f_stat(target,&info);mpe_storage_end();
    if(result!=FR_OK||(info.fattrib&AM_DIR))return -4;
    if(!strcmp(suffix,".PRG")&&(info.fsize<3||info.fsize>65535))return -3;
    if(disk&&(info.fsize<171520||info.fsize>822400))return -3;
    strcpy(hos_boot.target,path);hos_boot_seal(HOS_BOOT_NATIVE);
    system_restart();return -1;
}
static s32 hos_classic(void){
    if(!mpe_package_is_desktop()||!hos_boot_valid())return -1;
    hos_boot_seal(HOS_BOOT_CLASSIC);system_restart();return -1;
}
__attribute__((section(".flash"),noinline)) static s32 hos_update_firmware(const char *path,u32 crc,u32 bytes){
    if(!mpe_package_is_desktop()||!hos_boot_valid()||hos_copy.phase)return -2;
    if(!hos_update_path_valid(path)||bytes!=UPD_FILE_SIZE)return -3;
    /* The GUI already read and confirmed this exact CRC. Re-read after reset,
     * outside the live module: crt_buf is both module code and update buffer. */
    hos_update_record.magic=0;memset(&hos_update_record,0,sizeof hos_update_record);
    strcpy(hos_update_record.path,path);hos_update_record.crc=crc;hos_update_record.bytes=bytes;
    hos_update_record.checksum=hos_update_checksum();hos_boot_seal(HOS_BOOT_DESKTOP);
    __DSB();hos_update_record.magic=HOS_UPDATE_MAGIC;__DSB();system_restart();return -1;
}
/* This foreground operation runs with the C64 held; preserve ITCM for bus IRQs. */
__attribute__((section(".flash"))) static s32 hos_write_atomic(const char *path,const void *data,u32 bytes){
    if(hos_copy.phase)return -5;
    if(!mpe_package_is_desktop()||!hos_path_valid(path)||!data||bytes>0x100000u)return -1;
    size_t length=strlen(path);if(length>246||path[length-1]=='/')return -3;
    char temporary[256],backup[256];strcpy(temporary,path);strcpy(backup,path);
    strcat(temporary,".~hosnew");strcat(backup,".~hosbak");
    FIL file;FILINFO info;bool existed=false,created=false,moved=false;FRESULT result;
    mpe_storage_begin();
    /* Collision-safe staging: never remove somebody else's recovery files. */
    result=f_stat(temporary,&info);if(result==FR_OK){mpe_storage_end();return -5;}
    if(result!=FR_NO_FILE&&result!=FR_NO_PATH){mpe_storage_end();return -1;}
    result=f_stat(backup,&info);if(result==FR_OK){mpe_storage_end();return -5;}
    if(result!=FR_NO_FILE&&result!=FR_NO_PATH){mpe_storage_end();return -1;}
    result=f_stat(path,&info);existed=result==FR_OK;
    if((existed&&(info.fattrib&AM_DIR))||(!existed&&result!=FR_NO_FILE)){mpe_storage_end();return -1;}
    result=f_open(&file,temporary,FA_WRITE|FA_CREATE_NEW);
    if(result==FR_OK){
        created=true;UINT written=0;result=f_write(&file,data,bytes,&written);
        if(result==FR_OK&&written!=bytes)result=FR_DISK_ERR;
        if(result==FR_OK)result=f_sync(&file);
        FRESULT closed=f_close(&file);if(result==FR_OK)result=closed;
    }
    if(result==FR_OK&&existed){result=f_rename(path,backup);moved=result==FR_OK;}
    if(result==FR_OK)result=f_rename(temporary,path);
    if(result!=FR_OK){
        /* Leave the backup intact if recovery itself fails. */
        if(moved&&f_rename(backup,path)!=FR_OK){mpe_storage_end();return -1;}
        if(created)f_unlink(temporary);mpe_storage_end();return -1;
    }
    if(moved)f_unlink(backup); /* New destination is complete even if backup cleanup fails. */
    mpe_storage_end();return 0;
}
#ifndef KFM_DESKTOP_IO_TEST
#include "mpe_desktop_settings.c"
#include "mpe_desktop_iec.c"
#include "mpe_desktop_read.c"
static const KfmDesktopPlatform hos_platform={
    {KFM_ABI,sizeof(KfmDesktopPlatform),mpe_micros,mpe_open,mpe_read,mpe_write,mpe_close,mpe_file_op,mpe_input,mpe_video_busy,mpe_video_submit,mpe_sid,mpe_error,mpe_video_standard,mpe_loading,mpe_metric,mpe_diagnostic},
    KFM_DESKTOP_MAGIC,1,hos_list,hos_launch,hos_classic,hos_write_atomic,hos_volume_name,hos_copy_file,hos_remove_file,KFF_VER,hos_update_firmware,hos_setting,mpe_desktop_sid,hos_folder,hos_rename_file,hos_copy_stream,hos_file_job,hos_desktop_iec,hos_read_file
};
#endif
