/* Shared GUI/native disk selection. /disk.d64 runs the first PRG;
 * /disk.d64/#N selects the Nth nonempty directory entry (one based).
 * Names remain display text; duplicate and PETSCII names never become paths. */
#ifndef HOS_DISK_PATH_H
#define HOS_DISK_PATH_H
#include <stdint.h>
#include <string.h>
static inline __attribute__((always_inline)) int hos_disk_suffix(const char *path,size_t n){
    return n>=5&&path[n-4]=='.'&&(path[n-3]|32)=='d'&&
        ((path[n-2]=='6'&&path[n-1]=='4')||(path[n-2]=='7'&&path[n-1]=='1')||(path[n-2]=='8'&&path[n-1]=='1'));
}
static inline __attribute__((always_inline)) int hos_disk_path(const char *path,char *image,unsigned capacity,uint16_t *entry){
    if(!path||path[0]!='/')return 0;
    size_t n=strnlen(path,256);if(n==256)return -1;
    const char *slash=strrchr(path,'/');unsigned selected=0;
    if(slash&&slash[1]=='#'&&hos_disk_suffix(path,(size_t)(slash-path))){
        const char *p=slash+2;if(!*p)return -1;
        for(;*p;p++){if(*p<'0'||*p>'9'||selected>6553)return -1;selected=selected*10+(unsigned)(*p-'0');if(selected>65533)return -1;}
        if(!selected)return -1;n=(size_t)(slash-path);
    }
    if(!hos_disk_suffix(path,n))return 0;
    if(n+2>capacity)return -1;memcpy(image,path,n);image[n]=0;*entry=(uint16_t)selected;return 1;
}
#endif
