/* Execute production EF/EF3 callbacks, CHIP admission and the shared SD cache. */
#include <assert.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef int32_t s32; typedef int8_t s8;
typedef uint32_t FSIZE_t;
typedef struct {u8 *data; u32 bytes,position; bool open;} FIL;
static bool present[256][2];
static u8 *disk; static u32 disk_bytes,reads,seeks,opens,closes,restarts,misses;
static bool running,in_callback,interface_disabled,short_read,seek_failed;
static u8 crt_buf[1048576],crt_ram_buf[32768],*crt_banks[64],*crt_ptr,data_out,launcher[16384];
static char scratch_buf[16384];
static u32 control_out,waits;
static void (*installed_handler)(void);
static struct {u32 COMP1;} dwt={249};
#define DWT (&dwt)
#define FORCE_INLINE static inline
#define COMPILER_BARRIER() __asm__ volatile("" ::: "memory")
#define WAIT_UNTIL(v) (waits++)
#define C64_IO1 1u
#define C64_ROML 2u
#define C64_ROMH 4u
#define C64_IO2 8u
#define C64_DMA_LOW 16u
#define C64_DMA_HIGH 32u
#define STATUS_LED_OFF 64u
#define STATUS_LED_ON 128u
#define C64_EXROM_HIGH 256u
#define C64_EXROM_LOW 512u
#define C64_GAME_HIGH 1024u
#define C64_GAME_LOW 2048u
#define CRT_PORT_NONE (C64_EXROM_HIGH|C64_GAME_HIGH)
#define CRT_PORT_ULTIMAX (C64_EXROM_HIGH|C64_GAME_LOW)
#define CRT_PORT_16K (C64_EXROM_LOW|C64_GAME_LOW)
#define CRT_PORT_8K (C64_EXROM_LOW|C64_GAME_HIGH)
#define C64_DATA_WRITE(v) (data_out=(v))
#define C64_CRT_CONTROL(v) (control_out=(v))
#define C64_INSTALL_HANDLER(v) (installed_handler=(v))
#define C64_DMA_HANDLER_ENABLE() ((void)0)
#define C64_HANDLER_ENABLE() ((void)0)
#define C64_INTERFACE_DISABLE() (interface_disabled=true)
#define C64_BUS_HANDLER(name) void name##_handler(void){}
#define C64_DMA_BUS_HANDLER(name) void name##_dma_handler(void){}
#define C64_VIC_BUS_HANDLER(name) void name##_pal_handler(void){} void name##_ntsc_handler(void){}
#define CRT_LAUNCHER launcher
#define EAPI_OFFSET 0x3800
#define EAPI_SIZE 0x300
#define FA_READ 1
#define CRT_C64_SIGNATURE "C64 CARTRIDGE   "
#define CRT_C128_SIGNATURE "C128 CARTRIDGE  "
#define CRT_CHIP_SIGNATURE "CHIP"
#define CRT_VERSION_1_0 0x100
#define CRT_VERSION_2_0 0x200
#define MD16_OFFSET_INVALID ((FSIZE_t)-1)
#define wrn(...) ((void)0)
#define err(...) ((void)0)
#define log(...) ((void)0)
#define dbg(...) ((void)0)
#define __REV(v) __builtin_bswap32(v)
#define __REV16(v) __builtin_bswap16(v)
#define f_tell(f) ((f)->position)
#define f_size(f) ((f)->bytes)
#define f_eof(f) ((f)->position==(f)->bytes)
#include "firmware/file_types.h"
static bool file_open(FIL *f,const char *name,unsigned flags){assert(flags==FA_READ);(void)name;*f=(FIL){disk,disk_bytes,0,true};opens++;return true;}
static void file_close(FIL *f){assert(f->open);f->open=false;closes++;}
static bool file_seek(FIL *f,FSIZE_t at){assert(!in_callback&&f->open);if(running)assert(interface_disabled);seeks++;if(seek_failed||at>f->bytes)return false;f->position=at;return true;}
static u32 file_read(FIL *f,void *out,u32 count){assert(!in_callback&&f->open);if(running)assert(interface_disabled);reads++;if(count>f->bytes-f->position)count=f->bytes-f->position;if(short_read&&count)count--;memcpy(out,f->data+f->position,count);f->position+=count;return count;}
static u32 file_write(FIL *f,const void *data,u32 count){(void)f;(void)data;(void)count;assert(false);return 0;}
static bool chdir_last(void){return true;}
static void crt_buf_invalidate(void){}
static void crt_buf_valid(u8 banks){assert(banks==64);}
static void restart_to_menu(void){restarts++;}
static void convert_to_ascii(char *out,const u8 *in,unsigned count){memcpy(out,in,count);}
static void c64_dma_interface_enable_no_config(void){assert(interface_disabled);interface_disabled=false;}
#include "firmware/cartridges/magic_desk_16.c"
#include "firmware/cartridges/easyflash.c"
#include "firmware/cartridges/easyflash_3.c"
static void crt_init(CFG_CRT_HEADER *header){(void)header;ef_init();}
static void (*crt_get_handler(u32 type,bool vic))(void){assert(type==CRT_EASYFLASH);return vic?ef_pal_handler:ef3_handler;}
#include "easyflash-header-functions.inc"
static FIL magic_desk_16_file;
static bool magic_desk_16_file_open;
static FSIZE_t magic_desk_16_bank_offset[CRT_CACHE_LOGICAL_BANKS];
#include "easyflash-close-function.inc"
#include "firmware/easyflash_extended_loader.c"
#include "easyflash-cache-functions.inc"
static u8 expected(u8 bank,unsigned offset){if(!present[bank][offset>=8192])return 255;return (u8)(bank*29+offset*13+(offset>=8192?71:0));}
static void verify_bank(u8 bank){for(unsigned i=0;i<16384;i++)assert(crt_ptr[i]==expected(bank,i));}
static void setup(bool vic){running=false;magic_desk_16_close_file();short_read=seek_failed=false;assert(load_easyflash_extended());cfg_file.crt.type=CRT_EASYFLASH;cfg_file.crt.exrom=1;cfg_file.crt.game=0;cfg_file.crt.flags=vic?CRT_FLAG_VIC:0;crt_install_handler(&cfg_file.crt);assert(installed_handler==(vic?ef_pal_handler:ef3_handler));assert(control_out==(STATUS_LED_ON|CRT_PORT_ULTIMAX));running=true;}
static void select_bank(u8 bank,bool vic){u8 mapped=bank&magic_desk_16_bank_mask;u8 old=magic_desk_16_active_slot;u32 before=reads+seeks;in_callback=true;if(vic)ef_write_handler(C64_IO2,0xde00,bank);else ef3_write_handler(C64_IO2,0xde00,bank);in_callback=false;assert(reads+seeks==before);
 if(magic_desk_16_refill_state==MD16_REFILL_REQUESTED){misses++;assert(installed_handler==magic_desk_16_dma_handler);magic_desk_16_cache_poll();assert(reads+seeks==before);magic_desk_16_dma_bus_handler();assert(interface_disabled);magic_desk_16_cache_poll();assert(magic_desk_16_active_slot==old&&!interface_disabled);magic_desk_16_dma_bus_handler();assert(installed_handler==(vic?ef_pal_handler:ef3_handler));}
 assert(!magic_desk_16_refill_fatal());verify_bank(mapped);
 assert(ef_read_handler(C64_ROMH,0x8000)&&data_out==expected(mapped,0));assert(ef3_read_handler(C64_ROML,0xbfff)&&data_out==expected(mapped,16383));
}
static u32 mode(unsigned data){bool exrom=data&2,game=(data&4)&&!(data&1);return (data&128?STATUS_LED_ON:STATUS_LED_OFF)|(exrom?(game?CRT_PORT_8K:CRT_PORT_16K):(game?CRT_PORT_NONE:CRT_PORT_ULTIMAX));}
static void reject(void){running=false;magic_desk_16_close_file();unsigned before=opens-closes;assert(!load_easyflash_extended());assert(opens-closes==before&&!easyflash_extended&&!magic_desk_16_started);}
int main(int argc,char **argv){assert(argc==3);FILE *f=fopen(argv[1],"rb");assert(f);fseek(f,0,SEEK_END);disk_bytes=(u32)ftell(f);rewind(f);disk=malloc(disk_bytes);assert(disk&&fread(disk,1,disk_bytes,f)==disk_bytes);fclose(f);for(unsigned at=64;at<disk_bytes;at+=8208){unsigned bank=(disk[at+10]<<8)|disk[at+11];unsigned address=(disk[at+12]<<8)|disk[at+13];assert(bank<256);present[bank][address!=0x8000]=true;}unsigned banks=(unsigned)strtoul(argv[2],0,10);assert(banks==64||banks==128||banks==256);for(unsigned i=0;i<64;i++)crt_banks[i]=crt_buf+i*16384;strcpy(cfg_file.file,"TEST.CRT");FIL probe;file_open(&probe,"TEST.CRT",FA_READ);CRT_HEADER header;assert(crt_load_header(&probe,&header));assert(easyflash_extended_probe(&probe)==(banks>64));assert(f_tell(&probe)==64);
 if(banks==64){magic_desk_16_cache_reset();assert(crt_load_file(&probe,CRT_EASYFLASH)==64);file_close(&probe);for(unsigned data=0;data<256;data++){ef3_write_handler(C64_IO2,0xde00,data);verify_bank((u8)(data&63));ef_write_handler(C64_IO2,0xde00,data);verify_bank((u8)(data&63));}memcpy(crt_buf+EAPI_OFFSET,"eapi",4);memset(launcher+EAPI_OFFSET,0x5a,EAPI_SIZE);crt_install_eapi(CRT_EASYFLASH);assert(!memcmp(crt_buf+EAPI_OFFSET,launcher+EAPI_OFFSET,EAPI_SIZE));puts("PASS ordinary 1 MiB EF/EF3: 256 register values, original mask and EAPI replacement");free(disk);return 0;}
 file_close(&probe);for(unsigned vic=0;vic<2;vic++){setup(vic);for(unsigned data=0;data<256;data++){if(vic)ef_write_handler(C64_IO2,0xde02,data);else ef3_write_handler(C64_IO2,0xde02,data);assert(control_out==mode(data));}for(unsigned bank=0;bank<256;bank++)select_bank((u8)bank,vic);for(unsigned pass=0;pass<3;pass++)for(unsigned bank=0;bank<banks;bank++){unsigned selected=pass&1?banks-1-bank:bank;select_bank((u8)selected,vic);}select_bank((u8)(banks-1),vic);for(unsigned address=0;address<256;address++){ef3_write_handler(C64_IO1,0xdf00+address,address^0x96);assert(ef_read_handler(C64_IO1|C64_ROML|C64_ROMH,0xdf00+address)&&data_out==(u8)(address^0x96));}memcpy(crt_buf+EAPI_OFFSET,"eapi",4);crt_install_eapi(CRT_EASYFLASH);assert(!memcmp(crt_buf+EAPI_OFFSET,"eapi",4));}
 // A failed refill retains the active bank and releases DMA before recovery.
 setup(false);u8 *active=crt_ptr;ef3_write_handler(C64_IO2,0xde00,banks-1);magic_desk_16_dma_bus_handler();short_read=true;magic_desk_16_cache_poll();assert(!magic_desk_16_refill_fatal()&&crt_ptr==active);magic_desk_16_dma_bus_handler();assert(magic_desk_16_refill_fatal()&&control_out==(C64_DMA_HIGH|STATUS_LED_OFF|CRT_PORT_NONE));magic_desk_16_cache_poll();assert(restarts&&!magic_desk_16_file_open);running=false;short_read=false;
 // Reject out-of-range/duplicate chips, bad addresses/lengths and truncation.
 const unsigned offsets[]={74,76,78,68,64+8208+12};const u16 values[]={256,0x9000,4096,0,0x8000};
 for(unsigned i=0;i<5;i++){u8 saved[4];unsigned bytes=i==3?4:2;memcpy(saved,disk+offsets[i],bytes);if(bytes==4)memset(disk+offsets[i],0,4);else{disk[offsets[i]]=values[i]>>8;disk[offsets[i]+1]=values[i];}reject();memcpy(disk+offsets[i],saved,bytes);}
 disk_bytes--;reject();disk_bytes++;seek_failed=true;reject();seek_failed=false;short_read=true;reject();short_read=false;setup(false);magic_desk_16_close_file();assert(opens==closes&&misses>banks&&waits);printf("PASS %u MiB actual EF/EF3 callbacks: every bank/half, highest-bank eviction, modes, RAM, foreground-only reads, failed SD recovery and malformed CRT rejection; %u misses\n",banks/64,misses);free(disk);
}
