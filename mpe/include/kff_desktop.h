/* HamsterOS native host extension. The ABI 8 game table remains unchanged. */
#ifndef KFF_DESKTOP_H
#define KFF_DESKTOP_H
#include "kff_mpe.h"
#include "hos_settings.h"
#define KFM_DESKTOP_MAGIC 0x31534f48u
typedef struct { char name[96]; uint32_t size; uint8_t directory; } KfmDesktopFile;
/* Bounded live IEC directory page, CD command, or PRG launch (operations 1-3).
 * Entries are eight 20-byte PETSCII records, identical to the desktop worker. */
typedef struct {
    uint32_t bytes, operation, offset;
    uint8_t device, name_bytes, count, more;
    uint8_t name[32], entries[160];
} KfmDesktopIECRequest;
typedef struct {
    KfmPlatform base;
    uint32_t desktop_magic, desktop_abi;
    int32_t (*list)(const char *,uint32_t,KfmDesktopFile *,uint32_t);
    int32_t (*launch)(const char *);
    int32_t (*classic)(void);
    int32_t (*write_atomic)(const char *,const void *,uint32_t);
    /* Optional tail. Check base.bytes before reading each callback. */
    int32_t (*volume_name)(const char *,char *,uint32_t);
    int32_t (*copy_file)(const char *,const char *);
    int32_t (*remove_file)(const char *);
    const char *firmware_version;
    int32_t (*update_firmware)(const char *,uint32_t,uint32_t);
    int32_t (*setting)(uint16_t,int32_t,HosSetting *);
    int32_t (*sid_pair)(const uint8_t *,uint32_t chips);
    int32_t (*folder)(const char *,uint32_t operation,uint32_t offset,KfmDesktopFile *);
    int32_t (*rename_file)(const char *,const char *,uint8_t directory);
    int32_t (*copy_stream)(const char *,uint32_t,int32_t (*)(void *,uint32_t,void *,uint32_t),void *);
    int32_t (*file_job)(int,uint32_t *,uint32_t *);
    int32_t (*desktop_iec)(KfmDesktopIECRequest *,const uint8_t *,uint32_t);
    /* Read at most 1 MiB with one storage pause; output may be stack memory. */
    int32_t (*read_file)(const char *,uint32_t,void *,uint32_t);
} KfmDesktopPlatform;
#endif
