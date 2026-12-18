/*
 * Layout of the RFDC data in the REU (shared by the firmware and g64conv.r.arm).
 * See the comment in utilities/g64conv/g64conv.c.
 */
#ifndef RFDC_LAYOUT_H
#define RFDC_LAYOUT_H

#define RFDC_CAP        0x60000
#define RFDC_INFO       0x5ff00
#define RFDC_INFO_SIZE  (8 + 41)
#define RFDC_INFO_USED  8           // used[0..40]; byte 7 = number of tracks
#define RFDC_JOB        0x5ff40     // job block from the file option (menu_utilities.c)
#define RFDC_JOB_SIZE   48
#define RFDC_RET        0x5ff80     // folder/file to return to after the job (R-M)
#define RFDC_RET_SIZE   128
// The same for a D81 (RFDC1581): after the D81 and its error table ($0C8C80)
#define RFDC81_JOB      0xc9000
#define RFDC81_RET      0xc9040
#define RFDC_HDR        10
#define RFDC_DATA       325

#endif
