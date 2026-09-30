/* SPDX-License-Identifier: MIT
 * Exercise the production browser with an intentionally unsorted SD directory.
 * Only SD enumeration, file actions and screen output are mocked. The launcher
 * transport uses its production send/receive functions and shared data buffer.
 */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef int8_t s8;
#include "firmware/fatfs/ff.h"
typedef DIR DIR_t;
#undef FILE_UNKNOWN /* Windows header macro conflicts with the firmware enum. */
#include "firmware/file_types.h"
#include "launcher/dir.h"
#include "launcher/screen.h"
#define sprint sprintf
#define err(...) ((void)0)
static void led_on(void) {}
static unsigned char dat_buf[65536], crt_buf[1048576];
static char scratch_buf[256];
static FILINFO input[540], expected[540];
static unsigned input_count, expected_count, reads;
static int read_error = -1;
static u16 wire_read, wire_write;
static bool directory_header;
#define KFF_BUF dat_buf
#define KFF_READ_PTR wire_read
#define KFF_WRITE_PTR wire_write
#include "browser-wire.inc"
static Directory client, *dir = &client;
static unsigned colors[23], highlights[23], current_color, current_reverse;
static char chosen[256];
enum {SELECT_FLAG_MOUNT=2, SELECT_FLAG_DELETE=16};

FRESULT f_opendir(DIR *d, const TCHAR *name)
{ (void)name; d->dptr=0; return FR_OK; }
FRESULT f_findnext(DIR *d, FILINFO *f)
{
    reads++;
    if (read_error >= 0 && (int)d->dptr >= read_error) return FR_DISK_ERR;
    while (d->dptr < input_count) {
        *f=input[d->dptr++];
        size_t n=strcspn(d->pat, "*");
        if (!strncasecmp(f->fname,d->pat,n)) return FR_OK;
    }
    memset(f,0,sizeof(*f)); return FR_OK;
}
FRESULT f_closedir(DIR *d) { (void)d; return FR_OK; }
#include "filesystem-browser.inc"
#include "firmware/menu_sd.h"
#include "firmware/menu_sd_sort.c"
static void fail_to_read_sd(void) { assert(!"Unexpected SD failure"); }
static void to_petscii_pad(char *out,const char *in,u8 n)
{ size_t len=strlen(in); if(len>n)len=n; memset(out,' ',n); memcpy(out,in,len); }
static void send_page_end(void)
{ char end[ELEMENT_LENGTH]={0}; c64_send_data(end,sizeof(end)); }
static u8 handle_page_end(void) { send_page_end(); return CMD_READ_DIR_PAGE; }
static u8 get_file_type(FILINFO *f) { return f->fattrib&AM_DIR?FILE_DIR:FILE_MPE; }
static u8 sd_handle_dir(SD_STATE *s) { (void)s; return CMD_READ_DIR; }
static u8 sd_handle_change_dir(SD_STATE *s,char *name,bool old)
{ (void)s; (void)old; strcpy(chosen,name); return CMD_READ_DIR; }
static u8 handle_file_options(const char *name,u8 type,u8 row)
{ (void)type; (void)row; strcpy(chosen,name); return CMD_MENU; }
static u8 sd_handle_delete_file(const char *name)
{ strcpy(chosen,name); return CMD_MENU; }
static u8 sd_handle_load(SD_STATE *s,const char *name,u8 type,u8 flags,u8 row)
{ (void)s; (void)type; (void)flags; (void)row; strcpy(chosen,name); return CMD_WAIT_SYNC; }
#include "menu-browser.inc"
void kff_receive_data(void *out,uint16_t n)
{
    assert(n==ELEMENT_LENGTH && wire_read+n<=wire_write);
    for(unsigned i=0;i<n;i++)((u8*)out)[i]=kff_receive_byte();
    ((char*)out)[n]=0;
}
#include "launcher/dir.c"
unsigned char textcolor(unsigned char c) { current_color=c; return 0; }
unsigned char revers(unsigned char r) { current_reverse=r; return 0; }
void cputsxy(unsigned char x,unsigned char y,const char *s)
{ assert(x==1 && y>=1 && y<=23 && strlen(s)==38); colors[y-1]=current_color; highlights[y-1]=current_reverse; }
#include "print-element.inc"

static int reference_order(const void *ap,const void *bp)
{
    const FILINFO *a=ap,*b=bp;
    int ad=!!(a->fattrib&AM_DIR),bd=!!(b->fattrib&AM_DIR);
    if(ad!=bd)return bd-ad;
    int cmp=strcasecmp(a->fname,b->fname);
    return cmp?cmp:strcmp(a->fname,b->fname);
}
static void add(const char *name,unsigned attr)
{ FILINFO *f=&input[input_count++]; memset(f,0,sizeof(*f)); strcpy(f->fname,name); f->fattrib=attr; f->fsize=1234; }
static void reference(const char *prefix)
{
    expected_count=0;
    for(unsigned i=0;i<input_count;i++) {
        FILINFO *f=&input[i];
        if(f->fname[0]=='.'||(f->fattrib&(AM_HID|AM_SYS)))continue;
        if(strncasecmp(f->fname,prefix,strlen(prefix)))continue;
        expected[expected_count++]=*f;
    }
    qsort(expected,expected_count,sizeof(*expected),reference_order);
}
static void reset_page(void) { wire_read=wire_write=0; directory_header=false; memset(&client,0,sizeof(client)); }
static void check_page(unsigned page,bool root)
{
    unsigned count,start=page*23,remaining=expected_count+!root-start;
    if(directory_header) {
        readDir(&client);count=client.no_of_elements;
        assert(!strcmp(client.name," /GAMES"));directory_header=false;
    } else count=readDirPage(&client);
    if(remaining>23)remaining=23;
    assert(count==remaining);
    for(unsigned row=0;row<count;row++)
        if((u8)client.elements[row][0]==SELECTED_ELEMENT ||
           (u8)client.elements[row][0]==SELECTED_DIRECTORY_ELEMENT)
            assert(client.selected==row);
    for(unsigned row=0;row<count;row++) {
        bool parent=!root && !page && !row;
        FILINFO *f=parent?NULL:&expected[start+row-!root];
        bool folder=parent||(f->fattrib&AM_DIR);
        char text[33]; to_petscii_pad(text,parent?"..":f->fname,32); text[32]=0;
        assert(!memcmp(client.elements[row]+1,text,32));
        assert((u8)client.elements[row][0]==(folder?DIRECTORY_ELEMENT:NORMAL_ELEMENT) ||
               (u8)client.elements[row][0]==(folder?SELECTED_DIRECTORY_ELEMENT:SELECTED_ELEMENT));
        dir->selected=row;
        printElement(row);
        assert(colors[row]==(folder?DIRC:TEXTC) && highlights[row]);
        dir->selected=255; printElement(row);
        assert(colors[row]==(folder?DIRC:TEXTC) && !highlights[row]);
        chosen[0]=0;
        sd_handle_select(&sd_state,SELECT_FLAG_OPTIONS,row);
        assert(!strcmp(chosen,parent?"..":f->fname));
    }
}
static void browse(bool root)
{
    memset(&sd_state,0,sizeof(sd_state)); sd_state.in_root=root;
    sd_dir_open(&sd_state); reset_page();
    char name[DIR_NAME_LENGTH]={0};strcpy(name," /GAMES");
    c64_send_data(name,sizeof(name));directory_header=true;
    sd_send_page(&sd_state,3);
    unsigned pages=(expected_count+!root+22)/23;
    check_page(0,root);
    for(unsigned p=1;p<pages;p++) {reset_page(); sd_handle_dir_next_page(&sd_state); assert(sd_state.page_no==p); check_page(p,root);}
    for(unsigned p=pages-1;p>0;p--) {reset_page(); sd_handle_dir_prev_page(&sd_state); assert(sd_state.page_no==p-1); check_page(p-1,root);}
}
int main(void)
{
    memset(crt_buf,0x5a,sizeof(crt_buf));
    add("zebra.mpe",0); add("beta",AM_DIR); add("alpha.mpe",0); add("ZOO",AM_DIR);
    add("Alpha",AM_DIR); add(".hidden",0); add("system",AM_SYS); add("hidden",AM_HID);
    for(int i=509;i>=0;i--) {char name[256]; sprintf(name,"%s%03d%s",i%2?"Game":"game",i,i%5?".mpe":""); add(name,i%5?0:AM_DIR);}
    add("Long filename with the same first thirty-two characters A.mpe",0);
    add("Long filename with the same first thirty-two characters B.mpe",0);
    reference(""); browse(true); browse(false);
    reference("game"); memset(&sd_state,0,sizeof(sd_state)); sd_state.in_root=true; strcpy(sd_state.search,"game");
    sd_dir_open(&sd_state); assert(!strcmp(sd_state.search,"game*")); reset_page(); sd_send_page(&sd_state,2); check_page(0,true);
    /* Changing users of the scratch buffer must not retain stale sort data. */
    sd_directory_close(&sd_state.end_page); memset(dat_buf,0xcc,sizeof(dat_buf));
    SD_DIRECTORY cursor; FILINFO f; assert(sd_directory_open(&cursor,"game*"));
    for(unsigned i=0;i<expected_count;i++){assert(sd_directory_read(&cursor,&f)); assert(!strcmp(f.fname,expected[i].fname));}
    assert(sd_directory_read(&cursor,&f)&&!f.fname[0]);
    assert(sd_directory_close(&cursor));
    input_count=0; assert(sd_directory_open(&cursor,"")); assert(sd_directory_read(&cursor,&f)&&!f.fname[0]);
    read_error=0; assert(sd_directory_open(&cursor,"")); assert(!sd_directory_read(&cursor,&f));
    for(unsigned i=0;i<sizeof(crt_buf);i++)assert(crt_buf[i]==0x5a);
    printf("PASS: real shared-buffer launcher transport, 517 visible entries, folders first, alphabetical names, all pages forward/back, full-name selection, search, row colors/highlights, scratch reuse, SD errors, CRT preservation (%u reads)\n",reads);
    return 0;
}
