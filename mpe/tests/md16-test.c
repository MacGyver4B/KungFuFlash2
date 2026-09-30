/* Host execution of the production shared cache and Type-85 bus callbacks. */
#include <assert.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
typedef uint8_t u8;typedef uint16_t u16;typedef uint32_t u32;
static u8 memory[64][16384],*crt_banks[64],*crt_ptr,data_out;
static u32 control_out,interface_disabled,resumes,waits,handler_enables,dma_enables;
static void (*handler)(void);
static struct {u32 COMP1;} dwt={249};
#define DWT (&dwt)
#define FORCE_INLINE static inline
#define COMPILER_BARRIER() __asm__ volatile("" ::: "memory")
#define WAIT_UNTIL(v) (waits++)
#define C64_IO1 1u
#define C64_ROML 2u
#define C64_ROMH 4u
#define C64_DMA_LOW 8u
#define C64_DMA_HIGH 16u
#define STATUS_LED_OFF 32u
#define STATUS_LED_ON 64u
#define CRT_PORT_NONE 128u
#define CRT_PORT_16K 256u
#define C64_DATA_WRITE(v) (data_out=(v))
#define C64_CRT_CONTROL(v) (control_out=(v))
#define C64_INSTALL_HANDLER(v) (handler=(v))
#define C64_DMA_HANDLER_ENABLE() (dma_enables++)
#define C64_HANDLER_ENABLE() (handler_enables++)
#define C64_INTERFACE_DISABLE() (interface_disabled=1)
#define C64_BUS_HANDLER(name) void name##_handler(void){}
#define C64_DMA_BUS_HANDLER(name) void name##_dma_handler(void){}
static void c64_dma_interface_enable_no_config(void){assert(interface_disabled);interface_disabled=0;resumes++;}
#include "../../firmware/cartridges/banked_crt.c"
#include "../../firmware/cartridges/magic_desk_16.c"
static void fill(u8 *p,u8 bank){for(unsigned i=0;i<16384;i++)p[i]=(u8)(bank+i*13);}
static void setup(unsigned banks){banked_crt_cache_reset(magic_desk_16_handler,STATUS_LED_ON|CRT_PORT_16K);u8 valid[256]={0};for(unsigned i=0;i<banks;i++)valid[i]=1;banked_crt_cache_set_layout(valid,banks-1);
 for(unsigned i=0;i<64;i++){crt_banks[i]=memory[i];if(i<banks){fill(memory[i],i);assert(banked_crt_cache_publish_loaded(i,i));}}
 assert(banked_crt_cache_start(0));magic_desk_16_init();assert(control_out==(C64_DMA_HIGH|STATUS_LED_ON|CRT_PORT_16K));
}
static unsigned misses;
static void select_bank(u8 bank){u8 old=banked_crt_active_slot;magic_desk_16_write_handler(0,0xde53,bank);
 if(banked_crt_refill_state==BANKED_REFILL_REQUESTED){misses++;assert(handler==banked_crt_dma_handler&&control_out==C64_DMA_LOW);
  u16 b;u8 s,*dest;assert(!banked_crt_refill_claim(&b,&s,&dest));
  banked_crt_dma_bus_handler();assert(interface_disabled&&banked_crt_refill_state==BANKED_REFILL_HELD);
  assert(banked_crt_refill_claim(&b,&s,&dest)&&b==bank&&s!=old);assert(!banked_crt_refill_claim(&b,&s,&dest));
  fill(dest,b);assert(banked_crt_refill_publish(b,s,true));assert(!interface_disabled&&banked_crt_refill_state==BANKED_REFILL_READY);
  assert(banked_crt_active_slot==old);banked_crt_dma_bus_handler();assert(handler==magic_desk_16_handler);
 }
 assert(banked_crt_refill_state==BANKED_REFILL_IDLE&&!banked_crt_refill_fatal());
 assert(crt_ptr==crt_banks[banked_crt_bank_slot[bank]]);
 assert(magic_desk_16_read_handler(C64_ROMH,0x8000)&&data_out==bank);
 assert(magic_desk_16_read_handler(C64_ROML,0xbfff)&&data_out==(u8)(bank+16383*13));
}
int main(void){setup(128);
 assert(!banked_crt_cache_publish_loaded(0,63));assert(!banked_crt_cache_publish_loaded(128,0));assert(!banked_crt_cache_publish_loaded(100,64));
 for(unsigned pass=0;pass<4;pass++)for(unsigned i=0;i<128;i++)select_bank((u8)(pass&1?127-i:i));
 // Every mirrored IO1 register, disable/re-enable and unrelated IO access.
 for(unsigned addr=0;addr<256;addr++){magic_desk_16_write_handler(0,0xde00+addr,0x80);assert(control_out==(STATUS_LED_OFF|CRT_PORT_NONE));select_bank(0);}
 u8 *before=crt_ptr;magic_desk_16_write_handler(C64_IO1,0xdf00,12);assert(crt_ptr==before);assert(!magic_desk_16_read_handler(C64_ROML|C64_ROMH,0x4000));
 for(unsigned banks=2;banks<=64;banks*=2){setup(banks);magic_desk_16_write_handler(0,0xde00,127);assert(crt_ptr==crt_banks[banks-1]);}
 // Failed SD reads must finish through the DMA callback before reporting fatal.
 setup(128);magic_desk_16_write_handler(0,0xde00,127);banked_crt_dma_bus_handler();u16 bank;u8 slot,*dest;assert(banked_crt_refill_claim(&bank,&slot,&dest));assert(!banked_crt_refill_publish(bank,slot,false));assert(!banked_crt_refill_fatal());banked_crt_dma_bus_handler();assert(banked_crt_refill_fatal()&&control_out==(C64_DMA_HIGH|STATUS_LED_OFF|CRT_PORT_NONE));
 assert(misses>250&&waits&&resumes&&handler_enables&&dma_enables);
 printf("PASS actual MD16 source: 512 bank selections, %u misses, active-slot protection, 256 IO mirrors, smaller-image masks, DMA quiesce/resume, failed SD recovery\n",misses);
}
