/* SPDX-License-Identifier: MIT */
#include <stdio.h>
#include "helpers/mpe-dma-host.h"
static u32 storage_polls;
static void mpe_storage_poll_irq(u32 control){(void)control;assert(!test_data_output);storage_polls++;}
#define C64_DATA_READ() test_data
#include "../../firmware/mpe_bus.h"
int main(void){
    test_mpe_reset();DWT->COMP1=99;
    for(unsigned i=0;i<256;i++)mpe_regs[i]=(u8)(i*13+71);
    for(unsigned repeat=0;repeat<3;repeat++)for(int i=255;i>=0;i--){
        DWT->CYCCNT=0;u32 previous=storage_polls;
        mpe_bus_cycle(C64_WRITE|C64_IO1,0xdf00+i);
        assert(test_data==(i==0x18?0:mpe_regs[i])&&!test_data_output&&DWT->CYCCNT==99&&storage_polls==previous+1);
        test_data=0xab;mpe_bus_cycle(C64_WRITE|C64_IO2,0xde00+i);assert(test_data==(i<128?255:(u8)((i-128)*73+37))&&!test_data_output);
    }
    test_mpe_reset();
    /* The old page interface is absent; C64 writes cannot mutate DMA state. */
    for(unsigned i=0;i<256;i++)if(!(i>=0x10&&i<=0x15)&&i!=0x1e&&i!=0x8b){mpe_regs[i]=71;mpe_write_handler(C64_IO1,0xdf00+i,99);assert(mpe_regs[i]==71);}
    mpe_write_handler(C64_IO1,0xdf8e,1);assert(mpe_regs[0x8e]==1);
    test_mpe_reset();
    for(unsigned high=0;high<256;high++){
        mpe_write_handler(C64_IO1,0xdf15,(high<<8)|1);assert(mpe_regs[0x15]==1);
        mpe_write_handler(C64_IO1,0xdf15,high<<8);assert(mpe_regs[0x15]==0);
    }
    for(unsigned stage=1;stage<=3;stage++)for(unsigned percent=0;percent<=100;percent++){
        u8 sequence=mpe_regs[0x50];mpe_loading(stage,percent,319,199);
        assert(mpe_regs[0x50]==(u8)(sequence+2)&&!(mpe_regs[0x50]&1));
        assert(mpe_regs[0x51]==stage&&mpe_regs[0x52]==percent&&mpe_regs[0x53]==63&&mpe_regs[0x54]==1&&mpe_regs[0x55]==199);
        assert(mpe_regs[0x7b]==percent/100+'0'&&mpe_regs[0x7c]==percent/10%10+'0'&&mpe_regs[0x7d]==percent%10+'0'&&mpe_regs[0x7e]=='%');
        assert(!mpe_picture_pending&&!mpe_regs[5]);
    }
    u8 unchanged[256];memcpy(unchanged,(const void*)mpe_regs,256);
    mpe_loading(0,0,0,0);mpe_loading(4,0,0,0);mpe_loading(1,101,0,0);mpe_loading(1,0,320,0);mpe_loading(1,0,0,200);
    assert(!memcmp(unchanged,(const void*)mpe_regs,256));
    mpe_ack_sequence=27;
    mpe_desktop_input=true;
    assert(mpe_read_handler(C64_IO1,0xdf18)&&test_data==0x9f);test_data_output=false;
    for(unsigned n=0;n<32;n++){for(unsigned j=0;j<4;j++)mpe_write_handler(C64_IO1,0xdf10+j,n+j);mpe_write_handler(C64_IO1,0xdf14,27);}
    assert(mpe_queue_in==31&&mpe_queue_out==0&&mpe_regs[0x0d]==1);
    assert(mpe_read_handler(C64_IO1,0xdf18)&&test_data==0x80);test_data_output=false;
    KfmInput input;for(unsigned n=0;n<31;n++){assert(mpe_input(&input));assert(input.buttons==n&&input.protocol==n+3);
      if(n==0){assert(mpe_read_handler(C64_IO1,0xdf18)&&test_data==0x81);test_data_output=false;}
    }assert(!mpe_input(&input));
    assert(mpe_read_handler(C64_IO1,0xdf18)&&test_data==0x9f);test_data_output=false;
    mpe_desktop_input=false;
    mpe_write_handler(C64_IO1,0xdf14,26);assert(!mpe_input(&input));
    mpe_error(0xef,0x1234abcd);mpe_error(0x73,123);assert(mpe_regs[8]==0xef&&mpe_regs[9]==0xcd&&mpe_regs[12]==0x12);
    puts("PASS actual P17 bus: data released before storage poll, repeated IO2 reads, unselected lower IO1 returns FF and upper IO1 returns fixed pattern, read-only DMA state, GPIO upper-bit masking, 303 loading updates, bounded generation-tagged input queue, diagnostic request, first-error latch");
}
