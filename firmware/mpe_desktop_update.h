/* One-shot GUI update handoff. A checksum seals the exact confirmed file.
 * Kept separate from the desktop/native return record and saved configuration. */
#ifndef MPE_DESKTOP_UPDATE_H
#define MPE_DESKTOP_UPDATE_H
#define HOS_UPDATE_MAGIC 0x31555048u
typedef struct {u32 magic,checksum,crc,bytes;char path[256];} HosUpdateRecord;
__attribute__((section(".uninit"))) static HosUpdateRecord hos_update_record;
__attribute__((section(".flash"),noinline)) static bool hos_update_path_valid(const char *path){
    /* Automatic discovery and confirmed updates use the SD root, H-series only. */
    if(!path||strlen(path)!=23||memcmp(path,"/KungFuFlash_v2.H",17)||strcmp(path+19,".upd"))return false;
    return path[17]>='0'&&path[17]<='9'&&path[18]>='0'&&path[18]<='9';
}
__attribute__((section(".flash"),noinline)) static u32 hos_update_checksum(void){
    return kfm_crc(&hos_update_record.crc,sizeof hos_update_record- offsetof(HosUpdateRecord,crc));
}
__attribute__((section(".flash"),noinline)) static bool hos_update_pending(void){
    return hos_update_record.magic==HOS_UPDATE_MAGIC&&hos_update_record.path[255]==0&&
        hos_update_record.bytes==UPD_FILE_SIZE&&hos_update_record.checksum==hos_update_checksum()&&
        hos_update_path_valid(hos_update_record.path);
}
#endif
