/* SPDX-License-Identifier: MIT
 * Live device 8/9 I/O uses a bounded C64 KERNAL worker. The 4 KiB immutable
 * staging image lives in spare AHB SRAM, with one DTCM page exposed at a time.
 * DFED acknowledges a page only after foreground has finished copying it.
 * DF EF = 0 is the receiver-restored acknowledgement, not just an I/O result.
 */
static u8 hos_iec_overlay[4096] __attribute__((section(".sram2"),aligned(32)));

__attribute__((section(".flash"),noinline)) static bool hos_iec_region(const void *data,u32 bytes,bool code){
    uintptr_t p=(uintptr_t)data;
    if(p>=mpe_module_data_base&&p<=mpe_module_data_end&&bytes<=mpe_module_data_end-p)return true;
    return code&&p>=KFM_CODE_BASE&&p<=mpe_module_code_end&&bytes<=mpe_module_code_end-p;
}

__attribute__((section(".flash"),noinline)) static void hos_iec_restore(void){
    /* The overlay replaced the receiver and raster table and used screen RAM
     * for its diagnostics. Both picture banks need complete cold uploads. */
    mpe_map_valid[0]=mpe_map_valid[1]=mpe_displayed=mpe_displayed_bitmap=false;
    mpe_c64_verified=false;mpe_expected=0;mpe_expected_bytes=0;
    mpe_regs[0x16]=mpe_regs[0x19]=mpe_regs[0x1f]=mpe_regs[0x8c]=0;
    mpe_regs[0x8b]=255;mpe_expected_init();
    mpe_queue_out=mpe_queue_in;
}

__attribute__((section(".flash"),noinline)) static s32 hos_desktop_iec(KfmDesktopIECRequest *request,const u8 *overlay,u32 bytes){
    if(!mpe_package_is_desktop()||!request||
       !hos_iec_region(request,sizeof *request,false)||request->bytes!=sizeof *request||
       request->operation<1||request->operation>3||request->device<8||request->device>9||
       request->name_bytes>32||request->offset>65535||bytes!=sizeof hos_iec_overlay||
       !overlay||!hos_iec_region(overlay,bytes,true))return -2;
    if(request->operation==3&&(!request->name_bytes||request->name_bytes>16||!hos_boot_valid()))return -2;
    if(mpe_iec_phase||mpe_picture_pending||mpe_dma_active||!mpe_storage_idle()||hos_copy.phase||mpe_regs[8])return -5;

    memcpy(hos_iec_overlay,overlay,sizeof hos_iec_overlay);
    memset((void *)mpe_iec_mailbox,0,sizeof mpe_iec_mailbox);
    mpe_iec_mailbox[0]=(u8)request->operation;mpe_iec_mailbox[1]=request->device;
    mpe_iec_mailbox[2]=(u8)request->offset;mpe_iec_mailbox[3]=(u8)(request->offset>>8);
    mpe_iec_mailbox[4]=request->name_bytes;
    for(u32 i=0;i<request->name_bytes;i++)mpe_iec_mailbox[5+i]=request->name[i];
    request->count=request->more=0;
    memset(request->entries,0,sizeof request->entries);
    mpe_iec_mailbox[0xef]=0xa7;mpe_iec_page=255;mpe_regs[0xed]=255;
    mpe_iec_phase=1;COMPILER_BARRIER();mpe_regs[0xef]=0xa7;
    u32 started=mpe_micros();bool cancelled=false,launching=false;
    for(;;){
        if(mpe_iec_phase==2&&mpe_iec_page<16){
            u8 page=mpe_iec_page;
            memcpy(mpe_expected_cache,hos_iec_overlay+256u*page,256);
            mpe_iec_page=255;COMPILER_BARRIER();mpe_regs[0xed]=page;
        }
        if(!mpe_iec_phase){
            u8 result=mpe_iec_mailbox[0xee];
            hos_iec_restore();
            if(cancelled||result!=1||mpe_iec_mailbox[0]>8||mpe_iec_mailbox[1]>1)return -1;
            request->count=mpe_iec_mailbox[0];request->more=mpe_iec_mailbox[1];
            for(u32 i=0;i<sizeof request->entries;i++)request->entries[i]=mpe_iec_mailbox[2+i];
            return 0;
        }
        if(!cancelled&&request->operation==3&&mpe_iec_phase==3){
            if(!launching&&mpe_iec_mailbox[0xee]==3){
                /* Keep the selected desktop available on a later reset. */
                hos_boot_seal(HOS_BOOT_DESKTOP);launching=true;
                COMPILER_BARRIER();mpe_iec_mailbox[0xef]=0xa8;
            }
            /* The native desktop must stop permanently after this result;
             * leave the mailbox selected for the resident PRG loader. */
            if(launching&&mpe_iec_mailbox[0xee]==4){special_button_desktop_enable(false);return 0;}
        }
        u32 elapsed=mpe_micros()-started;
        if(elapsed>=15000000u&&!cancelled){
            cancelled=true;COMPILER_BARRIER();mpe_iec_mailbox[0xef]=0;
        }
        if(elapsed>=16000000u){
            /* Never run the renderer against an unrestored C64 receiver.
             * The worker's own NMI watchdog normally unwinds much earlier. */
            mpe_error(0xf2,((u32)mpe_iec_phase<<16)|((u32)mpe_iec_mailbox[0xe0]<<8)|mpe_iec_mailbox[0xee]);
            for(;;)COMPILER_BARRIER();
        }
    }
}
