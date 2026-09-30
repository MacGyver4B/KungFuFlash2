/* SPDX-License-Identifier: MIT
 * MPE-only bus cycle body, shared with the GPIO-order regression test. */
FORCE_INLINE void mpe_bus_cycle(u32 control,u32 addr){
    if(control&C64_WRITE){
        if(mpe_read_handler(control,addr)){
            u32 phi2_low=DWT->COMP1;
            WAIT_UNTIL(phi2_low);
            C64_DATA_INPUT();
        }
    }else{
        u32 data=C64_DATA_READ();
        mpe_write_handler(control,addr,data);
    }
    mpe_storage_poll_irq(control);
    mpe_dma_acquire_poll(control);
}
