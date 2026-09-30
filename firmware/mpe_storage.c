/* SPDX-License-Identifier: MIT
 * Cycle-aligned MPE storage handoff. No filesystem work occurs in an IRQ.
 * A regular bus IRQ grants the request, a BA-high DMA IRQ establishes the
 * hold, and another DMA IRQ resumes the regular handler after storage. */
enum { MPE_STORAGE_IDLE, MPE_STORAGE_REQUEST, MPE_STORAGE_WAIT,
       MPE_STORAGE_HELD, MPE_STORAGE_RESUME, MPE_STORAGE_GRANT, MPE_STORAGE_RELEASE,
       MPE_STORAGE_READING };
static volatile u32 mpe_storage_state;
static bool mpe_storage_frame_hold;
static u32 mpe_storage_sync;
static bool mpe_storage_wrote;
void mpe_handler(void);
void mpe_storage_dma_handler(void);
void mpe_storage_settle_handler(void);
void mpe_storage_resume_handler(void);

FORCE_INLINE void mpe_storage_poll_irq(u32 control){
    if(mpe_storage_state==MPE_STORAGE_GRANT&&mpe_regs[0x15]==1){
        mpe_storage_state=MPE_STORAGE_REQUEST;
    }
    if(mpe_storage_state==MPE_STORAGE_RELEASE&&mpe_regs[0x15]==0){
        mpe_storage_state=MPE_STORAGE_IDLE;
    }
    if(mpe_storage_state!=MPE_STORAGE_REQUEST)return;
    if(!(control&C64_WRITE)){mpe_storage_wrote=true;return;}
    /* Loading-mode requests are asynchronous too: a read alone could be the
     * operand fetch immediately before a write. Match TeensyROM+'s actual
     * write-to-read rule, or a VIC-denied read where the CPU is already held. */
    if(!mpe_storage_wrote&&(control&C64_BA))return;
    mpe_storage_state=MPE_STORAGE_WAIT;
    mpe_storage_sync=0;
    C64_INSTALL_HANDLER(mpe_storage_dma_handler);
    C64_DMA_HANDLER_ENABLE();
}
__attribute__((optimize("O2"))) EXPORT void mpe_storage_dma_handler(void){
    u32 low_phase=DWT->COMP2;
    TIM1->SR=0;DWT->CYCCNT=TIM1->CNT;COMPILER_BARRIER();
    if(DWT->CYCCNT>low_phase){mpe_handler();return;}
    WAIT_UNTIL(low_phase);
    if(!(C64_CONTROL_READ()&C64_BA)){mpe_handler();return;}
    C64_CRT_CONTROL(C64_DMA_LOW);
    mpe_storage_sync=3;C64_INSTALL_HANDLER(mpe_storage_settle_handler);
}
__attribute__((optimize("O2"))) EXPORT void mpe_storage_settle_handler(void){
    TIM1->SR=0;
    if(--mpe_storage_sync)return;
    C64_DATA_INPUT();C64_INTERFACE_DISABLE();
    COMPILER_BARRIER();mpe_storage_state=MPE_STORAGE_HELD;
}
__attribute__((optimize("O2"))) EXPORT void mpe_storage_resume_handler(void){
    u32 low_phase=DWT->COMP2;
    TIM1->SR=0;DWT->CYCCNT=TIM1->CNT;COMPILER_BARRIER();
    if(DWT->CYCCNT>low_phase)return;
    WAIT_UNTIL(low_phase);
    C64_CRT_CONTROL(C64_DMA_HIGH);
    C64_INSTALL_HANDLER(mpe_handler);C64_HANDLER_ENABLE();
    COMPILER_BARRIER();mpe_storage_state=MPE_STORAGE_IDLE;
}

/* Recovery runs only on a failed handoff, with no SD operation in progress. */
static void mpe_storage_fail(u32 state){
    mpe_regs[7]=0;
    __disable_irq();C64_INTERFACE_DISABLE();C64_DATA_INPUT();
    C64_INSTALL_HANDLER(mpe_handler);C64_HANDLER_ENABLE();
    C64_CRT_CONTROL(C64_DMA_HIGH);__enable_irq();
    mpe_error(0xea,state);
    /* Let the RAM client display the error; never start unsafe SD IO. */
    while(true){}
}
static void mpe_storage_wait(u32 target){
    u32 start=mpe_micros();
    while(mpe_storage_state!=target){
        if(mpe_micros()-start>100000u){
            /* The completing bus IRQ may have run during the clock read.
             * Serialize the final decision with it; success must not become
             * EA merely because the deadline and completion coincide. */
            u32 mask=__get_PRIMASK();__disable_irq();
            u32 state=mpe_storage_state;
            if(state==target){__set_PRIMASK(mask);return;}
            mpe_storage_fail(state);
        }
    }
}
/* Same fresh-CC4 synchronization as the MD16 refill, but with an independent
 * deadline if the C64 clock disappears while storage has the CPU held. */
static void mpe_storage_resume_irq(void){
    __disable_irq();C64_INTERFACE_DISABLE();
    NVIC_ClearPendingIRQ(TIM1_CC_IRQn);
    u32 start=mpe_micros();
    while(!(TIM1->SR&TIM_SR_CC4IF)){
        if(mpe_micros()-start>100000u&&!(TIM1->SR&TIM_SR_CC4IF))mpe_storage_fail(MPE_STORAGE_RESUME);
    }
    TIM1->SR=0;C64_DMA_HANDLER_ENABLE();__enable_irq();
}
static void mpe_storage_begin(void){
    mpe_storage_wrote=false;
    mpe_storage_frame_hold=mpe_regs[4]==2&&mpe_regs[0x16]==1;
    if(mpe_storage_frame_hold){
        mpe_regs[0x15]=0;mpe_storage_state=MPE_STORAGE_GRANT;
        COMPILER_BARRIER();mpe_regs[7]=1;
    }else mpe_storage_state=MPE_STORAGE_REQUEST;
    mpe_storage_wait(MPE_STORAGE_HELD);
    sdmmc_mpe_begin();
}
static void mpe_storage_end(void){
    bool failed=sdmmc_mpe_timed_out;
    u32 detail=sdmmc_mpe_timeout_stage;
    sdmmc_mpe_end();
    mpe_regs[7]=0;COMPILER_BARRIER();
    mpe_storage_state=MPE_STORAGE_RESUME;
    C64_INSTALL_HANDLER(mpe_storage_resume_handler);
    mpe_storage_resume_irq();
    mpe_storage_wait(MPE_STORAGE_IDLE);
    /* CPU release alone does not mean the C64 has observed DF07=0. It must
     * finish its wait/resync and acknowledge before another request is legal. */
    if(mpe_storage_frame_hold){
        mpe_storage_state=MPE_STORAGE_RELEASE;
        mpe_storage_wait(MPE_STORAGE_IDLE);
    }
    if(failed)mpe_error(0xe9,detail);
}
/* Game package reads never write the card. Keep the ordinary C64 bus IRQ
 * and the RAM raster running through the receive-only SD path. Exclude new
 * picture grants before waiting for any already acquired grant to release.
 * The SD receive loop supports interrupts; the write loop explicitly does
 * not, so saves and all other filesystem operations retain the held path. */
static bool mpe_storage_read_begin(void){
    if(mpe_regs[4]!=2||!mpe_regs[0x16]){mpe_storage_begin();return false;}
    mpe_storage_state=MPE_STORAGE_READING;COMPILER_BARRIER();
    u32 start=mpe_micros();
    while(mpe_dma_active){
        if(mpe_micros()-start>100000u){
            u32 mask=__get_PRIMASK();__disable_irq();
            if(mpe_dma_active)mpe_storage_fail(MPE_STORAGE_READING);
            __set_PRIMASK(mask);break;
        }
    }
    sdmmc_mpe_begin();return true;
}
static void mpe_storage_read_end(bool live){
    if(!live){mpe_storage_end();return;}
    bool failed=sdmmc_mpe_timed_out;u32 detail=sdmmc_mpe_timeout_stage;
    sdmmc_mpe_end();COMPILER_BARRIER();mpe_storage_state=MPE_STORAGE_IDLE;
    if(failed)mpe_error(0xe9,detail);
}
/* The client is already in its RAM capability loop. Publish the MPE handler
 * before acquiring, so this first hold uses the same read/low-phase path. */
static void mpe_storage_takeover(void){
    mpe_storage_frame_hold=false;
    mpe_storage_wrote=false;
    __disable_irq();C64_INTERFACE_DISABLE();C64_DATA_INPUT();
    C64_INSTALL_HANDLER(mpe_handler);C64_CRT_CONTROL(CRT_PORT_NONE);
    mpe_storage_state=MPE_STORAGE_REQUEST;
    c64_interface_enable_no_config();
    mpe_storage_wait(MPE_STORAGE_HELD);
    mpe_storage_end();
}
