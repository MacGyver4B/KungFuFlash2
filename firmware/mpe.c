/* SPDX-License-Identifier: MIT
 * MHS prototype extension. Included after the upstream firmware modules.
 * Selected .MPE packages and the legacy direct MONKEY.PRG load use this mode. */
#include "../mpe/include/kff_mpe.h"

static volatile u8 mpe_regs[256];
static const u8 *volatile mpe_picture;
static volatile u32 mpe_picture_pending, mpe_picture_bytes;
static u32 mpe_picture_started;
/* Snapshot is prepared in foreground after all transfer work has stopped. */
enum { MPE_GAME_LAST, MPE_GAME_MAX, MPE_PRISM_LAST, MPE_PRISM_MAX,
       MPE_UPLOAD_LAST, MPE_UPLOAD_MAX, MPE_FILE_LAST, MPE_FILE_MAX,
       MPE_FRAMES, MPE_GRANTS, MPE_LATE, MPE_RETRIES, MPE_DEADLINES, MPE_PACKET_BYTES,
       MPE_METRICS };
static volatile u32 mpe_metrics[MPE_METRICS];
static volatile u32 mpe_upload_elapsed;
static volatile bool mpe_upload_ready;
static void mpe_upload_observe(void){
    if(!mpe_upload_ready)return;
    u32 elapsed=mpe_upload_elapsed;
    for(unsigned i=0;i<4;i++)mpe_regs[0x40+i]=(u8)(elapsed>>(i*8));
    mpe_metrics[MPE_UPLOAD_LAST]=elapsed;
    if(elapsed>mpe_metrics[MPE_UPLOAD_MAX])mpe_metrics[MPE_UPLOAD_MAX]=elapsed;
    mpe_metrics[MPE_FRAMES]++;mpe_upload_ready=false;
}
static void mpe_metric(u32 kind,u32 us){
    if(kind>2)return;u32 at=kind==2?MPE_FILE_LAST:kind*2;
    mpe_metrics[at]=us;if(us>mpe_metrics[at+1])mpe_metrics[at+1]=us;
}
static volatile u8 mpe_ack_sequence;
typedef struct { KfmInput input; u8 picture; } MpeQueuedInput;
static volatile MpeQueuedInput mpe_queue[32];
static volatile u8 mpe_queue_in,mpe_queue_out;
static bool mpe_desktop_input;
/* High bit advertises capacity reporting; lower five bits are free reports.
 * One producer (C64 IRQ) and one consumer (foreground); reads do not mutate. */
static u8 mpe_input_capacity(void){return mpe_desktop_input?(u8)(0x80|((mpe_queue_out-mpe_queue_in-1)&31)):0;}
#ifndef MPE_BUS_ONLY
static FIL mpe_files[4];
static u8 mpe_file_used[4];
static u32 mpe_module_data_base=KFM_DATA_BASE,mpe_module_data_end=KFM_GUEST_BASE;
static u32 mpe_module_code_end=KFM_CODE_BASE;

static u32 mpe_micros(void){return TIM2->CNT;}
static u32 mpe_video_standard(void){return c64_is_ntsc()?1u:0u;}
static void mpe_clock_start(void){
    SET_BIT(RCC->APB1LENR,RCC_APB1LENR_TIM2EN);(void)RCC->APB1LENR;
    TIM2->CR1=0;TIM2->PSC=279;TIM2->ARR=0xffffffff;TIM2->EGR=TIM_EGR_UG;TIM2->CNT=0;TIM2->CR1=TIM_CR1_CEN;
}
#endif
static void mpe_error(u32 code,u32 detail){if(mpe_regs[8])return;for(unsigned i=0;i<4;i++)mpe_regs[9+i]=(u8)(detail>>(8*i));COMPILER_BARRIER();mpe_regs[8]=(u8)code;}
/* Ordinary text/sprite loading display: no Prism conversion or FIFO packet. */
static void mpe_loading(u32 stage,u32 percent,u32 x,u32 y){
    if(stage<1||stage>3||percent>100||x>=320||y>=200)return;
    const char *text=stage==1?"CHECKING GAME DATA...":stage==2?"LOADING SCRIPTS...":"STARTING GAME...";
    mpe_regs[0x50]++;COMPILER_BARRIER();
    mpe_regs[0x51]=(u8)stage;mpe_regs[0x52]=(u8)percent;
    mpe_regs[0x53]=(u8)x;mpe_regs[0x54]=(u8)(x>>8);mpe_regs[0x55]=(u8)y;
    for(unsigned i=0;i<40;i++){u8 c=*text?(u8)*text++:32;mpe_regs[0x60+i]=(c>='A'&&c<='Z')?c-64:c;}
    mpe_regs[0x7b]=(u8)(percent/100+'0');mpe_regs[0x7c]=(u8)(percent/10%10+'0');mpe_regs[0x7d]=(u8)(percent%10+'0');mpe_regs[0x7e]='%';
    COMPILER_BARRIER();mpe_regs[0x50]++;
}
static u32 mpe_input(KfmInput *out){
    /* Desktop packets are physical key/button states and mouse counters.
     * Its repaint may finish after sampling but before foreground consumes
     * them. Keep that FIFO across repaint ACKs; games still reject input
     * sampled against an earlier scene. */
    while(mpe_queue_in!=mpe_queue_out){u8 n=mpe_queue_out;*out=mpe_queue[n].input;u8 generation=mpe_queue[n].picture;COMPILER_BARRIER();mpe_queue_out=(n+1)&31;if(mpe_desktop_input||generation==mpe_ack_sequence)return 1;}return 0;
}
#include "mpe_dma.c"
/* IEC pages are prepared in foreground in the existing DTCM reply cache.
 * Neither parsing nor an AHB/AXI memory access belongs in the bus IRQ. */
static volatile u8 mpe_iec_phase,mpe_iec_page;
static volatile u8 mpe_iec_mailbox[256];
static const volatile u8 *volatile mpe_io1_window=mpe_expected_cache;
FORCE_INLINE bool mpe_read_handler(u32 control,u32 addr){
    if(!(control&C64_IO2)){MPE_DATA_REPLY((addr&255)==0x18?mpe_input_capacity():mpe_regs[addr&255]);return true;}
    if(!(control&C64_IO1)){MPE_DATA_REPLY(mpe_io1_window[addr&255]);return true;}
    return false;
}
FORCE_INLINE void mpe_write_handler(u32 control,u32 addr,u32 data){
    if(control&C64_IO2){
        if(!(control&C64_IO1)&&mpe_iec_phase==3)mpe_iec_mailbox[addr&255]=(u8)data;
        return;
    }
    addr&=255;data&=255;
    if(addr==0xef){
        if(data==2&&mpe_iec_phase==1){mpe_iec_phase=2;mpe_regs[0xef]=2;}
        else if(data==3&&mpe_iec_phase==2&&mpe_regs[0xed]==15){
            mpe_io1_window=mpe_iec_mailbox;COMPILER_BARRIER();mpe_iec_phase=3;mpe_regs[0xef]=3;
        }else if(!data&&mpe_iec_phase==3){
            mpe_io1_window=mpe_expected_cache;mpe_regs[0xef]=0;COMPILER_BARRIER();mpe_iec_phase=0;
        }
        return;
    }
    if(addr==0xed){
        if(mpe_iec_phase==2&&data<16){mpe_regs[0xed]=255;COMPILER_BARRIER();mpe_iec_page=(u8)data;}
        return;
    }
    if(addr>=0x10&&addr<=0x13)mpe_regs[addr]=(u8)data;
    else if(addr==0x14){
        u8 next=(mpe_queue_in+1)&31;
        if(next!=mpe_queue_out){
            mpe_queue[mpe_queue_in].input=(KfmInput){mpe_regs[0x10],mpe_regs[0x11],mpe_regs[0x12],mpe_regs[0x13]};
            mpe_queue[mpe_queue_in].picture=(u8)data;COMPILER_BARRIER();mpe_queue_in=next;
        }else mpe_regs[0x0d]=1;
    }else if(addr==0x15&&data<=1){mpe_regs[0x15]=(u8)data;
    }else if(addr==0x8e&&data==1){mpe_regs[0x8e]=1;
    }else if(addr==0x8b){mpe_expected_select(data);
    }else if(addr==0x8c&&mpe_picture_pending&&data==mpe_regs[6]&&mpe_regs[0x19]==2){mpe_c64_verified=true;mpe_regs[0x8c]=(u8)data;
    }else if(addr==0x1e){mpe_dma_grant(data);
    }else if(addr==6&&mpe_picture_pending&&data==mpe_regs[6]){
        if(mpe_dma_finished&&!mpe_dma_active&&mpe_regs[0x19]==2&&(!mpe_regs[0x8a]||mpe_c64_verified)){
            mpe_map_valid[mpe_picture[0]]=true;mpe_displayed=true;mpe_displayed_bank=mpe_picture[0];
            mpe_displayed_bitmap=(mpe_picture[1]&KFM_BITMAP_FLAG)!=0;
            mpe_ack_sequence=(u8)data;mpe_regs[5]=0;mpe_picture_pending=0;
            mpe_expected=0;mpe_expected_bytes=0;mpe_regs[0x8b]=255;
            mpe_expected_clear();
            mpe_upload_elapsed=mpe_micros()-mpe_picture_started;mpe_upload_ready=true;
        }else {mpe_error(0xe5,mpe_dma_pos);}
    }
}
static u32 mpe_diagnostic(void){
    mpe_upload_observe();
    if(!mpe_regs[0x8e]||mpe_dma_active||!mpe_storage_idle())return 0;
    if(!mpe_regs[0x8d]){
        for(unsigned n=0;n<MPE_METRICS;n++){
            u32 value=mpe_metrics[n];if(n<8)value/=1000;
            for(unsigned byte=0;byte<4;byte++)mpe_regs[0xa0+n*4+byte]=(u8)(value>>(byte*8));
        }
        COMPILER_BARRIER();mpe_regs[0x8d]=1;
    }
    return 1;
}
#ifdef MPE_BUS_ONLY
C64_BUS_HANDLER(mpe)
#else
#include "mpe_storage.c"
static bool mpe_storage_idle(void){return mpe_storage_state==MPE_STORAGE_IDLE;}
#include "mpe_bus.h"
/* Match upstream sampling/edge timing, but release read data before the
 * storage state machine work. Ordinary cartridge modes keep
 * their upstream handler unchanged. */
__attribute__((optimize("O2"))) EXPORT void mpe_handler(void){
    u32 phi2_high=DWT->COMP0;COMPILER_BARRIER();
    TIM1->SR=0;DWT->CYCCNT=TIM1->CNT;COMPILER_BARRIER();
    WAIT_UNTIL(phi2_high);
    u32 addr=C64_ADDR_READ(),control=C64_CONTROL_READ();COMPILER_BARRIER();
    mpe_bus_cycle(control,addr);
}
static bool mpe_path(const char *p){
    if(!p||p[0]!='/')return false;
    for(const char *q=p;*q;q++)if(*q=='\\'||*q==':'||(*q=='.'&&q[1]=='.'))return false;
    if(mpe_package_open&&mpe_package_is_desktop())return strlen(p)<256;
    return !strncmp(p,"/MPE/",5)||(!strncmp(p,"/VMS/SCUMMVM",12)&&(p[12]=='/'||p[12]==0))||
        (!strncmp(p,"/VMS/DOOMVM",11)&&(p[11]=='/'||p[11]==0))||
        (!strncmp(p,"/VMS/SCI0VM",11)&&(p[11]=='/'||p[11]==0));
}
static const char *mpe_save_root(void){return mpe_package_open&&mpe_package_is_sci()?"/VMS/SCI0VM/SAVES/":"/VMS/SCUMMVM/SAVES/";}
static bool mpe_write_path(const char *p){const char *root=mpe_save_root();return (!mpe_package_open||(!mpe_package_is_doom()&&!mpe_package_is_desktop()))&&mpe_path(p)&&!strncmp(p,root,strlen(root));}
static bool mpe_game_member(u32 handle,u32 *base,u32 *size){
    if(!mpe_package_open)return false;
    if(!mpe_package_is_doom()){
        if(handle!=0x40000001u)return false;
        *base=0;*size=mpe_package.header.game_bytes;return true;
    }
    if(handle==0x40000001u){*base=mpe_doom.wad_offset;*size=mpe_doom.wad_bytes;}
    else if(handle==0x40000002u){*base=mpe_doom.pal_offset;*size=mpe_doom.pal_bytes;}
    else if(handle==0x40000003u){*base=mpe_doom.ntsc_offset;*size=mpe_doom.ntsc_bytes;}
    else return false;
    return *size!=0;
}
static u32 mpe_open(const char *path,u32 flags,u32 *bytes,u32 *directory){
    if(!mpe_path(path)||(flags&~31u)||((flags&~1u)&&!mpe_write_path(path)))return 0;
    if(mpe_package_open&&mpe_package_is_desktop()&&!strcmp(path,"/MPE/HOS.APPS")){
        if(flags!=1)return 0;*bytes=mpe_package.header.game_bytes;*directory=0;return 0x40000001u;
    }
    if(mpe_package_open&&!mpe_package_is_desktop()){
        u32 handle=0,base=0;
        if(mpe_package_is_doom()){
            if(!strcmp(path,"/MPE/DOOM.GBD"))handle=0x40000001u;
            else if(!strcmp(path,"/VMS/DOOMVM/doom-e1m1-pal.s3m"))handle=0x40000002u;
            else if(!strcmp(path,"/VMS/DOOMVM/doom-e1m1-ntsc.s3m"))handle=0x40000003u;
        }else if(!strcmp(path,mpe_package_is_sci()?"/MPE/SQ3.SCI":mpe_package_is_loom()?"/MPE/LOOM.SC4":"/MPE/MONKEY.SC4"))handle=0x40000001u;
        if(handle){if(flags!=1||!mpe_game_member(handle,&base,bytes))return 0;*directory=0;return handle;}
    }
    unsigned slot=0;while(slot<4&&mpe_file_used[slot])slot++;if(slot==4)return 0;
    FILINFO info;*bytes=0;*directory=0;
    /* The engine probes directories to build its save hierarchy. */
    mpe_storage_begin();FRESULT stat=f_stat(path,&info);
    if(stat==FR_OK&&(info.fattrib&AM_DIR)){*directory=1;mpe_storage_end();return 0x80000000u;}
    BYTE mode=(flags&1?FA_READ:0)|(flags&2?FA_WRITE:0);
    if(flags&8)mode|=FA_CREATE_NEW;else if(flags&16)mode|=FA_CREATE_ALWAYS;else if(flags&4)mode|=FA_OPEN_ALWAYS;
    FRESULT result=f_open(&mpe_files[slot],path,mode);mpe_storage_end();
    if(result!=FR_OK)return 0;mpe_file_used[slot]=1;*bytes=(u32)f_size(&mpe_files[slot]);return slot+1;
}
static s32 mpe_read(u32 handle,u32 offset,void *data,u32 count){
    if(handle>=0x40000001u&&handle<=0x40000003u){
        u32 base=0,size=0;
        if(!mpe_game_member(handle,&base,&size)||offset>size||count>size-offset)return -1;
        offset+=base;
        bool cached=kfp_game_cached(&mpe_package,offset,count);
        bool live=false;if(!cached)live=mpe_storage_read_begin();
        int ok=kfp_game_read(&mpe_package,offset,data,count);
        if(!cached)mpe_storage_read_end(live);
        if(!ok)mpe_error(0xe7,offset);return ok?(s32)count:-1;
    }
    if(handle<1||handle>4||!mpe_file_used[handle-1])return -1;FIL *f=&mpe_files[handle-1];
    if(offset>f_size(f)||count>f_size(f)-offset)return -1;
    UINT got=0;mpe_storage_begin();FRESULT r=f_lseek(f,offset);if(r==FR_OK)r=f_read(f,data,count,&got);mpe_storage_end();return r==FR_OK?(s32)got:-1;
}
static s32 mpe_write(u32 handle,u32 offset,const void *data,u32 count){
    if(handle<1||handle>4||!mpe_file_used[handle-1]||offset>0x100000u||count>0x100000u-offset)return -1;
    FIL *f=&mpe_files[handle-1];UINT got=0;mpe_storage_begin();FRESULT r=f_lseek(f,offset);if(r==FR_OK)r=f_write(f,data,count,&got);mpe_storage_end();return r==FR_OK?(s32)got:-1;
}
static void mpe_close(u32 handle){if(handle<1||handle>4||!mpe_file_used[handle-1])return;mpe_storage_begin();f_close(&mpe_files[handle-1]);mpe_storage_end();mpe_file_used[handle-1]=0;}
static s32 mpe_file_op(u32 op,u32 handle,u32 value,const char *path,const char *destination){
    (void)value;
    if(op==0){if(handle<1||handle>4||!mpe_file_used[handle-1])return -1;mpe_storage_begin();FRESULT r=f_sync(&mpe_files[handle-1]);mpe_storage_end();return r==FR_OK?0:-1;}
    if(op==3){mpe_close(handle);return 0;}
    /* Space returns free 512-byte sectors; the SCI adapter fills VmFsRequest.
     * Saturate before multiplying so large FAT volumes remain positive. */
    if(op==8){
        if(!mpe_path(path))return -1;
        DWORD clusters=0;FATFS *volume=0;mpe_storage_begin();FRESULT r=f_getfree("",&clusters,&volume);mpe_storage_end();
        if(r!=FR_OK||!volume||!volume->csize)return -1;
        return clusters>0x7fffffffu/volume->csize?0x7fffffff:(s32)(clusters*volume->csize);
    }
    bool sci=mpe_package_open&&mpe_package_is_sci();
    bool save_parent=op==4&&path&&(!mpe_package_open||(!mpe_package_is_doom()&&!mpe_package_is_desktop()))&&(!strcmp(path,"/VMS")||!strcmp(path,sci?"/VMS/SCI0VM":"/VMS/SCUMMVM")||!strcmp(path,sci?"/VMS/SCI0VM/SAVES":"/VMS/SCUMMVM/SAVES"));
    if((!save_parent&&!mpe_write_path(path))||(op==7&&!mpe_write_path(destination)))return -1;
    mpe_storage_begin();FRESULT r=FR_INVALID_PARAMETER;
    if(op==4)r=f_mkdir(path);else if(op==6)r=f_unlink(path);else if(op==7)r=f_rename(path,destination);
    mpe_storage_end();return r==FR_OK?0:-1;
}
static u32 mpe_video_busy(void){mpe_upload_observe();mpe_dma_service();return mpe_picture_pending;}
static u32 mpe_video_submit(const u8 *data,u32 bytes){
    if(mpe_picture_pending||bytes<14||bytes>KFM_FRAME_BYTES)return 0;
    uintptr_t address=(uintptr_t)data;
    if(address<mpe_module_data_base||address>mpe_module_data_end-bytes)return 0;
    if(!mpe_picture_valid(data,bytes)){mpe_error(0xeb,bytes);return 0;}
    mpe_picture=data;mpe_picture_bytes=bytes;mpe_metrics[MPE_PACKET_BYTES]=bytes;mpe_picture_started=mpe_micros();mpe_regs[6]++;mpe_dma_prepare();mpe_regs[0x16]=1;COMPILER_BARRIER();mpe_picture_pending=1;mpe_regs[5]=1;return 1;
}
static void mpe_sid(const u8 *data){
    mpe_regs[0x20]++;COMPILER_BARRIER();for(unsigned i=0;i<26;i++)mpe_regs[0x21+i]=data[i];COMPILER_BARRIER();mpe_regs[0x20]++;
}
__attribute__((section(".flash"),noinline)) static s32 mpe_desktop_sid(const u8 *data,u32 chips){
    if(!data||chips<1||chips>2)return -2;
    // Desktop receiver has its own layout; stock game sound is untouched.
    mpe_regs[0x20]++;COMPILER_BARRIER();mpe_regs[0x21]=chips;
    for(unsigned i=0;i<chips*26;i++)mpe_regs[0x22+i]=data[i];
    COMPILER_BARRIER();mpe_regs[0x20]++;return 0;
}
static const KfmPlatform mpe_platform={KFM_ABI,sizeof(KfmPlatform),mpe_micros,mpe_open,mpe_read,mpe_write,mpe_close,mpe_file_op,mpe_input,mpe_video_busy,mpe_video_submit,mpe_sid,mpe_error,mpe_video_standard,mpe_loading,mpe_metric,mpe_diagnostic};
#include "mpe_desktop.c"
static bool mpe_requested(void){return cfg_file.boot_type==CFG_MPE;}
static void mpe_run(void){
    /* The upstream PRG loader executes its final trampoline in IO2 RAM.
     * Wait for our RAM-resident client before replacing that handler. */
    mpe_clock_start();u32 start=mpe_micros();
    volatile u8 *request=crt_ram_buf+0xf0;
    while(request[0]!='K'||request[1]!='F'||request[2]!='M'||request[3]!='1'||request[4]!=0xa5){if(mpe_micros()-start>5000000u)return;}
    memset((void*)mpe_regs,0,sizeof mpe_regs);memcpy((void*)mpe_regs,"KFM1",4);mpe_regs[4]=1;
    mpe_regs[0x0e]=KFM_ABI;mpe_regs[0x0f]=KFM_PROTOTYPE;
    mpe_regs[0x17]=1; /* P23 classic bitmap packets and independent banks. */
    mpe_expected_init();
    usb_disable();mpe_storage_takeover();
    crt_buf_invalidate();
    /* Filesystem remains mounted; the full AXI cartridge buffer becomes the
     * code/data/guest arena only after all cartridge mappings are removed. */
    FIL f,*module_file=&f;UINT got=0;KfmHeader h;mpe_storage_begin();
    FRESULT result=FR_OK;u32 size=0;
    if(mpe_package_open){
        const KfpHeader *p=&mpe_package.header;module_file=&mpe_package_file;size=p->module_bytes;
        if(!kfp_verify(&mpe_package,p->module_offset,p->module_bytes,p->module_crc)){mpe_storage_end();mpe_error(0xe3,0);return;}
        result=f_lseek(module_file,p->module_offset);
    }else{result=f_open(&f,"/MPE/MONKEY.KFM",FA_READ);if(result==FR_OK)size=(u32)f_size(&f);}
    if(result!=FR_OK){mpe_storage_end();mpe_error(0xe0,result);return;}
    result=f_read(module_file,&h,sizeof h,&got);
    if(result!=FR_OK||got!=sizeof h||!kfm_header_valid(&h,size)){if(!mpe_package_open)f_close(&f);mpe_storage_end();mpe_error(0xe1,size);return;}
    if(mpe_package_open?!kfp_module_matches(&mpe_package.header,&h):h.reserved[0]!=0){if(!mpe_package_open)f_close(&f);mpe_storage_end();mpe_error(0xe1,h.reserved[0]);return;}
    mpe_module_data_base=h.data_base;
    mpe_module_code_end=KFM_CODE_BASE+h.code_bytes;
    mpe_module_data_end=h.reserved[0]==KFM_DOOM_PROFILE?KFM_DOOM_GUEST_BASE:KFM_GUEST_BASE;
    const u32 data_offset=h.data_base-KFM_CODE_BASE;
    result=f_read(module_file,crt_buf,h.code_bytes,&got);
    if(result!=FR_OK||got!=h.code_bytes){if(!mpe_package_open)f_close(&f);mpe_storage_end();mpe_error(0xe2,got);return;}
    result=f_read(module_file,crt_buf+data_offset,h.data_bytes,&got);if(!mpe_package_open)f_close(&f);mpe_storage_end();
    if(result!=FR_OK||got!=h.data_bytes){mpe_error(0xe2,got);return;}
    /* CRC covers concatenated code and data, independent of the RAM gap. */
    u32 crc=~0u;for(unsigned segment=0;segment<2;segment++){const u8 *p=crt_buf+(segment?data_offset:0);u32 n=segment?h.data_bytes:h.code_bytes;while(n--){crc^=*p++;for(unsigned b=0;b<8;b++)crc=(crc>>1)^((0u-(crc&1))&0xedb88320u);}}
    if(~crc!=h.payload_crc){mpe_error(0xe3,~crc);return;}
    memset(crt_buf+data_offset+h.data_bytes,0,h.bss_bytes);
    SCB_CleanDCache();SCB_InvalidateICache();__DSB();__ISB();
    /* A single .MPE copied to a fresh card needs no prepared save folders. */
    if(!mpe_package_open||(!mpe_package_is_doom()&&!mpe_package_is_desktop())){bool sci=mpe_package_open&&mpe_package_is_sci();mpe_storage_begin();f_mkdir("/VMS");f_mkdir(sci?"/VMS/SCI0VM":"/VMS/SCUMMVM");f_mkdir(sci?"/VMS/SCI0VM/SAVES":"/VMS/SCUMMVM/SAVES");mpe_storage_end();}
    bool desktop=mpe_package_open&&mpe_package_is_desktop();if(desktop){hos_boot_remember();hos_settings_load();}
    mpe_desktop_input=desktop;
    mpe_regs[4]=2;((void(*)(const KfmPlatform*))h.entry)(desktop?&hos_platform.base:&mpe_platform);mpe_error(0xe4,0);
}
#endif
