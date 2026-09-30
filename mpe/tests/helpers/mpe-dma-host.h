/* SPDX-License-Identifier: MIT
 * Actual MPE implementation with host RAM/GPIO/time substituted. Electrical
 * bus timing is not modeled; the real IRQ cycle body is exercised below. */
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <string.h>
#include <assert.h>
typedef uint8_t u8;typedef uint32_t u32;
static u32 test_clock,test_address,test_data,test_writes,test_reads;
static u32 test_written[65536];
static u8 test_ram[65536];
static bool test_addr_output,test_data_output,test_write_low,test_dma,test_storage_busy;
static u32 test_corrupt_reads,test_bus_clock;
static u32 test_control,test_echo_address,test_echo_value,test_clock_reads;
static bool test_echo_fault,test_drive_before_clock;
static bool test_bus_driven;
static u32 test_dma_asserts,test_dma_releases,test_normal_cycles;
static struct {u32 COMP1,COMP2,CYCCNT;} test_dwt;
static struct {u32 SR,CNT;} test_tim1;
static void (*test_handler)(void);
static void (*test_barrier_interrupt)(void);
static void (*test_micros_poll)(void);
static void test_barrier(void){
    if(test_barrier_interrupt){void (*irq)(void)=test_barrier_interrupt;test_barrier_interrupt=0;irq();}
}
#define DWT (&test_dwt)
#define TIM1 (&test_tim1)
#define WAIT_UNTIL(until) if ((DWT->CYCCNT=(until))==0)
#define MPE_BUS_ONLY 1
#define C64_IO1 1u
#define C64_IO2 2u
#define C64_WRITE 4u
#define C64_BA 8u
#define C64_WRITE_LOW 1u
#define C64_WRITE_HIGH 2u
#define C64_DMA_LOW 1u
#define C64_DMA_HIGH 2u
#define FORCE_INLINE static inline
#define EXPORT
#define COMPILER_BARRIER() do{__asm__ volatile("" ::: "memory");test_barrier();}while(0)
#define C64_BUS_HANDLER(name)
#define C64_ADDR_WRITE(a) do{test_address=(a);assert(test_address<65536);test_addr_output=true;}while(0)
#define C64_ADDR_INPUT() (test_addr_output=false)
#define C64_DATA_WRITE(v) do{test_data=(u8)(v);test_data_output=true;}while(0)
#define C64_DATA_INPUT() (test_data_output=false)
#define MPE_DMA_LATCH(word) do{assert(!test_addr_output&&!test_data_output&&!test_write_low);test_address=(word)>>8;test_data=(u8)(word);}while(0)
#define MPE_DMA_ADDR_OUTPUT() do{assert(!test_addr_output);assert(test_address==(mpe_dma_word>>8));test_addr_output=true;}while(0)
#define MPE_DMA_DATA_OUTPUT() do{assert(!test_data_output);assert(test_data==(u8)mpe_dma_word);test_data_output=true;}while(0)
#define MPE_DATA_REPLY(value) C64_DATA_WRITE(value)
#define C64_CONTROL_WRITE(v) (test_write_low=(v)==C64_WRITE_LOW)
#define C64_CONTROL_READ() test_control
#define C64_INSTALL_HANDLER(f) (test_handler=(f))
#define C64_DMA_HANDLER_ENABLE() ((void)0)
#define C64_HANDLER_ENABLE() ((void)0)
static void test_dma_control(u32 v){
    assert(DWT->CYCCNT==DWT->COMP2);
    if(v==C64_DMA_LOW){assert(!test_dma&&!test_addr_output&&!test_data_output&&!test_write_low);test_dma_asserts++;}
    if(v==C64_DMA_HIGH){assert(test_dma&&!test_addr_output&&!test_data_output&&!test_write_low);assert(!test_bus_driven||test_clock!=test_bus_clock);test_dma_releases++;}
    test_dma=v==C64_DMA_LOW;
    if(!test_dma)DWT->CYCCNT=0;
}
#define C64_CRT_CONTROL(v) test_dma_control(v)
static void test_write_end(void){
    assert(test_dma&&test_addr_output&&test_data_output&&test_write_low);
    test_drive_before_clock=!test_clock_reads;
    test_bus_clock=test_clock;test_bus_driven=true;
    assert(test_writes<65536);test_written[test_writes++]=(test_address<<8)|test_data;
    if(test_echo_fault&&test_address==test_echo_address)test_echo_value=(u8)test_data;
    else test_ram[test_address]=(u8)test_data;
    test_addr_output=test_data_output=test_write_low=false;
}
static u32 test_dma_read(void){
    assert(test_dma&&test_addr_output&&!test_data_output&&!test_write_low);
    test_drive_before_clock=!test_clock_reads;
    test_bus_clock=test_clock;test_bus_driven=true;
    test_reads++;test_addr_output=false;
    return (test_echo_fault&&test_address==test_echo_address?test_echo_value:test_ram[test_address])^((test_corrupt_reads&&test_corrupt_reads--)?1:0);
}
#define C64_DMA_WRITE_END() test_write_end()
#define C64_DMA_DATA_READ() u32 data=test_dma_read()
static u32 mpe_micros(void){test_clock_reads++;if(test_micros_poll)test_micros_poll();return test_clock;}
#include "../../../firmware/mpe.c"
void mpe_handler(void){test_normal_cycles++;mpe_dma_acquire_poll(C64_WRITE);}
/* Execute the installed production IRQ, including its entry and admission
 * guard. Only GPIO/timers are substituted; there is no separate DMA body. */
static void mpe_picture_dma_cycle(u32 control){
    test_control=control;test_tim1.CNT=DWT->CYCCNT;test_clock_reads=0;
    test_handler();
    if(mpe_dma_active)assert(mpe_regs[0x19]==MPE_DMA_OWNED);
    /* A fresh TIM1 edge resets the real cycle counter before every IRQ. */
    DWT->CYCCNT=0;
}
static bool mpe_storage_idle(void){return !test_storage_busy;}
static void test_mpe_reset(void){
    test_barrier_interrupt=0;
    test_micros_poll=0;
    memset((void*)mpe_regs,0,sizeof mpe_regs);memset(test_ram,0,sizeof test_ram);
    memset((void*)mpe_metrics,0,sizeof mpe_metrics);
    mpe_upload_elapsed=0;mpe_upload_ready=false;
    mpe_picture_pending=mpe_dma_active=0;mpe_map_valid[0]=mpe_map_valid[1]=mpe_displayed=mpe_displayed_bitmap=false;
    mpe_dma_release_pending=mpe_dma_sync=mpe_dma_empty_grants=0;
    mpe_dma_acquiring=false;test_handler=mpe_handler;
    mpe_expected=0;mpe_expected_bytes=0;mpe_c64_verified=false;
    mpe_expected_init();
    mpe_iec_phase=0;mpe_iec_page=255;mpe_io1_window=mpe_expected_cache;
    memset((void *)mpe_iec_mailbox,0,sizeof mpe_iec_mailbox);
    mpe_ack_sequence=mpe_queue_in=mpe_queue_out=0;
    test_writes=test_reads=test_clock=test_corrupt_reads=0;test_storage_busy=false;
    test_control=test_echo_address=test_echo_value=test_clock_reads=0;
    test_echo_fault=test_drive_before_clock=false;
    test_dma=test_addr_output=test_data_output=test_write_low=false;
    test_bus_clock=0;test_bus_driven=false;
    test_dma_asserts=test_dma_releases=test_normal_cycles=0;
    test_dwt=(typeof(test_dwt)){236,78,0};
}
static void test_mpe_submit(const u8 *p,u32 bytes){
    mpe_upload_observe();
    assert(!mpe_picture_pending&&mpe_picture_valid(p,bytes));
    mpe_picture=p;mpe_picture_bytes=bytes;mpe_picture_started=test_clock;mpe_regs[6]++;
    mpe_metrics[MPE_PACKET_BYTES]=bytes;
    mpe_dma_prepare();mpe_regs[0x16]=1;mpe_picture_pending=1;mpe_regs[5]=1;
}
static void test_mpe_burst(void){
    /* Ordinary mailbox reads reuse the data output latch between grants.
     * The settling IRQ must restore the queued byte before any write. */
    assert(!mpe_dma_active);assert(mpe_read_handler(C64_IO1,0xdf19));test_data_output=false;
    mpe_write_handler(C64_IO1,0xdf1e,mpe_regs[6]);assert(!test_dma&&mpe_dma_active&&mpe_dma_acquiring);
    u32 began=test_clock;
    while(mpe_dma_active){test_clock++;mpe_picture_dma_cycle(C64_BA);assert(test_clock-began<=MPE_DMA_US+2);}
    assert(!test_dma&&!mpe_regs[0x1f]);
}
static void test_mpe_acquire(void){
    unsigned cycles=0;
    while(mpe_dma_acquiring||mpe_dma_sync){test_clock++;mpe_picture_dma_cycle(C64_BA);assert(++cycles<=5);}
    assert(test_dma&&!test_writes&&!test_reads);
}
static void test_mpe_finish(void){
    u32 calls=0;
    while(mpe_regs[0x19]!=2){
        mpe_dma_service();if(mpe_regs[0x19]==1)test_mpe_burst();
        assert(!mpe_regs[8]&&++calls<256);
    }
}
/* Independent C64-side comparison, using actual firmware IO1 reads rather
 * than trusting the MCU readback or the packet parser that wrote RAM. */
static void test_mpe_cpu_verify(void){
    if(!mpe_regs[0x8a])return;
    u32 checked=0;
    for(u32 chunk=0;chunk<mpe_picture_chunks(mpe_picture);chunk++){
        mpe_write_handler(C64_IO1,0xdf8b,0xab00u|chunk);
        assert(mpe_regs[0x8b]==chunk);
        u32 address=mpe_chunk_address(mpe_picture,chunk),bytes=mpe_chunk_bytes(mpe_picture,chunk);
        for(u32 byte=0;byte<256;byte++){
            assert(mpe_read_handler(C64_IO2,0xde00+byte));
            assert(test_data==(byte>=128?(u8)((byte-128)*73+37):byte<bytes?test_ram[address+byte]:255));
            test_data_output=false;
            if(byte<bytes)checked++;
        }
    }
    assert(checked==(mpe_picture[1]&KFM_BITMAP_FLAG?KFM_BITMAP_BYTES:24392));
    mpe_write_handler(C64_IO1,0xdf8c,0xab00u|mpe_regs[6]);
    assert(mpe_c64_verified&&mpe_regs[0x8c]==mpe_regs[6]);
}
