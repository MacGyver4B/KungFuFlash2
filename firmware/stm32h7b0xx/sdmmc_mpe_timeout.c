/* SPDX-License-Identifier: MIT
 * MHS MPE-only SD polling deadline. Included by diskio.c. */
static bool sdmmc_mpe_guard, sdmmc_mpe_timed_out;
static u32 sdmmc_mpe_started, sdmmc_mpe_timeout_stage;

static void sdmmc_mpe_begin(void)
{
    sdmmc_mpe_started = TIM2->CNT;
    sdmmc_mpe_guard = true;
    /* Keep a failed controller latched until the firmware restarts. */
}

static void sdmmc_mpe_end(void)
{
    sdmmc_mpe_guard = false;
}

FORCE_INLINE bool sdmmc_mpe_expired(u32 stage)
{
    if (!sdmmc_mpe_guard) return false;
    if (sdmmc_mpe_timed_out) return true;
    if ((u32)(TIM2->CNT - sdmmc_mpe_started) < 2000000u) return false;
    sdmmc_mpe_timed_out = true;
    sdmmc_mpe_timeout_stage = stage;
    /* A stalled command/data machine cannot be trusted for further IO.
     * Reset the peripheral without waiting on its status flags, then let
     * FatFs unwind and release the C64 to display E9. Menu/reset reinitializes. */
    dstatus = STA_NOINIT;
    RCC->AHB2RSTR |= RCC_AHB2RSTR_SDMMC2RST;
    (void)RCC->AHB2RSTR;
    RCC->AHB2RSTR &= ~RCC_AHB2RSTR_SDMMC2RST;
    (void)RCC->AHB2RSTR;
    return true;
}
