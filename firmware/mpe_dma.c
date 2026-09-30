/* SPDX-License-Identifier: MIT
 * MHS P19 picture DMA. Uses the upstream REU bus primitives, with a short
 * C64 border grant and a wall-clock limit, including cycles denied by BA.
 * Foreground code validates and stages immutable address/value pairs; IRQs
 * write and read back each byte. MPE preloads output latches before enabling
 * the pins. No parser or filesystem work runs in a DMA IRQ. */
#include "../mpe/include/client-dma-table.h"
#include "../mpe/include/kff_bitmap.h"
#define MPE_DMA_ENTRIES 640u
#define MPE_DMA_US 1400u
enum { MPE_DMA_EMPTY, MPE_DMA_READY, MPE_DMA_FINISHED, MPE_DMA_OWNED };
static u32 mpe_dma_words[MPE_DMA_ENTRIES];
static u32 mpe_dma_word;
static volatile u32 mpe_dma_count,mpe_dma_pos,mpe_dma_phase,mpe_dma_active;
static u32 mpe_dma_started,mpe_dma_attempts;
static volatile u32 mpe_dma_release_pending,mpe_dma_sync;
static volatile bool mpe_dma_acquiring;
static u32 mpe_dma_grant_pos,mpe_dma_empty_grants;
static u32 mpe_parse_at,mpe_parse_mask,mpe_parse_address,mpe_parse_left,mpe_parse_copy;
static bool mpe_parse_done;
static volatile bool mpe_dma_finished,mpe_map_valid[2],mpe_displayed;
static volatile u8 mpe_displayed_bank;
static volatile bool mpe_displayed_bitmap;
static const u8 *volatile mpe_expected;
static volatile u32 mpe_expected_bytes;
/* DTCM response bytes: no AXI/cache lookup or bounds branch in a bus read.
 * Upper half is an immutable address-derived preflight pattern. */
static u8 mpe_expected_cache[256];
static void mpe_expected_clear(void){memset(mpe_expected_cache,255,128);}
static void mpe_expected_init(void){
    mpe_expected_clear();
    for(u32 i=128;i<256;i++)mpe_expected_cache[i]=(u8)((i-128)*73+37);
}
#ifndef MPE_BUS_ONLY
/* Load output latches while pins are inputs, one IRQ before enabling them.
 * Enabling MODER before ODR briefly drives the previous address/data. */
#define MPE_DMA_LATCH(word) do{GPIOE->ODR=(word)>>8;*((volatile u8 *)&GPIOD->ODR)=(u8)(word);COMPILER_BARRIER();}while(0)
#define MPE_DMA_ADDR_OUTPUT() do{GPIOE->MODER=0x55555555;COMPILER_BARRIER();}while(0)
#define MPE_DMA_DATA_OUTPUT() do{*((volatile u16 *)&GPIOD->MODER)=0x5555;COMPILER_BARRIER();}while(0)
#define MPE_DATA_REPLY(value) do{*((volatile u8 *)&GPIOD->ODR)=(u8)(value);*((volatile u16 *)&GPIOD->MODER)=0x5555;COMPILER_BARRIER();}while(0)
#endif
static volatile bool mpe_c64_verified;
static bool mpe_storage_idle(void);
void mpe_handler(void);
void mpe_picture_dma_handler(void);
void mpe_picture_dma_acquire_handler(void);
void mpe_picture_dma_write_handler(void);
void mpe_picture_dma_read_handler(void);
void mpe_picture_dma_release_handler(void);

static u32 mpe_picture_chunks(const u8 *p){return p[1]&KFM_BITMAP_FLAG?KFM_BITMAP_CHUNKS:KFM_CHUNKS;}
static u32 mpe_chunk_bytes(const u8 *p,u32 id){return p[1]&KFM_BITMAP_FLAG?kfm_bitmap_chunk_bytes(id):mpe_chunks[id].bytes;}
static u32 mpe_chunk_offset(const u8 *p,u32 id){return p[1]&KFM_BITMAP_FLAG?kfm_bitmap_chunk_offset(id):mpe_chunks[id].offset;}
static u32 mpe_chunk_address(const u8 *p,u32 id){
    if(p[1]&KFM_BITMAP_FLAG)return kfm_bitmap_chunk_address(id,p[0]);
    return mpe_chunks[id].address^(p[0]?(id<KFM_CHUNKS-32?0xc000:0x8000):0);
}
static bool mpe_picture_valid(const u8 *p,u32 bytes){
    if(bytes<14||bytes>KFM_FRAME_BYTES||p[0]>1||(p[1]&~(KFM_BITMAP_FLAG|1u))||
       (mpe_displayed&&p[0]==mpe_displayed_bank))return false;
    bool bitmap=(p[1]&KFM_BITMAP_FLAG)!=0;
    if(mpe_displayed&&bitmap!=mpe_displayed_bitmap)return false;
    if(bitmap){
        if(bytes>KFM_BITMAP_PACKET_BYTES)return false;
        for(u32 i=2;i<13;i++)if(p[i])return false;
    }
    u32 chunks=mpe_picture_chunks(p);
    u32 at=13,count=0;int last=-1;
    while(at<bytes){
        u32 id=p[at++];
        if(id==255)return at==bytes&&(mpe_map_valid[p[0]]||count==chunks);
        if(id>=chunks||(int)id<=last||bytes-at<2)return false;
        last=(int)id;count++;
        u32 mask=p[at]|((u32)p[at+1]<<8);at+=2;
        u32 n=mpe_chunk_bytes(p,id),groups=(n+7)/8,valid=(1u<<groups)-1;
        if(!mask||(mask&~valid)||(!mpe_map_valid[p[0]]&&mask!=valid))return false;
        for(u32 offset=0;offset<n;offset+=8)if(mask&(1u<<(offset/8))){
            u32 take=n-offset<8?n-offset:8;if(take>bytes-at)return false;at+=take;
        }
    }
    return false;
}
static bool mpe_picture_next(u32 *word){
    if(mpe_parse_done)return false;
    for(;;){
        if(mpe_parse_copy){
            *word=(mpe_parse_address++<<8)|mpe_picture[mpe_parse_at++];
            mpe_parse_copy--;return true;
        }
        if(mpe_parse_mask){
            u32 take=mpe_parse_left<8?mpe_parse_left:8;
            bool selected=mpe_parse_mask&1;mpe_parse_mask>>=1;mpe_parse_left-=take;
            if(selected)mpe_parse_copy=take;else mpe_parse_address+=take;
            continue;
        }
        u32 id=mpe_picture[mpe_parse_at++];if(id==255){mpe_parse_done=true;return false;}
        mpe_parse_mask=mpe_picture[mpe_parse_at]|((u32)mpe_picture[mpe_parse_at+1]<<8);mpe_parse_at+=2;
        mpe_parse_address=mpe_chunk_address(mpe_picture,id);
        mpe_parse_left=mpe_chunk_bytes(mpe_picture,id);
    }
}
static void mpe_dma_service(void){
    /* A grant IRQ can interrupt these reads after active was sampled as zero.
     * DF19 must stay nonzero throughout ownership, including deferred release.
     * Clearing READY at grant time previously exposed a false empty queue. */
    u32 active=mpe_dma_active;COMPILER_BARRIER();
    if(!mpe_picture_pending||active||mpe_regs[8]||mpe_regs[0x19]||mpe_dma_finished)return;
    u32 count=0;
    while(count<MPE_DMA_ENTRIES&&mpe_picture_next(&mpe_dma_words[count]))count++;
    if(!count){mpe_dma_finished=true;COMPILER_BARRIER();mpe_regs[0x19]=MPE_DMA_FINISHED;return;}
    mpe_dma_pos=0;mpe_dma_phase=0;mpe_dma_attempts=3;mpe_dma_count=count;
    mpe_dma_word=mpe_dma_words[0];
    COMPILER_BARRIER();mpe_regs[0x19]=MPE_DMA_READY;
}
static void mpe_dma_prepare(void){
    mpe_parse_at=13;mpe_parse_mask=mpe_parse_address=mpe_parse_left=mpe_parse_copy=0;
    mpe_dma_pos=mpe_dma_count=mpe_dma_phase=mpe_dma_active=0;
    mpe_dma_release_pending=mpe_dma_sync=mpe_dma_empty_grants=0;mpe_dma_finished=mpe_parse_done=false;
    mpe_dma_acquiring=false;
    mpe_regs[0x19]=mpe_regs[0x1f]=0;
    mpe_regs[0x8a]=!mpe_map_valid[mpe_picture[0]];
    mpe_regs[0x8b]=255;mpe_regs[0x8c]=0;mpe_c64_verified=false;
    mpe_expected=0;mpe_expected_bytes=0;
    mpe_expected_clear();
    u8 a=mpe_regs[6],b=0;
    for(unsigned i=0;i<13;i++){u8 v=mpe_picture[i];mpe_regs[0x90+i]=v;a+=v;b+=a;}
    mpe_regs[0x9d]=a;mpe_regs[0x9e]=b;
}
/* The first packet for each map contains every byte, in fixed chunk order.
 * Expose immutable expected bytes for an independent C64 CPU RAM comparison.
 * This is a stable addressed window, never an advancing FIFO. */
FORCE_INLINE void mpe_expected_select(u32 chunk){
    mpe_expected=0;mpe_expected_bytes=0;mpe_regs[0x8b]=255;
    mpe_expected_clear();
    if(!mpe_picture_pending||chunk>=mpe_picture_chunks(mpe_picture)||!mpe_regs[0x8a]||mpe_regs[0x19]!=2)return;
    mpe_expected_bytes=mpe_chunk_bytes(mpe_picture,chunk);
    const u8 *p=mpe_picture+16+chunk*3+mpe_chunk_offset(mpe_picture,chunk);
    memcpy(mpe_expected_cache,p,mpe_expected_bytes);
    COMPILER_BARRIER();mpe_expected=p;mpe_regs[0x8b]=(u8)chunk;
}
static void mpe_dma_grant(u32 sequence){
    if(!mpe_picture_pending||mpe_regs[8]||sequence!=mpe_regs[6]||
       mpe_regs[0x19]!=1||mpe_dma_active||!mpe_storage_idle())return;
    mpe_regs[0x19]=MPE_DMA_OWNED;mpe_regs[0x1f]=1;mpe_dma_started=mpe_micros();
    mpe_dma_sync=3;mpe_dma_grant_pos=mpe_dma_pos;mpe_metrics[MPE_GRANTS]++;
    COMPILER_BARRIER();mpe_dma_active=1;
    /* The doorbell is a CPU write. Finish it, observe a following CPU read,
     * then acquire at a fresh low phase. TeensyROM+ uses this write-to-read
     * acquisition rule; asserting here could truncate the doorbell write. */
    mpe_dma_acquiring=true;
}
/* Ordinary bus servicing stays active until a read follows the doorbell.
 * In particular, late acquisition attempts must still answer mailbox reads. */
FORCE_INLINE void mpe_dma_acquire_poll(u32 control){
    if(mpe_dma_acquiring&&(control&C64_WRITE)){
        C64_INSTALL_HANDLER(mpe_picture_dma_acquire_handler);C64_DMA_HANDLER_ENABLE();
    }
}
/* Called only by a fresh early IRQ, with all address/data pins released.
 * Release /DMA in the low phase too, before the next CPU cycle. Keep queue
 * ownership until the physical release, then publish its reusable state. */
FORCE_INLINE void mpe_dma_release(void){
    u32 low_phase=DWT->COMP2;
    if(DWT->CYCCNT>low_phase){mpe_metrics[MPE_LATE]++;return;}
    WAIT_UNTIL(low_phase);
    C64_CRT_CONTROL(C64_DMA_HIGH);
    C64_HANDLER_ENABLE();C64_INSTALL_HANDLER(mpe_handler);
    if(mpe_dma_pos!=mpe_dma_grant_pos)mpe_dma_empty_grants=0;
    u8 next=mpe_regs[8]?MPE_DMA_OWNED:
        mpe_dma_pos<mpe_dma_count?MPE_DMA_READY:MPE_DMA_EMPTY;
    mpe_dma_active=0;mpe_dma_release_pending=0;
    COMPILER_BARRIER();mpe_regs[0x1f]=0;mpe_regs[0x19]=next;
}
__attribute__((optimize("O2"))) EXPORT void mpe_picture_dma_acquire_handler(void){
    u32 low_phase=DWT->COMP2;
    TIM1->SR=0;DWT->CYCCNT=TIM1->CNT;COMPILER_BARRIER();
    if(DWT->CYCCNT>low_phase){
        mpe_metrics[MPE_LATE]++;
        /* No hold was asserted. Never release a bus we have not acquired.
         * Restore ordinary service on this cycle and retry the next low phase. */
        if(mpe_micros()-mpe_dma_started>=MPE_DMA_US){
            mpe_metrics[MPE_DEADLINES]++;
            if(++mpe_dma_empty_grants>=3)mpe_error(0xee,mpe_metrics[MPE_LATE]);
            mpe_dma_acquiring=false;mpe_dma_active=0;
            C64_HANDLER_ENABLE();C64_INSTALL_HANDLER(mpe_handler);
            mpe_regs[0x1f]=0;mpe_regs[0x19]=mpe_regs[8]?MPE_DMA_OWNED:MPE_DMA_READY;
        }
        mpe_handler();return;
    }
    WAIT_UNTIL(low_phase);
    C64_CRT_CONTROL(C64_DMA_LOW);
    mpe_dma_acquiring=false;
    C64_INSTALL_HANDLER(mpe_picture_dma_handler);
}
/* Run after the bus pins have been released, also on BA-denied/late cycles.
 * TIM2 is an APB peripheral: reading it before the address setup edge adds
 * latency to the critical path. One final cycle may finish at the deadline;
 * the next IRQ releases /DMA. An unfinished write/read pair resumes later. */
FORCE_INLINE void mpe_dma_after_cycle(void){
    if(mpe_dma_release_pending||mpe_regs[8]){
        mpe_dma_release_pending=1;C64_INSTALL_HANDLER(mpe_picture_dma_release_handler);
        return;
    }
    if(mpe_micros()-mpe_dma_started<MPE_DMA_US)return;
    mpe_metrics[MPE_DEADLINES]++;
    if(mpe_dma_pos==mpe_dma_grant_pos){if(++mpe_dma_empty_grants>=3)mpe_error(0xee,mpe_metrics[MPE_LATE]);}
    else mpe_dma_empty_grants=0;
    mpe_dma_release_pending=1;C64_INSTALL_HANDLER(mpe_picture_dma_release_handler);
}
/* Separate IRQ entry points remove phase, sync, release, queue and deadline
 * decisions from the address setup window. The next word is staged after
 * readback. Edge timings are retained; MPE latches are loaded while the pins
 * are inputs, before a later IRQ enables them. Other cartridge modes retain
 * the upstream GPIO primitives. */
__attribute__((optimize("O2"))) EXPORT void mpe_picture_dma_write_handler(void){
    u32 phi2_high=DWT->COMP2;
    TIM1->SR=0;DWT->CYCCNT=TIM1->CNT;COMPILER_BARRIER();
    /* Do not accept P12's extra sixteen ticks of address setup lateness. */
    if(DWT->CYCCNT>phi2_high){mpe_metrics[MPE_LATE]++;mpe_dma_after_cycle();return;}
    WAIT_UNTIL(phi2_high);
    if(C64_CONTROL_READ()&C64_BA){
        MPE_DMA_ADDR_OUTPUT();
        C64_CONTROL_WRITE(C64_WRITE_LOW);MPE_DMA_DATA_OUTPUT();
        C64_DMA_WRITE_END();
        mpe_dma_phase=1;C64_INSTALL_HANDLER(mpe_picture_dma_read_handler);
    }
    mpe_dma_after_cycle();
}
__attribute__((optimize("O2"))) EXPORT void mpe_picture_dma_read_handler(void){
    u32 phi2_high=DWT->COMP2;
    TIM1->SR=0;DWT->CYCCNT=TIM1->CNT;COMPILER_BARRIER();
    if(DWT->CYCCNT>phi2_high){mpe_metrics[MPE_LATE]++;mpe_dma_after_cycle();return;}
    WAIT_UNTIL(phi2_high);
    if(C64_CONTROL_READ()&C64_BA){
        MPE_DMA_ADDR_OUTPUT();
        C64_DMA_DATA_READ();
        COMPILER_BARRIER();u32 word=mpe_dma_word;
        if((u8)data!=(u8)word){
            mpe_metrics[MPE_RETRIES]++;
            if(!--mpe_dma_attempts)mpe_error(0xef,((word>>8)<<16)|((word&255)<<8)|(data&255));
        }else{mpe_dma_pos++;mpe_dma_attempts=3;}
        mpe_dma_phase=0;
        if(mpe_dma_pos==mpe_dma_count||mpe_regs[8])mpe_dma_release_pending=1;
        else{mpe_dma_word=mpe_dma_words[mpe_dma_pos];MPE_DMA_LATCH(mpe_dma_word);C64_INSTALL_HANDLER(mpe_picture_dma_write_handler);}
    }
    mpe_dma_after_cycle();
}
/* Match the working TeensyROM+ acquisition's three complete settling cycles.
 * No address/data drive is permitted until all three have elapsed. */
__attribute__((optimize("O2"))) EXPORT void mpe_picture_dma_handler(void){
    TIM1->SR=0;DWT->CYCCNT=TIM1->CNT;COMPILER_BARRIER();
    if(--mpe_dma_sync){mpe_dma_after_cycle();return;}
    MPE_DMA_LATCH(mpe_dma_word);
    if(mpe_dma_phase){C64_INSTALL_HANDLER(mpe_picture_dma_read_handler);}
    else{C64_INSTALL_HANDLER(mpe_picture_dma_write_handler);}
    mpe_dma_after_cycle();
}
__attribute__((optimize("O2"))) EXPORT void mpe_picture_dma_release_handler(void){
    TIM1->SR=0;DWT->CYCCNT=TIM1->CNT;COMPILER_BARRIER();
    mpe_dma_release();
}
