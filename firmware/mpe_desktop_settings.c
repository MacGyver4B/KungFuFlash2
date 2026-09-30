/* Native KFF settings, exposed without entering the text launcher. Labels stay
 * in flash. GET has no SD traffic; SET updates RAM, SAVE alone writes the card. */
static const char hos_setting_labels[][24] __attribute__((section(".flash.settings")))={
    "Persist BASIC selection","RAM expansion (REU)","Autostart disk image","Emulated disk device","C64 timing offset",
    "USB storage","IEC drive browsing","Clock / NTP","MIDI / network","Mouse / joystick ports","Joystick cursor speed"
};
static const char hos_setting_unavailable[][88] __attribute__((section(".flash.settings")))={
    "USB connects KFF2 to a PC. This firmware cannot mount a USB storage device.",
    "This KFF2 firmware has no bridge for browsing physical IEC drives.",
    "KFF2 has no real-time clock or network time service.",
    "KFF2 has no MIDI interface or network service. Native programs can use C64 SID."
};
static const u8 hos_setting_categories[] __attribute__((section(".flash.settings")))={
    HOS_SETTINGS_STARTUP,HOS_SETTINGS_SYSTEM,HOS_SETTINGS_STORAGE,HOS_SETTINGS_STORAGE,HOS_SETTINGS_ADVANCED,
    HOS_SETTINGS_STORAGE,HOS_SETTINGS_STORAGE,HOS_SETTINGS_CLOCK,HOS_SETTINGS_NETWORK,HOS_SETTINGS_INPUT,HOS_SETTINGS_INPUT
};
static const char hos_input_names[][32] __attribute__((section(".flash.settings")))={"Mouse 1 / Joystick 2","Joystick 1 / Mouse 2","Two joysticks"};
typedef struct {u32 magic;u16 version;u8 layout,speed;u32 crc;} HosInputConfig;
static u8 hos_input_layout,hos_joy_speed=4;
__attribute__((section(".flash"),noinline)) static void hos_settings_load(void){
    HosInputConfig input;FIL file;UINT bytes=0;FRESULT result;
    hos_input_layout=0;hos_joy_speed=4;mpe_storage_begin();result=f_open(&file,"/.HOSGUI.cfg",FA_READ);
    if(result==FR_OK){
        if(f_size(&file)!=sizeof input)result=FR_INVALID_OBJECT;
        else result=f_read(&file,&input,sizeof input,&bytes);
        FRESULT closed=f_close(&file);if(result==FR_OK)result=closed;
    }
    mpe_storage_end();
    if(result==FR_OK&&bytes==sizeof input&&input.magic==0x31494748u&&input.version==1&&input.layout<3&&input.speed>=1&&input.speed<=15&&input.crc==kfm_crc(&input,offsetof(HosInputConfig,crc))){hos_input_layout=input.layout;hos_joy_speed=input.speed;}
    /* Dedicated desktop register; IO1 is reserved for Prism checksum data. */
    mpe_regs[0x1d]=0xa0|hos_input_layout;
}
__attribute__((section(".flash"),noinline)) static s32 hos_setting_save(void){
    /* Preserve the old native startup file/path, even when root HAMSTEROS.MPE
     * temporarily selected the desktop at boot. Never save that transient CFG. */
    CFG_FILE saved;FIL file;UINT bytes=0;FRESULT result;
    mpe_storage_begin();result=f_open(&file,CFG_FILENAME,FA_READ);
    if(result==FR_OK){
        if(f_size(&file)!=sizeof saved)result=FR_INVALID_OBJECT;
        else result=f_read(&file,&saved,sizeof saved,&bytes);
        FRESULT closed=f_close(&file);if(result==FR_OK)result=closed;
        if(result==FR_OK&&(bytes!=sizeof saved||memcmp(saved.signature,CFG_SIGNATURE,sizeof saved.signature)))result=FR_INVALID_OBJECT;
    }else if(result==FR_NO_FILE||result==FR_NO_PATH){
        memset(&saved,0,sizeof saved);memcpy(saved.signature,CFG_SIGNATURE,sizeof saved.signature);result=FR_OK;
    }
    mpe_storage_end();if(result!=FR_OK)return -1;
    saved.flags=cfg_file.flags;saved.phi2_offset=cfg_file.phi2_offset;
    s32 answer=hos_write_atomic(CFG_FILENAME,&saved,sizeof saved);if(answer)return answer;
    HosInputConfig input={0x31494748u,1,hos_input_layout,hos_joy_speed,0};input.crc=kfm_crc(&input,offsetof(HosInputConfig,crc));
    return hos_write_atomic("/.HOSGUI.cfg",&input,sizeof input);
}
__attribute__((section(".flash"),noinline)) static s32 hos_setting(u16 id,s32 operation,HosSetting *value){
    if(!mpe_package_is_desktop())return -2;
    if(operation==HOS_SETTING_SAVE){if(id!=0xffff||hos_copy.phase)return -2;return hos_setting_save();}
    if(id>=sizeof hos_setting_categories)return -4;
    if(!value)return -1;
    if(operation==HOS_SETTING_SET){
        if((id>=5&&id<9)||hos_copy.phase)return -2;
        const s32 n=value->number;
        if((id<3&&(n<0||n>1))||(id==3&&(n<8||n>15))||(id==4&&(n< -30||n>30))||(id==9&&(n<0||n>2))||(id==10&&(n<1||n>15)))return -3;
        if(id<3){const u8 mask=id==0?CFG_FLAG_NO_PERSIST:id==1?CFG_FLAG_REU_DISABLED:CFG_FLAG_AUTOSTART_D64;
            if((id==2)==(n!=0))cfg_file.flags|=mask;else cfg_file.flags&=(u8)~mask;
        }else if(id==3)set_device_number(&cfg_file.flags,(u8)n);
        else if(id==4)cfg_file.phi2_offset=(s8)n;
        else if(id==9){hos_input_layout=(u8)n;mpe_regs[0x1d]=0xa0|hos_input_layout;}
        else hos_joy_speed=(u8)n;
        if(hos_boot_valid()){hos_boot.desktop.flags=cfg_file.flags;hos_boot.desktop.phi2_offset=cfg_file.phi2_offset;hos_boot_seal(hos_boot.action);}
    }else if(operation!=HOS_SETTING_GET&&operation!=HOS_SETTING_DESCRIBE)return -2;
    memset(value,0,sizeof *value);memcpy(value->label,hos_setting_labels[id],sizeof value->label);value->category=hos_setting_categories[id];
    if(id>=5&&id<9){value->flags=HOS_SETTING_READONLY|HOS_SETTING_UNAVAILABLE;strcpy(value->value,hos_setting_unavailable[id-5]);return 0;}
    if(id==9){value->flags=HOS_SETTING_CHOICE;value->number=hos_input_layout;value->max=2;strcpy(value->value,hos_input_names[hos_input_layout]);return 0;}
    if(id==10){value->flags=HOS_SETTING_NUMBER;value->number=hos_joy_speed;value->min=1;value->max=15;sprint(value->value,"%d",value->number);return 0;}
    if(id<3){value->flags=HOS_SETTING_BOOL;value->max=1;
        value->number=id==0?!(cfg_file.flags&CFG_FLAG_NO_PERSIST):id==1?!(cfg_file.flags&CFG_FLAG_REU_DISABLED):!!(cfg_file.flags&CFG_FLAG_AUTOSTART_D64);
        strcpy(value->value,value->number?"Enabled":"Disabled");
    }else{value->flags=HOS_SETTING_NUMBER;
        if(id==3){value->min=8;value->max=15;value->number=get_device_number(cfg_file.flags);}
        else{value->min=-30;value->max=30;value->number=cfg_file.phi2_offset;value->flags|=HOS_SETTING_RESTART;}
        sprint(value->value,"%d",value->number);
    }return 0;
}
