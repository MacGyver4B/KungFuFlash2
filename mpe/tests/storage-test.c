/* SPDX-License-Identifier: MIT
 * Execute actual SD driver and MPE storage transitions with fake registers.
 * Peripheral timing is simulated; this does not validate physical bus edges. */
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <setjmp.h>
#define CHECK(x) do {if(!(x)){fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#x);exit(1);}} while(0)
typedef uint8_t u8;typedef uint32_t u32;
#include "../../firmware/fatfs/ff.h"
#undef FAR
#undef LPTR
#include "../../firmware/stm32h7b0xx/cmsis/stm32h7b0xx.h"
static SDMMC_TypeDef sd;
static RCC_TypeDef rcc;
static TIM_TypeDef timer, bus_timer;
static u32 step=1, polls;
static bool irq=true, bus_on, dma, clock_on=true, ba=true, schedule=true;
static void (*handler)(void);
static u32 transitions, requests, phase_waits, error_code, error_detail;
static jmp_buf failure;
static bool expect_failure;
static volatile u8 mpe_regs[256];
static bool grant=true;
static unsigned grant_polls;
static bool cpu_storage_wait,release=true;
static unsigned release_polls;
static volatile u32 mpe_dma_active;
static bool live_read_irqs;
static unsigned read_irqs, picture_release_polls;
static void (*deadline_completion)(void);
static TIM_TypeDef *tick(void){
    timer.CNT+=step;CHECK(++polls<10000000);
    if(live_read_irqs&&clock_on&&schedule&&irq&&bus_on){read_irqs++;handler();}
    return &timer;
}
#undef SDMMC2
#undef RCC
#undef TIM2
#undef TIM1
#define SDMMC2 (&sd)
#define RCC (&rcc)
#define TIM2 tick()
#define TIM1 (&bus_timer)
#define __disable_irq() (irq=false)
#define __enable_irq() (irq=true)
#define __get_PRIMASK() (irq?0u:1u)
#define __set_PRIMASK(mask) (irq=!(mask))
#define __DSB() ((void)0)
#define __REV(x) __builtin_bswap32(x)
#define MODIFY_REG(r,mask,v) ((r)=((r)&~(mask))|(v))
#define FORCE_INLINE static inline
#define err(...) ((void)0)
#define wrn(...) ((void)0)
#define dbg(...) ((void)0)
static void delay_us(u32 n){timer.CNT+=n;}
static void timer_start_ms(u32 n){(void)n;}
/* Deliberately frozen SysTick: the independent deadline must still work. */
static bool timer_elapsed(void){return false;}
static void led_toggle(void){}
static bool c64_interface_active(void){return bus_on;}
#include "../../firmware/stm32h7b0xx/diskio.c"

static void control(u32 v);
static u32 mpe_micros(void);
static void mpe_error(u32 code,u32 detail){
    if(!error_code){error_code=code;error_detail=detail;}
    if(code==0xea){CHECK(expect_failure);longjmp(failure,1);}
}
#undef DWT
static struct {u32 COMP1,COMP2,CYCCNT;} dwt;
#define DWT (&dwt)
#define COMPILER_BARRIER() __asm__ volatile("" ::: "memory")
#define WAIT_UNTIL(v) do{phase_waits++;dwt.CYCCNT=(v);}while(0)
#define C64_DATA_INPUT() ((void)0)
#define C64_INSTALL_HANDLER(v) (handler=(v))
#define C64_DMA_HANDLER_ENABLE() (bus_on=true)
#define C64_HANDLER_ENABLE() (bus_on=true)
#define C64_INTERFACE_DISABLE() do{bus_on=false;bus_timer.SR=0;}while(0)
#define C64_DMA_LOW 1u
#define C64_DMA_HIGH 2u
#define CRT_PORT_NONE 4u
#define C64_WRITE 1u
#define C64_BA 2u
#define C64_CONTROL_READ() (ba?C64_BA:0)
#define EXPORT
#define C64_CRT_CONTROL(v) control(v)
#undef NVIC_ClearPendingIRQ
#define NVIC_ClearPendingIRQ(v) ((void)0)
#define C64_DMA_BUS_HANDLER(name) void name##_dma_handler(void){if(ba)name##_dma_bus_handler();}
static void c64_interface_enable_no_config(void){bus_on=irq=true;}
#ifndef MPE_STORAGE_TEST_SOURCE
#define MPE_STORAGE_TEST_SOURCE "../../firmware/mpe_storage.c"
#endif
#include MPE_STORAGE_TEST_SOURCE
void mpe_handler(void){mpe_storage_poll_irq((polls&1?0:C64_WRITE)|(ba?C64_BA:0));}
static void control(u32 v){
    if(v&C64_DMA_LOW){CHECK(bus_on&&dwt.CYCCNT==dwt.COMP2);CHECK(handler==mpe_storage_dma_handler&&!dma);dma=true;requests++;}
    /* Fatal recovery releases DMA under the interrupt mask; its EA is
     * checked separately even when it happens unexpectedly in a regression. */
    if(v&C64_DMA_HIGH){CHECK(bus_on&&!mpe_regs[7]);if(!expect_failure&&irq)CHECK(dma&&dwt.CYCCNT==dwt.COMP2);dma=false;transitions++;}
}
static u32 mpe_micros(void){
    tick();
    if(mpe_dma_active&&picture_release_polls){
        CHECK(mpe_storage_state==MPE_STORAGE_READING&&!sdmmc_mpe_guard);
        if(!--picture_release_polls)mpe_dma_active=0;
    }
    if(clock_on&&schedule&&irq&&bus_on&&!dma){
        if(cpu_storage_wait){
            if(!mpe_regs[7]&&release&&++release_polls%5==0){mpe_regs[0x15]=0;cpu_storage_wait=false;}
        }else if(mpe_storage_state==MPE_STORAGE_GRANT&&grant&&++grant_polls%5==0){
            mpe_regs[0x15]=1;cpu_storage_wait=true;
        }
    }
    if(clock_on){bus_timer.SR|=TIM_SR_CC4IF;if(schedule&&irq&&bus_on)handler();}
    /* Complete during the deadline's second clock read, after the caller's
     * while condition saw incomplete state and before it tests elapsed time. */
    if(deadline_completion&&polls==2)deadline_completion();
    return timer.CNT;
}
static void reset(void){
    memset(&sd,0,sizeof sd);memset(&rcc,0,sizeof rcc);memset(&timer,0,sizeof timer);
    sdmmc_mpe_guard=false;sdmmc_mpe_timed_out=false;sdmmc_mpe_timeout_stage=0;
    dstatus=0;card_type=CT_SD2|CT_BLOCK;step=10000;polls=0;irq=true;
    bus_on=true;dma=false;clock_on=true;ba=true;schedule=true;handler=mpe_handler;
    mpe_storage_state=MPE_STORAGE_IDLE;error_code=error_detail=0;expect_failure=false;
    mpe_storage_sync=0;mpe_storage_wrote=false;dwt.COMP2=78;bus_timer.CNT=0;
    memset((void*)mpe_regs,0,sizeof mpe_regs);mpe_regs[4]=2;mpe_regs[0x16]=1;
    grant=release=true;cpu_storage_wait=false;grant_polls=release_polls=0;mpe_storage_frame_hold=false;
    mpe_dma_active=0;live_read_irqs=false;read_irqs=picture_release_polls=0;
    deadline_completion=0;
}
static void complete_hold(void){CHECK(irq);mpe_storage_settle_handler();}
static void complete_resume(void){CHECK(irq);mpe_storage_resume_handler();}
static void complete_release(void){CHECK(irq);mpe_regs[0x15]=0;mpe_storage_poll_irq(C64_WRITE|C64_BA);}
static void complete_picture(void){CHECK(irq);mpe_dma_active=0;}
static void complete_cc4(void){CHECK(!irq);bus_timer.SR|=TIM_SR_CC4IF;}
static void deadline_race_cases(void){
    /* Actual completion handlers must win over an expired clock sample.
     * A failed final recheck still reports the original incomplete phase. */
    for(unsigned mode=0;mode<3;mode++){
        reset();schedule=clock_on=false;step=100001;
        mpe_storage_state=mode==0?MPE_STORAGE_WAIT:mode==1?MPE_STORAGE_RESUME:MPE_STORAGE_RELEASE;
        dma=mode<2;mpe_storage_sync=1;
        deadline_completion=mode==0?complete_hold:mode==1?complete_resume:complete_release;
        mpe_storage_wait(mode==0?MPE_STORAGE_HELD:MPE_STORAGE_IDLE);
        CHECK(!error_code&&irq&&polls==2);
        CHECK(mpe_storage_state==(mode==0?MPE_STORAGE_HELD:MPE_STORAGE_IDLE));
    }
    reset();schedule=clock_on=false;step=100001;mpe_dma_active=1;
    deadline_completion=complete_picture;
    CHECK(mpe_storage_read_begin());
    CHECK(polls==3&&!error_code&&irq&&sdmmc_mpe_guard&&!mpe_dma_active);
    mpe_storage_read_end(true);CHECK(mpe_storage_state==MPE_STORAGE_IDLE&&!sdmmc_mpe_guard);
    reset();schedule=clock_on=false;step=100001;deadline_completion=complete_cc4;
    mpe_storage_resume_irq();CHECK(polls==2&&!error_code&&irq&&bus_on&&!bus_timer.SR);
    for(unsigned mode=0;mode<3;mode++){
        reset();schedule=clock_on=false;step=100001;expect_failure=true;
        mpe_storage_state=MPE_STORAGE_GRANT;mpe_dma_active=mode==1;
        if(!setjmp(failure)){
            if(mode==0)mpe_storage_wait(MPE_STORAGE_HELD);
            else if(mode==1)mpe_storage_read_begin();
            else mpe_storage_resume_irq();
            CHECK(false);
        }
        CHECK(error_code==0xea&&error_detail==(mode==0?MPE_STORAGE_GRANT:mode==1?MPE_STORAGE_READING:MPE_STORAGE_RESUME));
        CHECK(polls==2&&irq&&bus_on&&!dma&&!sdmmc_mpe_guard);
    }
}
static void timeout_case(u32 status,u32 stage,bool write,bool ready){
    reset();mpe_storage_begin();CHECK(dma&&!bus_on&&irq&&sdmmc_mpe_guard);
    *(volatile u32*)&sd.STA=status;*(volatile u32*)&sd.RESP1=ready?0:0x100;
    u32 data[128]={0},response=0;
    bool ok=stage<=2?sdmmc_cmd_send(17,0,RESP_SHORT,&response):
            stage==3?sdmmc_check_ready():write?disk_write_imp((u8*)data,0,1):disk_read_imp((u8*)data,0,1);
    CHECK(!ok&&irq&&sdmmc_mpe_timed_out&&(sdmmc_mpe_timeout_stage==stage||(stage==3&&sdmmc_mpe_timeout_stage<=3)));
    stage=sdmmc_mpe_timeout_stage;
    CHECK(dstatus==STA_NOINIT&&polls<300);CHECK(dma&&!bus_on);
    mpe_storage_end();CHECK(!dma&&bus_on&&irq&&!sdmmc_mpe_guard);
    CHECK(error_code==0xe9&&error_detail==stage);
    /* Later file calls cannot revive a failed peripheral or replace diagnosis. */
    mpe_storage_begin();CHECK(!sdmmc_cmd_send(17,0,RESP_SHORT,&response));
    mpe_storage_end();CHECK(error_code==0xe9&&error_detail==stage);
}
int main(void){
    deadline_race_cases();
    /* Read-only game IO leaves the C64 raster and ordinary bus IRQ alive.
     * Publishing READING excludes new picture grants; an existing grant must
     * release before the SD peripheral is started. These are scheduling
     * checks, not a simulation of the physical FIFO service rate. */
    for(unsigned pending=0;pending<2;pending++){
        reset();step=1;live_read_irqs=true;
        if(pending){mpe_dma_active=1;picture_release_polls=7;}
        const unsigned holds=requests;
        bool live=mpe_storage_read_begin();
        CHECK(live&&mpe_storage_state==MPE_STORAGE_READING&&!mpe_dma_active);
        CHECK(bus_on&&irq&&!dma&&!mpe_regs[7]&&sdmmc_mpe_guard);
        *(volatile u32*)&sd.STA=SDMMC_STA_CMDREND|SDMMC_STA_DATAEND;sd.FIFO=0x5aa5c33c;
        u32 received[128]={0};CHECK(disk_read_imp((u8*)received,0,1));
        for(unsigned n=0;n<128;n++)CHECK(received[n]==0x5aa5c33c);
        mpe_storage_read_end(live);
        CHECK(requests==holds&&read_irqs>=128&&!error_code&&!sdmmc_mpe_guard);
        CHECK(mpe_storage_state==MPE_STORAGE_IDLE&&bus_on&&irq&&!dma&&!mpe_regs[7]);
    }
    const u32 receive_status[]={SDMMC_STA_CPSMACT,0,SDMMC_STA_CMDREND|SDMMC_STA_RXFIFOE};
    const u32 receive_stage[]={1,2,4};
    for(unsigned n=0;n<3;n++){
        reset();live_read_irqs=true;const unsigned holds=requests;
        bool live=mpe_storage_read_begin();*(volatile u32*)&sd.STA=receive_status[n];
        u32 received[128]={0};CHECK(!disk_read_imp((u8*)received,0,1));
        mpe_storage_read_end(live);
        CHECK(error_code==0xe9&&error_detail==receive_stage[n]&&read_irqs>0);
        CHECK(requests==holds&&!dma&&bus_on&&irq&&!sdmmc_mpe_guard&&!mpe_regs[7]);
        CHECK(mpe_storage_state==MPE_STORAGE_IDLE);
    }
    reset();mpe_regs[0x16]=0;bool live=mpe_storage_read_begin();
    CHECK(!live&&dma&&!bus_on&&sdmmc_mpe_guard);mpe_storage_read_end(live);
    CHECK(!dma&&bus_on&&irq&&mpe_storage_state==MPE_STORAGE_IDLE);
    /* Timeout every unbounded polling phase, with SysTick unable to advance. */
    timeout_case(SDMMC_STA_CPSMACT,1,false,false);
    timeout_case(0,2,false,false);
    timeout_case(SDMMC_STA_CMDREND,3,false,true);
    timeout_case(SDMMC_STA_CMDREND|SDMMC_STA_RXFIFOE,4,false,false);
    timeout_case(SDMMC_STA_CMDREND|SDMMC_STA_TXFIFOF,5,true,false);
    reset();sdmmc_mpe_begin();timer.CNT=0xfffffff0u;sdmmc_mpe_started=timer.CNT;step=16;
    CHECK(!sdmmc_mpe_expired(4));timer.CNT=sdmmc_mpe_started+2000000u;CHECK(sdmmc_mpe_expired(4));
    sdmmc_mpe_end();CHECK(!sdmmc_mpe_expired(4));
    /* Success still works; an early DATAEND with too few bytes must fail. */
    reset();step=1;*(volatile u32*)&sd.STA=SDMMC_STA_CMDREND|SDMMC_STA_DATAEND;sd.FIFO=0xa5a55a5a;
    u32 data[128]={0};mpe_storage_begin();CHECK(disk_read_imp((u8*)data,0,1));mpe_storage_end();
    for(unsigned i=0;i<128;i++)CHECK(data[i]==0xa5a55a5a);
    *(volatile u32*)&sd.STA|=SDMMC_STA_RXFIFOE;mpe_storage_begin();CHECK(!disk_read_imp((u8*)data,0,1));mpe_storage_end();CHECK(!error_code);
    reset();step=3000000;*(volatile u32*)&sd.STA=SDMMC_STA_CMDREND|SDMMC_STA_DATAEND;
    CHECK(disk_read_imp((u8*)data,0,1));CHECK(!sdmmc_mpe_timed_out&&!polls);
    /* Repeated handoffs and BA denial. SD cannot start until the DMA IRQ holds. */
    reset();step=1;
    for(unsigned standard=0;standard<2;standard++){
        dwt.COMP1=standard?236:249;
        for(unsigned n=0;n<10000;n++){
            mpe_storage_begin();CHECK(dma&&!bus_on&&sdmmc_mpe_guard);
            mpe_storage_end();CHECK(!dma&&bus_on&&handler==mpe_handler&&irq&&!cpu_storage_wait&&!mpe_regs[0x15]);
        }
    }
    mpe_storage_state=MPE_STORAGE_REQUEST;mpe_storage_wrote=false;
    mpe_storage_poll_irq(C64_WRITE|C64_BA);CHECK(mpe_storage_state==MPE_STORAGE_REQUEST&&!dma);
    mpe_storage_poll_irq(0);CHECK(mpe_storage_state==MPE_STORAGE_REQUEST&&!dma);
    mpe_storage_poll_irq(C64_WRITE|C64_BA);CHECK(!dma&&bus_on&&mpe_storage_state==MPE_STORAGE_WAIT);
    ba=false;mpe_storage_dma_handler();CHECK(mpe_storage_state==MPE_STORAGE_WAIT&&bus_on);
    ba=true;bus_timer.CNT=dwt.COMP2+1;mpe_storage_dma_handler();CHECK(!dma&&bus_on);
    bus_timer.CNT=0;mpe_storage_dma_handler();CHECK(dma&&bus_on&&mpe_storage_sync==3);
    for(unsigned n=0;n<3;n++)handler();CHECK(mpe_storage_state==MPE_STORAGE_HELD&&!bus_on);
    mpe_storage_end();
    /* Grant lost, BA never available, or clock lost during resume: release bus. */
    for(unsigned mode=0;mode<5;mode++){
        reset();expect_failure=true;
        if(!setjmp(failure)){
            if(mode==0)schedule=false;
            if(mode==1)ba=false;
            if(mode==3)grant=false;
            if(mode==4)release=false;
            mpe_storage_begin();
            if(mode==2)clock_on=false;mpe_storage_end();CHECK(false);
        }
        CHECK(error_code==0xea&&!dma&&bus_on&&irq);
        CHECK(error_detail==((mode==0||mode==3)?MPE_STORAGE_GRANT:mode==1?MPE_STORAGE_WAIT:mode==4?MPE_STORAGE_RELEASE:MPE_STORAGE_RESUME));
    }
    reset();mpe_regs[4]=1;grant=false;mpe_storage_takeover();CHECK(!dma&&bus_on&&handler==mpe_handler);mpe_storage_begin();mpe_storage_end();CHECK(!dma);
    reset();mpe_regs[0x16]=0;step=1;grant=false;
    for(unsigned n=0;n<20000;n++){mpe_storage_begin();CHECK(!mpe_regs[7]&&mpe_storage_state==MPE_STORAGE_HELD);mpe_storage_end();CHECK(!cpu_storage_wait&&!grant_polls);}
    printf("PASS actual SD driver/storage source: completion-during-deadline races for HELD, RESUME, RELEASE, picture drain and fresh CC4; corresponding real timeouts remain EA; live read with bus IRQs and pending picture exclusion, live command/receive timeouts, loading read fallback, 20000 raster handoffs with delayed release ACK, 20000 text-loading holds without frame grants, BA gating, all SD polling timeouts, IRQ restoration, timer wrap, short reads, missing grant/release deadlines, DMA release (%u transitions)\n",transitions);
}
