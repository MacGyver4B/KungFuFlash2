/* SPDX-License-Identifier: MIT
 * Exercise the actual foreground callback and bus handlers with a scripted
 * C64 peer. The C64 KERNAL, IRQ electrical timing and real drives are not
 * emulated here; the assembler/VICE worker checks complement this test. */
#include <stdio.h>
#include <setjmp.h>
#include "helpers/mpe-dma-host.h"
#include "../include/kff_desktop.h"
typedef int32_t s32;
static uintptr_t mpe_module_data_base,mpe_module_data_end,mpe_module_code_end;
static bool test_desktop=true,test_boot=true;
static unsigned test_sealed;
static unsigned test_special_disabled;
static void special_button_desktop_enable(bool enabled){assert(!enabled);test_special_disabled++;}
static struct {u8 phase;} hos_copy;
enum {HOS_BOOT_DESKTOP=2};
static bool mpe_package_is_desktop(void){return test_desktop;}
static bool hos_boot_valid(void){return test_boot;}
static void hos_boot_seal(u32 action){assert(action==HOS_BOOT_DESKTOP);test_sealed++;}
#include "../../firmware/mpe_desktop_iec.c"

static struct {KfmDesktopIECRequest request;u8 overlay[4096];} module;
enum {PEER_OK,PEER_ERROR,PEER_BAD_COUNT,PEER_BAD_MORE,PEER_CANCEL,PEER_FATAL,PEER_LAUNCH};
static unsigned peer_mode,peer_page,peer_steps,peer_done,peer_phase3;
static u32 peer_started;
static bool peer_saw_cancel,peer_saw_launch;
static jmp_buf fatal_jump;
static u8 read_io1(unsigned at){
    assert(mpe_read_handler(C64_IO2,0xde00+at));
    u8 value=(u8)test_data;test_data_output=false;return value;
}
static void write_io1(unsigned at,unsigned value){mpe_write_handler(C64_IO2,0xde00+at,value);}
static void write_io2(unsigned at,unsigned value){mpe_write_handler(C64_IO1,0xdf00+at,value);}
static void fatal_escape(void){
    if(mpe_regs[8]==0xf2)longjmp(fatal_jump,1);
    test_barrier_interrupt=fatal_escape;
}
static void peer_finish(unsigned result){
    write_io1(0xef,0);write_io1(0xee,result);peer_done=1;
}
static void peer_tick(void){
    test_clock+=100000;peer_steps++;
    assert(peer_steps<300);
    if(mpe_iec_phase==1){
        assert(mpe_regs[0xef]==0xa7);
        write_io2(0xef,2);assert(mpe_iec_phase==2);
        write_io2(0xed,0);assert(mpe_regs[0xed]==255);
        peer_page=0;return;
    }
    if(mpe_iec_phase==2){
        assert(mpe_regs[0xed]==peer_page);
        for(unsigned i=0;i<256;i++)assert(read_io1(i)==module.overlay[256*peer_page+i]);
        /* Request a new page only after ACK; it is not published by IRQ. */
        if(++peer_page<16){
            write_io2(0xed,peer_page);assert(mpe_regs[0xed]==255);
        }else{
            write_io2(0xef,3);assert(mpe_iec_phase==3&&mpe_io1_window==mpe_iec_mailbox);
            assert(read_io1(0)==module.request.operation&&read_io1(1)==module.request.device);
            assert(read_io1(2)==(u8)module.request.offset&&read_io1(3)==(u8)(module.request.offset>>8));
            assert(read_io1(4)==module.request.name_bytes);
            for(unsigned i=0;i<module.request.name_bytes;i++)assert(read_io1(5+i)==module.request.name[i]);
        }
        return;
    }
    assert(mpe_iec_phase==3);peer_phase3++;
    if(peer_done){
        /* A result is insufficient: firmware must await restored receiver. */
        assert(peer_done++==1);write_io2(0xef,0);assert(!mpe_iec_phase);return;
    }
    if(peer_mode==PEER_CANCEL||peer_mode==PEER_FATAL){
        if(!read_io1(0xef)){
            peer_saw_cancel=true;
            if(peer_mode==PEER_CANCEL){peer_finish(2);return;}
        }
        if(peer_mode==PEER_FATAL&&peer_saw_cancel&&test_clock-peer_started>=16000000u)test_barrier_interrupt=fatal_escape;
        return;
    }
    if(peer_mode==PEER_LAUNCH){
        if(read_io1(0xef)==0xa8){
            assert(test_sealed==1);peer_saw_launch=true;write_io1(0xee,4);
        }else write_io1(0xee,3);
        return;
    }
    if(peer_mode==PEER_ERROR){write_io1(0,5);peer_finish(2);return;}
    write_io1(0,peer_mode==PEER_BAD_COUNT?9:2);write_io1(1,peer_mode==PEER_BAD_MORE?2:1);
    for(unsigned i=0;i<160;i++)write_io1(2+i,i*7+3);
    peer_finish(1);
}
static void reset(unsigned mode){
    test_mpe_reset();memset(&module,0,sizeof module);
    mpe_module_data_base=(uintptr_t)&module;mpe_module_data_end=(uintptr_t)(&module+1);
    mpe_module_code_end=KFM_CODE_BASE+0x10000;
    module.request.bytes=sizeof module.request;module.request.operation=1;
    module.request.device=8;module.request.offset=0x1234;
    for(unsigned i=0;i<4096;i++)module.overlay[i]=(u8)(i*17+i/256);
    test_desktop=test_boot=true;hos_copy.phase=0;test_sealed=test_special_disabled=0;
    peer_mode=mode;peer_page=peer_steps=peer_done=peer_phase3=0;
    peer_saw_cancel=peer_saw_launch=false;peer_started=test_clock;
}
static s32 call(void){return hos_desktop_iec(&module.request,module.overlay,sizeof module.overlay);}
static void assert_restored(void){
    assert(!mpe_iec_phase&&mpe_io1_window==mpe_expected_cache&&!mpe_regs[0xef]);
    assert(!mpe_map_valid[0]&&!mpe_map_valid[1]&&!mpe_displayed&&!mpe_displayed_bitmap);
    assert(!mpe_expected&&!mpe_expected_bytes&&!mpe_c64_verified&&mpe_queue_out==mpe_queue_in);
    assert(!mpe_regs[0x16]&&!mpe_regs[0x19]&&!mpe_regs[0x1f]);
    for(unsigned i=0;i<256;i++)assert(read_io1(i)==(i<128?255:(u8)((i-128)*73+37)));
    assert(peer_done==2&&peer_phase3>=2);
}
int main(void){
    _Static_assert(sizeof(KfmDesktopIECRequest)==208,"IEC ABI layout changed");
    reset(PEER_OK);
    assert(!hos_iec_region((const void *)(KFM_CODE_BASE-1),1,true));
    assert(hos_iec_region((const void *)KFM_CODE_BASE,4096,true));
    assert(!hos_iec_region((const void *)(KFM_CODE_BASE+0xffff),2,true));
    assert(!hos_iec_region((const void *)KFM_CODE_BASE,1,false));
    assert(hos_desktop_iec(0,module.overlay,4096)==-2);
    assert(hos_desktop_iec((void *)1,module.overlay,4096)==-2);
    assert(hos_desktop_iec(&module.request,0,4096)==-2);
    assert(hos_desktop_iec(&module.request,module.overlay,4095)==-2);
    assert(hos_desktop_iec(&module.request,module.overlay+1,4096)==-2);
    test_desktop=false;assert(call()==-2);test_desktop=true;
    module.request.bytes--;assert(call()==-2);module.request.bytes++;
    for(unsigned op=0;op<17;op++)if(op<1||op>3){module.request.operation=op;assert(call()==-2);}
    module.request.operation=1;
    for(unsigned dev=0;dev<256;dev++)if(dev!=8&&dev!=9){module.request.device=dev;assert(call()==-2);}
    module.request.device=8;module.request.name_bytes=33;assert(call()==-2);module.request.name_bytes=0;
    module.request.offset=65536;assert(call()==-2);module.request.offset=0;
    module.request.operation=3;assert(call()==-2);module.request.name_bytes=17;assert(call()==-2);
    module.request.name_bytes=1;test_boot=false;assert(call()==-2);test_boot=true;module.request.operation=1;
    mpe_picture_pending=1;assert(call()==-5);mpe_picture_pending=0;
    mpe_dma_active=1;assert(call()==-5);mpe_dma_active=0;
    test_storage_busy=true;assert(call()==-5);test_storage_busy=false;
    hos_copy.phase=1;assert(call()==-5);hos_copy.phase=0;
    mpe_iec_phase=1;assert(call()==-5);mpe_iec_phase=0;
    mpe_regs[8]=1;assert(call()==-5);mpe_regs[8]=0;
    assert(!peer_steps&&!mpe_regs[0xef]);

    /* No unarmed control write or ordinary IO1 write can expose the worker. */
    for(unsigned i=0;i<256;i++)write_io1(i,123);
    for(unsigned i=0;i<256;i++)assert(!mpe_iec_mailbox[i]);
    write_io2(0xef,2);write_io2(0xef,3);write_io2(0xed,0);assert(!mpe_iec_phase);
    mpe_iec_phase=1;write_io2(0xef,3);assert(mpe_iec_phase==1);
    write_io2(0xef,2);mpe_regs[0xed]=255;write_io2(0xef,3);assert(mpe_iec_phase==2);
    write_io2(0xed,16);assert(mpe_regs[0xed]==255);write_io1(0,99);assert(!mpe_iec_mailbox[0]);
    mpe_regs[0xed]=15;write_io2(0xef,3);write_io1(0,0x1a5);assert(read_io1(0)==0xa5);
    mpe_write_handler(C64_IO1|C64_IO2,0xde00,123);assert(read_io1(0)==0xa5);
    mpe_regs[0]=42;assert(mpe_read_handler(C64_IO1,0xdf00)&&test_data==42);test_data_output=false;
    write_io2(0xef,0);assert(!mpe_iec_phase&&mpe_io1_window==mpe_expected_cache);

    for(unsigned mode=PEER_OK;mode<=PEER_CANCEL;mode++){
        reset(mode);module.request.device=9;module.request.name_bytes=3;memcpy(module.request.name,"CD:",3);
        mpe_map_valid[0]=mpe_map_valid[1]=mpe_displayed=mpe_displayed_bitmap=mpe_c64_verified=true;
        mpe_expected=module.overlay;mpe_expected_bytes=128;mpe_queue_in=8;mpe_queue_out=2;
        mpe_regs[0x16]=mpe_regs[0x19]=mpe_regs[0x1f]=2;
        /* Verify timeout arithmetic across the 32-bit microsecond wrap. */
        test_clock=0xfff00000u;peer_started=test_clock;test_micros_poll=peer_tick;
        assert(call()==(mode==PEER_OK?0:-1));test_micros_poll=0;
        assert_restored();
        if(mode==PEER_OK){assert(module.request.count==2&&module.request.more==1);for(unsigned i=0;i<160;i++)assert(module.request.entries[i]==(u8)(i*7+3));}
        else {assert(!module.request.count&&!module.request.more);if(mode==PEER_CANCEL)assert(peer_saw_cancel);}
    }
    reset(PEER_OK);module.request.operation=2;module.request.name_bytes=32;
    memset(module.request.name,'A',32);test_micros_poll=peer_tick;assert(!call());test_micros_poll=0;assert_restored();

    reset(PEER_LAUNCH);module.request.operation=3;module.request.name_bytes=4;memcpy(module.request.name,"GAME",4);
    test_micros_poll=peer_tick;assert(!call());test_micros_poll=0;
    assert(peer_saw_launch&&test_sealed==1&&test_special_disabled==1&&mpe_iec_phase==3&&mpe_io1_window==mpe_iec_mailbox);
    write_io1(0xef,0xaf);assert(read_io1(0xef)==0xaf); /* Loader failure remains observable. */

    reset(PEER_FATAL);test_micros_poll=peer_tick;
    if(!setjmp(fatal_jump)){call();assert(!"unrestored receiver returned to desktop");}
    test_micros_poll=0;test_barrier_interrupt=0;
    assert(peer_saw_cancel&&mpe_regs[8]==0xf2&&mpe_iec_phase==3);
    puts("PASS desktop IEC: ABI/request validation, code/data bounds, busy exclusion, all 16 page ACKs, DTCM IO1 isolation, receiver-restored result gate, cold map/cache reset, device errors, timeout cancellation across clock wrap, unrecovered timeout halt, launch handoff and reset intent");
    return 0;
}
