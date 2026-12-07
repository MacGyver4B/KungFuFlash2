/*
 * Kung Fu Flash 2 high-level emulation (HLE) for VICE - library glue
 * (kff2hle_lib.c: not kff2hle.c, which is the module of VICE)
 *
 * Implements the kff2hle_* functions of kff2hle-api.h. The firmware itself
 * (firmware_hle.o) has its .data and .bss sections renamed to kff2hle_data
 * and kff2hle_bss by the Makefile, so a firmware restart can reset them
 * like an MCU reset does on the real hardware. The persistent buffers
 * (.uninit/.sram sections: REU, KFF RAM, menu signature, ...) are kept.
 *
 * This file is not part of the reset data.
 */

#include <setjmp.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "kff2hle-api.h"

const kff2hle_host_t *kff2hle_host;
bool kff2hle_power_on;

static jmp_buf kff2hle_jmp;
static bool kff2hle_quitting;
static uint8_t *kff2hle_data_backup;

// Section limits provided by the linker (weak: a section may be empty)
extern uint8_t __start_kff2hle_data[] __attribute__((weak));
extern uint8_t __stop_kff2hle_data[] __attribute__((weak));
extern uint8_t __start_kff2hle_bss[] __attribute__((weak));
extern uint8_t __stop_kff2hle_bss[] __attribute__((weak));

// Firmware (firmware_hle.c)
void kff2hle_fw_main(void);
uint8_t *kff2hle_fw_ram(void);
uint8_t *kff2hle_fw_buf(void);

// Launcher ROM (generated from the launcher build)
extern const uint8_t kff2hle_launcher_bin[];

static size_t kff2hle_data_size(void)
{
    return __start_kff2hle_data ? (size_t)(__stop_kff2hle_data -
                                           __start_kff2hle_data) : 0;
}

static size_t kff2hle_bss_size(void)
{
    return __start_kff2hle_bss ? (size_t)(__stop_kff2hle_bss -
                                          __start_kff2hle_bss) : 0;
}

// Copy of whole sections: with AddressSanitizer they contain red zones
__attribute__((no_sanitize("address")))
static void kff2hle_copy(uint8_t *dst, const uint8_t *src, size_t len)
{
    while (len--)
    {
        *dst++ = *src++;
    }
}

__attribute__((no_sanitize("address")))
static void kff2hle_clear(uint8_t *dst, size_t len)
{
    while (len--)
    {
        *dst++ = 0;
    }
}

unsigned int kff2hle_api_version(void)
{
    return KFF2HLE_API_VERSION;
}

uint8_t *kff2hle_ram(void)
{
    return kff2hle_fw_ram();
}

uint8_t *kff2hle_buf(void)
{
    return kff2hle_fw_buf();
}

const uint8_t *kff2hle_launcher(void)
{
    return kff2hle_launcher_bin;
}

// Firmware restart (MCU reset on the real hardware)
void kff2hle_restart(void)
{
    longjmp(kff2hle_jmp, 1);
}

// VICE exits
void kff2hle_quit(void)
{
    kff2hle_quitting = true;
    longjmp(kff2hle_jmp, 1);
}

void kff2hle_main(const kff2hle_host_t *host)
{
    kff2hle_host = host;
    kff2hle_quitting = false;
    kff2hle_power_on = true;

    if (host->api_version != KFF2HLE_API_VERSION)
    {
        if (host->log)
        {
            host->log("KFF2 HLE: API version mismatch");
        }
        while (!(host->wait(0, 0) & KFF2HLE_EV_QUIT));
        return;
    }

    // Initial values of the firmware data, restored on every restart
    size_t data_size = kff2hle_data_size();
    free(kff2hle_data_backup);
    kff2hle_data_backup = malloc(data_size ? data_size : 1);
    if (!kff2hle_data_backup)
    {
        return;
    }
    kff2hle_copy(kff2hle_data_backup, __start_kff2hle_data, data_size);

    if (setjmp(kff2hle_jmp))
    {
        if (kff2hle_quitting)
        {
            free(kff2hle_data_backup);
            kff2hle_data_backup = NULL;
            return;
        }

        if (host->log)
        {
            host->log("KFF2 HLE: firmware restart");
        }
        kff2hle_copy(__start_kff2hle_data, kff2hle_data_backup, data_size);
        kff2hle_clear(__start_kff2hle_bss, kff2hle_bss_size());
        kff2hle_power_on = false;
    }

    kff2hle_fw_main();      // Does not return
}
