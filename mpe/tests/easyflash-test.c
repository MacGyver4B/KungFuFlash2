/* Execute the production EasyFlash loader, shared cache and bus handlers. */
#include <assert.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32;
typedef int8_t s8;
#include "../../firmware/file_types.h"
static u8 memory[64][16384],*crt_banks[64],*crt_ptr,data_out,crt_ram_buf[32768];
static u32 control_out,interface_disabled,resumes;
static void (*handler)(void);
static struct {u32 COMP1;} dwt={249};
#define DWT (&dwt)
#define FORCE_INLINE static inline
#define COMPILER_BARRIER() __asm__ volatile("" ::: "memory")
#define WAIT_UNTIL(v) ((void)(v))
#define C64_IO1 1u
#define C64_ROML 2u
#define C64_ROMH 4u
#define C64_IO2 8u
#define C64_DMA_LOW 16u
#define C64_DMA_HIGH 32u
#define STATUS_LED_OFF 64u
#define STATUS_LED_ON 128u
#define CRT_PORT_NONE 256u
#define CRT_PORT_16K 512u
#define CRT_PORT_8K 1024u
#define CRT_PORT_ULTIMAX 2048u
#define C64_DATA_WRITE(v) (data_out=(v))
#define C64_CRT_CONTROL(v) (control_out=(v))
#define C64_INSTALL_HANDLER(v) (handler=(v))
#define C64_DMA_HANDLER_ENABLE() ((void)0)
#define C64_HANDLER_ENABLE() ((void)0)
#define C64_INTERFACE_DISABLE() (interface_disabled=1)
#define C64_BUS_HANDLER(name) void name##_handler(void){}
#define C64_DMA_BUS_HANDLER(name) void name##_dma_handler(void){}
#define C64_VIC_BUS_HANDLER(name) void name##_pal_handler(void){} void name##_ntsc_handler(void){}
static void c64_dma_interface_enable_no_config(void){assert(interface_disabled);interface_disabled=0;resumes++;}
#include "../../firmware/cartridges/banked_crt.c"
#include "../../firmware/cartridges/easyflash.c"
typedef u32 FSIZE_t;
typedef struct {u8 *bytes; u32 size,position;} FIL;
static FIL fixture,easyflash_rom_file;
static bool easyflash_rom_file_open;
static FSIZE_t easyflash_rom_offset[256][2];
static u32 fail_at=UINT32_MAX, eapi_installs;
#define MD16_OFFSET_INVALID UINT32_MAX
#define CRT_C64_SIGNATURE "C64 CARTRIDGE   "
#define CRT_C128_SIGNATURE "C128 CARTRIDGE  "
#define CRT_CHIP_SIGNATURE "CHIP"
#define CRT_VERSION_1_0 0x100
#define CRT_VERSION_2_0 0x200
#define EAPI_OFFSET 0x3800
#define FA_READ 0
#define __REV(v) __builtin_bswap32(v)
#define __REV16(v) __builtin_bswap16(v)
#define wrn(...) ((void)0)
#define err(...) ((void)0)
#define log(...) ((void)0)
static u32 file_read(FIL *f,void *p,u32 n){if(f->position>=fail_at)return 0;u32 left=f->size-f->position;if(n>left)n=left;memcpy(p,f->bytes+f->position,n);f->position+=n;return n;}
static bool file_seek(FIL *f,u32 p){if(p>f->size)return false;f->position=p;return true;}
static bool file_open(FIL *f,const char *name,u8 mode){(void)name;(void)mode;*f=fixture;return true;}
static void file_close(FIL *f){(void)f;}
static bool chdir_last(void){return true;}
static void crt_buf_invalidate(void){}
static void crt_buf_valid(u8 banks){assert(banks<=64);}
static void crt_install_eapi(u16 type){assert(type==CRT_EASYFLASH);eapi_installs++;}
#define f_tell(f) ((f)->position)
#define f_size(f) ((f)->size)
#define f_eof(f) ((f)->position==(f)->size)
#include "easyflash-loader-under-test.h"
static void be16(u8 *p,u16 v){p[0]=v>>8;p[1]=v;}
static void be32(u8 *p,u32 v){p[0]=v>>24;p[1]=v>>16;p[2]=v>>8;p[3]=v;}
static void make_fixture(unsigned banks){free(fixture.bytes);fixture.size=64+banks*2*(16+8192);fixture.bytes=calloc(1,fixture.size);fixture.position=0;
 memcpy(fixture.bytes,CRT_C64_SIGNATURE,16);be32(fixture.bytes+16,64);be16(fixture.bytes+20,0x100);be16(fixture.bytes+22,32);fixture.bytes[24]=1;
 for(unsigned bank=0;bank<banks;bank++)for(unsigned half=0;half<2;half++){u8 *p=fixture.bytes+64+(bank*2+half)*(16+8192);memcpy(p,"CHIP",4);be32(p+4,16+8192);be16(p+8,2);be16(p+10,bank);be16(p+12,half?0xa000:0x8000);be16(p+14,8192);memset(p+16,bank,8192);p[17]=half;p[18]=bank^0x5a;}
 fail_at=UINT32_MAX;
}
static unsigned misses;
static void select_bank(u8 bank){u8 previous=banked_crt_active_slot;u32 mode=banked_crt_resume_control;
 efx_write_handler(C64_IO2,0xde00,bank);
 if(banked_crt_refill_state==BANKED_REFILL_REQUESTED){u16 b;u8 slot,*p;misses++;assert(!banked_crt_refill_claim(&b,&slot,&p));banked_crt_dma_bus_handler();assert(interface_disabled);assert(banked_crt_refill_claim(&b,&slot,&p)&&b==bank&&slot!=previous);assert(easyflash_rom_read_bank(b,p));assert(banked_crt_refill_publish(b,slot,true));assert(!interface_disabled&&banked_crt_active_slot==previous);banked_crt_dma_bus_handler();assert(handler==efx_pal_handler);assert(control_out==(C64_DMA_HIGH|mode));}
 assert(!banked_crt_fatal_error&&banked_crt_refill_state==BANKED_REFILL_IDLE);
 assert(crt_ptr[0]==bank&&crt_ptr[8192]==bank&&crt_ptr[8193]==1&&crt_ptr[2]==(u8)(bank^0x5a));
}
int main(void){memcpy(cfg_file.file,"test.crt",9);for(unsigned i=0;i<64;i++)crt_banks[i]=memory[i];
 make_fixture(64);assert(load_easyflash_rom()&&!ef_extended&&ef_bank_mask==63&&eapi_installs==1&&!easyflash_rom_file_open);
 ef_write_handler(C64_IO2,0xde00,255);assert(crt_ptr==crt_banks[63]);
 for(unsigned banks=128;banks<=256;banks*=2){make_fixture(banks);assert(load_easyflash_rom()&&ef_extended&&ef_bank_mask==banks-1&&easyflash_rom_file_open);ef_init();
  for(unsigned pass=0;pass<4;pass++)for(unsigned i=0;i<banks;i++)select_bank((u8)(pass&1?banks-1-i:i));
  for(unsigned mode=0;mode<8;mode++){u8 data=(mode&4?0x80:0)|4|(mode&3);efx_write_handler(C64_IO2,0xde02,data);u32 before=control_out;select_bank(banks-1);assert((control_out&~C64_DMA_HIGH)==before);}
  efx_write_handler(C64_IO1|C64_ROML|C64_ROMH,0xdf61,0xab);assert(efx_read_handler(C64_IO1|C64_ROML|C64_ROMH,0xdf61)&&data_out==0xab);
  assert(efx_read_handler(C64_IO1|C64_IO2|C64_ROMH,0x8000)&&data_out==banks-1);
  assert(efx_vic_read_handler(C64_ROMH,efx_early_vic_handler(0xa001))&&data_out==1);
 }
 // Missing banks are erased; duplicates, truncation and bank 256 are rejected.
 make_fixture(256);fixture.size-=2*(16+8192);be16(fixture.bytes+64+10,255);assert(load_easyflash_rom());select_bank(128);assert(crt_ptr[0]==128);
 make_fixture(128);be16(fixture.bytes+64+10,256);assert(!load_easyflash_rom());
 make_fixture(128);fixture.size--;assert(!load_easyflash_rom());
 make_fixture(128);be16(fixture.bytes+64+2*(16+8192)+10,0);assert(!load_easyflash_rom());
 make_fixture(128);memcpy(fixture.bytes+64+(16+8192)+16+0x1800,"eapi",4);assert(!load_easyflash_rom());
 make_fixture(256);assert(load_easyflash_rom());efx_write_handler(C64_IO2,0xde00,255);banked_crt_dma_bus_handler();u16 bank;u8 slot,*p;assert(banked_crt_refill_claim(&bank,&slot,&p));fail_at=0;assert(!easyflash_rom_read_bank(bank,p));assert(!banked_crt_refill_publish(bank,slot,false));assert(!banked_crt_fatal_error);banked_crt_dma_bus_handler();assert(banked_crt_fatal_error&&control_out==(C64_DMA_HIGH|STATUS_LED_OFF|CRT_PORT_NONE));
 assert(misses>500&&resumes>500);free(fixture.bytes);
 printf("PASS KFF2 EasyFlash: 1/2/4MB actual loaders, 1536 bank selections, %u misses, bank 255, controls/IO2/VIC, malformed CRTs and failed SD recovery\n",misses);
}
