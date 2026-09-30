/* SPDX-License-Identifier: MIT
 * A loose-file read owns one pause across open/seek/read/close. In particular,
 * checking a 128 KiB updater no longer needs three pauses per 1 KiB chunk.
 * Native callers may supply their DTCM stack, not just module-owned AXI RAM. */
__attribute__((section(".flash"),noinline)) static s32 hos_read_file(const char *path,u32 offset,void *out,u32 count){
    if(!mpe_package_is_desktop()||!hos_storage_path(path)||!out)return -2;
    if(count>0x100000u||(uintptr_t)out>UINTPTR_MAX-count)return -3;
    if(mpe_iec_phase)return -5;
    /* HOS.APPS is the mounted desktop package's checked game member, not a
     * loose SD file. Keep the same virtual file as mpe_open, including its
     * CRC-checked cache and interruptible package reads. */
    if(mpe_package_open&&!strcmp(path,"/MPE/HOS.APPS")){
        u32 size=mpe_package.header.game_bytes;
        if(offset>=size||!count)return 0;
        if(count>size-offset)count=size-offset;
        return mpe_read(0x40000001u,offset,out,count);
    }
    FIL file;UINT got=0;s32 answer=-4;
    mpe_storage_begin();
    FRESULT result=f_open(&file,path,FA_READ);
    if(result==FR_OK){
        u32 size=(u32)f_size(&file);
        answer=0;
        if(offset<size&&count){
            if(count>size-offset)count=size-offset;
            result=f_lseek(&file,offset);
            if(result==FR_OK)result=f_read(&file,out,count,&got);
            answer=result==FR_OK&&got<=count?(s32)got:-1;
        }
        if(f_close(&file)!=FR_OK)answer=-1;
    }
    mpe_storage_end();return answer;
}
