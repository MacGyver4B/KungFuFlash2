/*
 * Copyright (c) 2026 Kung Fu Flash 2 contributors
 *
 * This software is provided 'as-is', without any express or implied
 * warranty.  In no event will the authors be held liable for any damages
 * arising from the use of this software.
 *
 * Permission is granted to anyone to use this software for any purpose,
 * including commercial applications, and to alter it and redistribute it
 * freely, subject to the following restrictions:
 *
 * 1. The origin of this software must not be misrepresented; you must not
 *    claim that you wrote the original software. If you use this software
 *    in a product, an acknowledgment in the product documentation would be
 *    appreciated but is not required.
 * 2. Altered source versions must be plainly marked as such, and must not be
 *    misrepresented as being the original software.
 * 3. This notice may not be removed or altered from any source distribution.
 */

/*
 * Shared SD-backed cache for Magic Desk 16 and extended EasyFlash ROM.
 * Images have at most 256 logical 16k banks. Kung Fu Flash 2 has
 * room for 64 banks in crt_buf, so the loader owns the backing file and uses
 * the foreground refill API below. No filesystem operation is performed from
 * a C64 bus interrupt.
 */
#define BANKED_LOGICAL_BANKS  256
#define BANKED_BANK_NONE      0xffff
#define BANKED_CACHE_SLOTS    64
#define BANKED_BANK_SIZE      (16*1024)
#define BANKED_SLOT_NONE      0xff

typedef enum
{
    BANKED_REFILL_IDLE = 0,
    BANKED_REFILL_REQUESTED,
    BANKED_REFILL_HELD,
    BANKED_REFILL_ACTIVE,
    BANKED_REFILL_READY,
    BANKED_REFILL_FAILED
} BANKED_REFILL_STATE;

// Shared between the regular C64 handler and the foreground refill loop.
static volatile u8 banked_crt_bank_valid[BANKED_LOGICAL_BANKS];
static volatile u8 banked_crt_bank_slot[BANKED_LOGICAL_BANKS];
static volatile u16 banked_crt_slot_bank[BANKED_CACHE_SLOTS];
static volatile u32 banked_crt_slot_age[BANKED_CACHE_SLOTS];
static volatile u32 banked_crt_age;
static volatile u8 banked_crt_bank_mask;

static volatile u8 banked_crt_active_slot;
static volatile u16 banked_crt_refill_bank;
static volatile u8 banked_crt_refill_slot;
static volatile u8 banked_crt_refill_state;
static volatile bool banked_crt_started;
static volatile bool banked_crt_fatal_error;

static void (*banked_crt_resume_handler)(void);
static volatile u32 banked_crt_resume_control;
void banked_crt_dma_handler(void);

/******************************************************************************
* Cache setup API used by the CRT loader before the C64 handler is installed
******************************************************************************/
__attribute__((section(".flash"),noinline))
static void banked_crt_cache_reset(void (*handler)(void), u32 control)
{
    banked_crt_resume_handler = handler;
    banked_crt_resume_control = control;
    banked_crt_started = false;
    banked_crt_fatal_error = false;
    banked_crt_age = 0;
    banked_crt_bank_mask = 0;

    banked_crt_active_slot = BANKED_SLOT_NONE;
    banked_crt_refill_bank = BANKED_BANK_NONE;
    banked_crt_refill_slot = BANKED_SLOT_NONE;
    banked_crt_refill_state = BANKED_REFILL_IDLE;

    for (u32 bank = 0; bank < BANKED_LOGICAL_BANKS; bank++)
    {
        banked_crt_bank_valid[bank] = false;
        banked_crt_bank_slot[bank] = BANKED_SLOT_NONE;
    }

    for (u32 slot = 0; slot < BANKED_CACHE_SLOTS; slot++)
    {
        banked_crt_slot_bank[slot] = BANKED_BANK_NONE;
        banked_crt_slot_age[slot] = 0;
    }
}

// Each entry is zero for an invalid logical bank and non-zero for a bank the
// loader found and validated in the CRT image.
__attribute__((section(".flash"),noinline))
static void banked_crt_cache_set_layout(
    const u8 valid[BANKED_LOGICAL_BANKS], u8 bank_mask)
{
    banked_crt_bank_mask = bank_mask;
    for (u32 bank = 0; bank < BANKED_LOGICAL_BANKS; bank++)
    {
        banked_crt_bank_valid[bank] = valid[bank] != 0;
    }
}

// Publish a foreground result and restart the DMA-timed handler on a fresh
// CC4 boundary. This helper is valid only while the C64 interface is quiesced
// in HELD or ACTIVE, so every terminal foreground path must call it.
static void banked_crt_refill_finish(u8 state)
{
    COMPILER_BARRIER();
    banked_crt_refill_state = state;
    COMPILER_BARRIER();
    c64_dma_interface_enable_no_config();
}

FORCE_INLINE void banked_crt_touch_slot(u8 slot)
{
    banked_crt_slot_age[slot] = ++banked_crt_age;
}

// Publish a bank which the loader has already copied into crt_banks[slot].
// Duplicate bank or slot assignments are rejected so malformed layouts cannot
// silently alias cache storage.
__attribute__((section(".flash"),noinline))
static bool banked_crt_cache_publish_loaded(u16 bank, u8 slot)
{
    if (bank >= BANKED_LOGICAL_BANKS || slot >= BANKED_CACHE_SLOTS ||
        !banked_crt_bank_valid[bank] ||
        banked_crt_bank_slot[bank] != BANKED_SLOT_NONE ||
        banked_crt_slot_bank[slot] != BANKED_BANK_NONE)
    {
        return false;
    }

    banked_crt_bank_slot[bank] = slot;
    banked_crt_slot_bank[slot] = bank;
    banked_crt_touch_slot(slot);
    return true;
}

// Select the initial resident bank after the loader has published its cache.
__attribute__((section(".flash"),noinline))
static bool banked_crt_cache_start(u16 initial_bank)
{
    if (initial_bank >= BANKED_LOGICAL_BANKS ||
        !banked_crt_bank_valid[initial_bank])
    {
        banked_crt_fatal_error = true;
        return false;
    }

    u8 slot = banked_crt_bank_slot[initial_bank];
    if (slot >= BANKED_CACHE_SLOTS)
    {
        banked_crt_fatal_error = true;
        return false;
    }

    banked_crt_active_slot = slot;
    banked_crt_touch_slot(slot);
    crt_ptr = crt_banks[slot];

    banked_crt_started = true;
    return true;
}

/******************************************************************************
* Foreground refill API
******************************************************************************/
__attribute__((section(".flash"),noinline))
static bool banked_crt_refill_claim(u16 *bank, u8 *slot, u8 **destination)
{
    // The DMA handler first establishes a cycle-aligned hold and quiesces the
    // C64 timer interrupt. Never begin polling the SD controller before that
    // transition has completed.
    if (banked_crt_refill_state != BANKED_REFILL_HELD)
    {
        return false;
    }

    u8 victim = BANKED_SLOT_NONE;

    // Prefer cache storage that has never been populated.
    for (u32 i = 0; i < BANKED_CACHE_SLOTS; i++)
    {
        if (banked_crt_slot_bank[i] == BANKED_BANK_NONE)
        {
            victim = i;
            break;
        }
    }

    // Otherwise evict the least recently used bank, but never the bank which
    // was active when /DMA stopped the 6510.
    if (victim == BANKED_SLOT_NONE)
    {
        u32 oldest_age = 0xffffffff;
        for (u32 i = 0; i < BANKED_CACHE_SLOTS; i++)
        {
            if (i != banked_crt_active_slot &&
                banked_crt_slot_age[i] < oldest_age)
            {
                oldest_age = banked_crt_slot_age[i];
                victim = i;
            }
        }
    }

    if (victim == BANKED_SLOT_NONE)
    {
        banked_crt_refill_finish(BANKED_REFILL_FAILED);
        return false;
    }

    banked_crt_refill_slot = victim;
    banked_crt_refill_state = BANKED_REFILL_ACTIVE;
    COMPILER_BARRIER();

    *bank = banked_crt_refill_bank;
    *slot = victim;
    *destination = crt_banks[victim];
    return true;
}

// Publish the completed SD read. On failure the old victim mapping is kept;
// the DMA completion handler releases the bus with the cartridge disabled and
// the main loop can observe fatal_error and restart safely.
__attribute__((section(".flash"),noinline))
static bool banked_crt_refill_publish(u16 bank, u8 slot, bool success)
{
    if (banked_crt_refill_state != BANKED_REFILL_ACTIVE ||
        bank != banked_crt_refill_bank ||
        slot != banked_crt_refill_slot)
    {
        banked_crt_refill_finish(BANKED_REFILL_FAILED);
        return false;
    }

    if (!success || !banked_crt_bank_valid[bank])
    {
        banked_crt_refill_finish(BANKED_REFILL_FAILED);
        return false;
    }

    u16 old_bank = banked_crt_slot_bank[slot];
    if (old_bank < BANKED_LOGICAL_BANKS)
    {
        banked_crt_bank_slot[old_bank] = BANKED_SLOT_NONE;
    }

    banked_crt_slot_bank[slot] = bank;
    banked_crt_bank_slot[bank] = slot;
    banked_crt_touch_slot(slot);

    // READY is published last. The DMA handler cannot expose a partially read
    // cache slot to the C64.
    banked_crt_refill_finish(BANKED_REFILL_READY);
    return true;
}

static bool banked_crt_refill_fatal(void)
{
    return banked_crt_fatal_error;
}

/******************************************************************************
* Start a cache miss without doing slow work in the C64 bus ISR
******************************************************************************/
FORCE_INLINE void banked_crt_request_refill(u8 bank)
{
    banked_crt_refill_bank = bank;
    banked_crt_refill_slot = BANKED_SLOT_NONE;

    if (banked_crt_bank_valid[bank])
    {
        banked_crt_refill_state = BANKED_REFILL_REQUESTED;
    }
    else
    {
        banked_crt_refill_state = BANKED_REFILL_FAILED;
    }

    COMPILER_BARRIER();

    // Follow the ordering used by the REU: install and enable the DMA-timed
    // handler before asserting /DMA.
    C64_INSTALL_HANDLER(banked_crt_dma_handler);
    C64_DMA_HANDLER_ENABLE();
    C64_CRT_CONTROL(C64_DMA_LOW);
}

// Cache hits change the ROM pointer without changing cartridge control lines.
FORCE_INLINE void banked_crt_select_bank(u8 bank)
{
    if (banked_crt_fatal_error) return;
    u8 slot = banked_crt_bank_slot[bank];
    if (slot < BANKED_CACHE_SLOTS)
    {
        banked_crt_active_slot = slot;
        banked_crt_touch_slot(slot);
        crt_ptr = crt_banks[slot];
    }
    else banked_crt_request_refill(bank);
}

/******************************************************************************
* DMA hold callback. The foreground loop performs the SD read while this
* handler keeps the 6510 stopped. Completion is applied only while BA is high
* and /DMA is released at phi2 low.
******************************************************************************/
FORCE_INLINE void banked_crt_dma_bus_handler(void)
{
    u8 state = banked_crt_refill_state;

    if (state == BANKED_REFILL_REQUESTED)
    {
        // /DMA has reached a BA-high CPU cycle. Finish that cycle before
        // suppressing the 1 MHz timer interrupt which would otherwise compete
        // with the polling SDMMC transfer. /DMA remains asserted throughout.
        u32 phi2_low = DWT->COMP1;
        COMPILER_BARRIER();
        WAIT_UNTIL(phi2_low);
        C64_INTERFACE_DISABLE();

        COMPILER_BARRIER();
        banked_crt_refill_state = BANKED_REFILL_HELD;
        return;
    }

    if (state != BANKED_REFILL_READY && state != BANKED_REFILL_FAILED)
    {
        return;
    }

    bool success = state == BANKED_REFILL_READY;
    if (success)
    {
        u16 bank = banked_crt_refill_bank;
        u8 slot = banked_crt_refill_slot;
        if (bank >= BANKED_LOGICAL_BANKS || slot >= BANKED_CACHE_SLOTS ||
            banked_crt_bank_slot[bank] != slot)
        {
            success = false;
        }
        else
        {
            banked_crt_active_slot = slot;
            crt_ptr = crt_banks[slot];
        }
    }

    u32 phi2_low = DWT->COMP1;
    COMPILER_BARRIER();
    WAIT_UNTIL(phi2_low);

    C64_INSTALL_HANDLER(banked_crt_resume_handler);
    C64_HANDLER_ENABLE();

    banked_crt_refill_bank = BANKED_BANK_NONE;
    banked_crt_refill_slot = BANKED_SLOT_NONE;
    banked_crt_refill_state = BANKED_REFILL_IDLE;

    if (success)
    {
        C64_CRT_CONTROL(C64_DMA_HIGH|banked_crt_resume_control);
    }
    else
    {
        C64_CRT_CONTROL(C64_DMA_HIGH|STATUS_LED_OFF|CRT_PORT_NONE);
        COMPILER_BARRIER();
        banked_crt_fatal_error = true;
    }
}

C64_DMA_BUS_HANDLER(banked_crt)
