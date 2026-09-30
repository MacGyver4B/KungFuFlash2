/* Foreground desktop file operations. Each copy poll transfers at most 1 KiB. */
#define HOS_COLD __attribute__((section(".flash"),noinline))
static HOS_COLD bool hos_storage_path(const char *path){
    if(!hos_path_valid(path))return false;
    for(;;){while(path[0]=='/'&&path[1]=='/')path++;if(path[1]=='.'&&path[2]=='/')path+=2;else break;}
    static const char *const reserved[]={"/@8","/@9","/@kff2","/@basic"};
    for(unsigned i=0;i<sizeof reserved/sizeof reserved[0];i++){
        const char *a=path,*b=reserved[i];while(*b){char c=*a;if(c>='A'&&c<='Z')c+=32;if(c!=*b)break;a++;b++;}
        if(!*b&&(!*a||*a=='/'))return false;
    }return true;
}
static HOS_COLD s32 hos_volume_name(const char *root,char *out,u32 capacity){
    if(out&&capacity)out[0]=0;
    if(!mpe_package_is_desktop()||!out||!capacity||!hos_storage_path(root))return -2;
    char label[48];mpe_storage_begin();FRESULT result=f_getlabel("/",label,0);mpe_storage_end();
    if(result!=FR_OK||!label[0])return -2;size_t size=strlen(label);if(size>=capacity)return -3;
    memcpy(out,label,size+1);return 0;
}
typedef struct {FIL input,output;char source[256],destination[256],stage[256];u32 bytes,offset,crc,check;u8 phase,input_open,output_open,created;uint8_t buffer[1024];} HosCopy;
static HosCopy hos_copy;
static int32_t (*hos_stream)(void *,uint32_t,void *,uint32_t);
static void *hos_stream_context;
static uint32_t hos_stream_bytes;
static uint8_t hos_copy_cancelled;
static HOS_COLD u32 hos_copy_crc(u32 crc,const u8 *bytes,u32 count){
    while(count--){crc^=*bytes++;for(unsigned i=0;i<8;i++)crc=(crc>>1)^((0u-(crc&1))&0xedb88320u);}return crc;
}
static HOS_COLD s32 hos_copy_end(s32 result){
    if(hos_copy.input_open&&f_close(&hos_copy.input)!=FR_OK)result=-1;
    if(hos_copy.output_open&&f_close(&hos_copy.output)!=FR_OK)result=-1;
    if(result&&hos_copy.created)f_unlink(hos_copy.stage);
    hos_copy.phase=hos_copy.input_open=hos_copy.output_open=hos_copy.created=0;return result;
}
static HOS_COLD s32 hos_copy_file(const char *source,const char *destination){
    if(hos_copy_cancelled){hos_copy_cancelled=0;return -6;}
    if(!mpe_package_is_desktop())return -2;
    if(!hos_storage_path(source)||!hos_storage_path(destination))return -2;
    if(hos_copy.phase&&(strcmp(source,hos_copy.source)||strcmp(destination,hos_copy.destination)))return -1;
    mpe_storage_begin();s32 answer=-5;FRESULT result=FR_OK;UINT got=0,written=0;FILINFO info;
    if(!hos_copy.phase){
        size_t length=strlen(destination);if(length>247||destination[length-1]=='/'){answer=-3;goto done;}
        if(f_stat(destination,&info)!=FR_NO_FILE){answer=-1;goto done;}
        strcpy(hos_copy.source,source);strcpy(hos_copy.destination,destination);strcpy(hos_copy.stage,destination);strcat(hos_copy.stage,".~hoscpy");
        if(!hos_stream){
            result=f_stat(source,&info);if(result!=FR_OK||(info.fattrib&AM_DIR)||info.fsize>UINT32_MAX){answer=-1;goto done;}
            result=f_open(&hos_copy.input,source,FA_READ);if(result!=FR_OK){answer=-1;goto done;}hos_copy.input_open=1;
        }
        hos_copy.bytes=hos_stream?hos_stream_bytes:(u32)f_size(&hos_copy.input);hos_copy.offset=0;hos_copy.crc=hos_copy.check=~0u;
        result=f_open(&hos_copy.output,hos_copy.stage,FA_READ|FA_WRITE|FA_CREATE_NEW);if(result!=FR_OK){answer=hos_copy_end(-1);goto done;}
        hos_copy.output_open=hos_copy.created=1;hos_copy.phase=1;
    }else if(hos_copy.phase==1){
        u32 count=hos_copy.bytes-hos_copy.offset;if(count>sizeof hos_copy.buffer)count=sizeof hos_copy.buffer;
        if(count){
            if(hos_stream){mpe_storage_end();int32_t n=hos_stream(hos_stream_context,hos_copy.offset,hos_copy.buffer,count);mpe_storage_begin();if(n!=(int32_t)count){answer=hos_copy_end(-1);goto done;}got=count;}
            else result=f_read(&hos_copy.input,hos_copy.buffer,count,&got);
            if(result!=FR_OK||got!=count){answer=hos_copy_end(-1);goto done;}
            result=f_write(&hos_copy.output,hos_copy.buffer,count,&written);if(result!=FR_OK||written!=count){answer=hos_copy_end(-1);goto done;}
            hos_copy.crc=hos_copy_crc(hos_copy.crc,hos_copy.buffer,count);hos_copy.offset+=count;
        }else{
            if(hos_copy.input_open)result=f_close(&hos_copy.input);hos_copy.input_open=0;if(result==FR_OK)result=f_sync(&hos_copy.output);
            if(result==FR_OK)result=f_lseek(&hos_copy.output,0);if(result!=FR_OK){answer=hos_copy_end(-1);goto done;}
            hos_copy.phase=2;hos_copy.offset=0;
        }
    }else{
        u32 count=hos_copy.bytes-hos_copy.offset;if(count>sizeof hos_copy.buffer)count=sizeof hos_copy.buffer;
        if(count){result=f_read(&hos_copy.output,hos_copy.buffer,count,&got);if(result!=FR_OK||got!=count){answer=hos_copy_end(-1);goto done;}
            hos_copy.check=hos_copy_crc(hos_copy.check,hos_copy.buffer,count);hos_copy.offset+=count;
        }else{
            if(hos_copy.crc!=hos_copy.check||f_size(&hos_copy.output)!=hos_copy.bytes){answer=hos_copy_end(-1);goto done;}
            result=f_close(&hos_copy.output);hos_copy.output_open=0;
            if(result==FR_OK)result=f_rename(hos_copy.stage,hos_copy.destination);
            if(result!=FR_OK){answer=hos_copy_end(-1);goto done;}hos_copy.created=0;answer=hos_copy_end(0);
        }
    }
done:mpe_storage_end();return answer;
}
static HOS_COLD s32 hos_file_job(int cancel,uint32_t *done,uint32_t *total){
    *done=*total=0;if(!hos_copy.phase)return 0;
    if(hos_copy.bytes<=UINT32_MAX/2){*total=hos_copy.bytes*2;*done=hos_copy.offset+(hos_copy.phase==2?hos_copy.bytes:0);}
    if(cancel){mpe_storage_begin();hos_copy_end(-6);mpe_storage_end();hos_copy_cancelled=1;}
    return -5;
}
static HOS_COLD s32 hos_remove_file(const char *path){
    if(!mpe_package_is_desktop()||!hos_storage_path(path))return -2;
    if(hos_copy.phase)return -1;
    FILINFO info;mpe_storage_begin();FRESULT result=f_stat(path,&info);
    if(result==FR_OK){if(info.fattrib&AM_DIR){mpe_storage_end();return -2;}result=f_unlink(path);}
    mpe_storage_end();return result==FR_OK?0:result==FR_NO_FILE||result==FR_NO_PATH?-4:-1;
}
/* 0: unfiltered single-entry list, 1: exclusive mkdir, 2: empty rmdir. */
static HOS_COLD s32 hos_folder(const char *path,u32 operation,u32 offset,KfmDesktopFile *out){
    if(!mpe_package_is_desktop()||!hos_storage_path(path)||(!path[1]&&operation!=0))return -2;
    if(hos_copy.phase)return -5;
    mpe_storage_begin();s32 answer=-1;FRESULT result;FILINFO info;
    if(operation==1){result=f_mkdir(path);answer=result==FR_OK?0:-1;}
    else if(operation==2){result=f_stat(path,&info);if(result==FR_OK&&(info.fattrib&AM_DIR))answer=f_unlink(path)==FR_OK?0:-1;}
    else if(operation==0&&out){
        DIR dir;result=f_opendir(&dir,path);
        if(result==FR_OK){
            for(;;){
                result=f_readdir(&dir,&info);if(result!=FR_OK)break;
                if(!info.fname[0]){answer=0;break;}
                if(!strcmp(info.fname,".")||!strcmp(info.fname,".."))continue;
                if(offset){offset--;continue;}
                if(strlen(info.fname)>=sizeof out->name||info.fsize>UINT32_MAX){answer=-3;break;}
                memset(out,0,sizeof *out);strcpy(out->name,info.fname);out->size=(u32)info.fsize;out->directory=(info.fattrib&AM_DIR)!=0;answer=1;break;
            }
            if(f_closedir(&dir)!=FR_OK)answer=-1;
        }
    }
    mpe_storage_end();return answer;
}
static HOS_COLD s32 hos_rename_file(const char *source,const char *destination,uint8_t directory){
    (void)directory;
    if(!mpe_package_is_desktop()||!hos_storage_path(source)||!hos_storage_path(destination)||!source[1]||!destination[1])return -2;
    if(hos_copy.phase)return -5;FILINFO info;mpe_storage_begin();FRESULT r=f_stat(destination,&info);
    if(r==FR_NO_FILE)r=f_rename(source,destination);else r=FR_EXIST;mpe_storage_end();return r==FR_OK?0:-1;
}
static HOS_COLD s32 hos_copy_stream(const char *destination,uint32_t bytes,int32_t (*reader)(void *,uint32_t,void *,uint32_t),void *ctx){
    if(!reader||(hos_copy.phase&&(hos_stream!=reader||hos_stream_context!=ctx)))return -5;
    hos_stream=reader;hos_stream_context=ctx;hos_stream_bytes=bytes;
    int32_t r=hos_copy_file("/IMAGE",destination);if(r!=-5)hos_stream=0;return r;
}
#undef HOS_COLD
