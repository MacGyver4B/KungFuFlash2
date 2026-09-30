/* Confirmed GUI updates use the stock programmer after leaving the module.
 * No module is loaded while crt_buf contains the image to be programmed. */
#include "mpe_desktop_update.h"
#ifndef HOS_UPDATE_TEST
#include "mpe_desktop_update_screen.h"
/* A small cartridge copies itself to C64 RAM and paints a bitmap. Its ACK is
 * issued from RAM. Bus service can then stop for the entire flash operation. */
__attribute__((section(".flash"),noinline)) static bool hos_update_screen(bool failed){
    if(hos_boot_valid())cfg_file.phi2_offset=hos_boot.desktop.phi2_offset;
    cfg_file.boot_type=CFG_NONE;
    c64_disable();memset(dat_buf,0,16384);
    const volatile u8 *source=hos_update_screen_rom;
    for(unsigned i=0;i<sizeof hos_update_screen_rom;i++)dat_buf[i]=source[i];
    dat_buf[HOS_UPDATE_SCREEN_FAILED]=failed?1:0;
    if(failed){
        static const u8 message[]={21,16,4,1,20,5,32,14,15,20,32,1,16,16,12,9,5,4};
        memset(dat_buf+HOS_UPDATE_SCREEN_MESSAGE,32,HOS_UPDATE_SCREEN_MESSAGE_BYTES);
        memcpy(dat_buf+HOS_UPDATE_SCREEN_MESSAGE,message,sizeof message);
    }
    dat_buf[0x3ffc]=0;dat_buf[0x3ffd]=0x80;
    crt_ptr=dat_buf;kff_init();C64_INSTALL_HANDLER(kff_handler);c64_enable();
    unsigned wait=0;while(KFF_COMMAND!=0xa5){if(++wait>2000){c64_disable();return false;}delay_ms(1);}
    __disable_irq();C64_INTERFACE_DISABLE();C64_DATA_INPUT();C64_CRT_CONTROL(CRT_PORT_NONE);__enable_irq();
    return true;
}
/* This function and everything it calls after the first erase executes from
 * ITCM. It must never return to a .flash function or the former module. */
__attribute__((section(".text"),noinline)) static void hos_update_progress(u8 percent){
    const u8 record[4]={0x48,2,percent,(u8)(2^percent^0xa5)};
    __disable_irq();
    // Use the same calibrated CPU phase as the normal cartridge handler.
    // Only IO1 progress reads are served, between completed flash sectors.
    for(u32 cycles=0;cycles<30000;cycles++){
        TIM1->SR=0;
        const u32 began=DWT->CYCCNT;
        while(!(TIM1->SR&TIM_SR_CC3IF))if(DWT->CYCCNT-began>1000000u)goto done;
        DWT->CYCCNT=TIM1->CNT;
        const u32 high=DWT->COMP0;WAIT_UNTIL(high);
        const u32 addr=C64_ADDR_READ(),control=C64_CONTROL_READ();
        if((control&C64_WRITE)&&!(control&C64_IO1)&&addr>=0xdee0&&addr<=0xdee3){
            C64_DATA_WRITE(record[addr&3]);
            const u32 low=DWT->COMP1;WAIT_UNTIL(low);C64_DATA_INPUT();
        }
    }
done:
    C64_DATA_INPUT();__enable_irq();
}
__attribute__((section(".text"),noinline,noreturn)) static void hos_update_commit(void){
    hos_update_progress(0);
    for(u32 sector=0;sector<16;sector++){
        led_toggle();
        u32 offset=8*1024*sector;
        flash_sector_program(sector,(u8*)FLASH_BASE+offset,crt_buf+offset,8*1024);
        hos_update_progress((sector+1)*100/16);
    }
    system_restart();
}
#endif
/* 0 = no request, 1 = rejected safely; success resets and cannot return. */
__attribute__((section(".flash"),noinline)) static int hos_update_apply(void){
    bool valid=hos_update_pending();hos_update_record.magic=0;__DSB();
    if(!valid)return 0;
    FIL file;FILINFO info;char name[24];
    if(f_stat(hos_update_record.path,&info)!=FR_OK||(info.fattrib&AM_DIR)||info.fsize!=UPD_FILE_SIZE)return 1;
    if(f_open(&file,hos_update_record.path,FA_READ)!=FR_OK)return 1;
    if(f_size(&file)!=UPD_FILE_SIZE){f_close(&file);return 1;}
    bool loaded=upd_load(&file,name);FRESULT closed=f_close(&file);
    if(!loaded||closed!=FR_OK||kfm_crc(crt_buf,UPD_FILE_SIZE)!=hos_update_record.crc)return 1;
    /* Stock upd_load's 20-byte display name truncates Hnn's last digit. Read
     * a complete name here, then require the exact version the GUI offered. */
    /* The cartridge stores exactly 20 PETSCII bytes, with code immediately
     * afterward, so do not read past that fixed-width field. */
    convert_to_ascii(name,crt_buf+UPD_FILE_VER,21);
    if(memcmp(name,"Kung Fu Flash v",15))return 1;
    /* Compare only the five version bytes; the path also contains .upd. */
    if(memcmp(name+15,hos_update_record.path+14,5)||name[20])return 1;
    const u32 *vectors=(const u32*)crt_buf;
    if(vectors[0]!=0x20020000u||!(vectors[1]&1u)||vectors[1]<0x08000001u||vectors[1]>=0x08018000u)return 1;
    /* Keep the desktop return record; do not save a menu or firmware filename. */
    invalidate_menu_signature();hos_update_commit();
    return 1;
}
__attribute__((section(".flash"),noinline)) static void hos_update_boot(void){
    if(!hos_update_pending())return;
    if(!hos_update_screen(false)){hos_update_record.magic=0;return;}
    /* Keep the graphical panel if the confirmed card was removed at reset. */
    while(!mount_sd_card())delay_ms(1000);
    if(hos_update_apply()>0){hos_update_screen(true);delay_ms(2000);}
    c64_disable();
}
