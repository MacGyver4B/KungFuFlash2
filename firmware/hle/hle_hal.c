/*
 * Kung Fu Flash 2 high-level emulation (HLE) for VICE
 *
 * Replacement for stm32h7b0xx/hal.c (incl. c64_interface.c, diskio.c,
 * usb.c, usart.c and flash.c). The firmware runs as a library inside VICE,
 * see kff2hle-api.h. Everything that touches hardware is mapped to the host
 * functions provided by VICE.
 *
 * This software is provided 'as-is', without any express or implied
 * warranty. Altered source version of the Kung Fu Flash 2 firmware.
 */

#include <stdlib.h>
#include "kff2hle-api.h"
#include "hal.h"
#include "print.h"

// Launcher ROM, embedded by the HLE build (see Makefile); the real firmware
// has it in flash at FLASH_BASE + 112k
extern const u8 kff2hle_launcher_bin[];
#define FLASH_BASE ((uintptr_t)kff2hle_launcher_bin - (uintptr_t)(112*1024))

static void flash_sector_program(u32 sector, void *dest, const void *src,
                                 size_t bytes)
{
    (void)sector; (void)dest; (void)src; (void)bytes;   // No firmware update
}

/******************************************************************************
* Glue (kff2hle_lib.c, not part of the firmware data that is reset on restart)
******************************************************************************/
extern const kff2hle_host_t *kff2hle_host;
extern bool kff2hle_power_on;
void kff2hle_restart(void) __attribute__((noreturn));
void kff2hle_quit(void) __attribute__((noreturn));

#define HOST kff2hle_host

static void hle_log(const char *text)
{
    if (HOST && HOST->log)
    {
        (HOST->log)(text);     // log is a macro of the firmware
    }
}

/******************************************************************************
* Hardware constants used by the firmware
******************************************************************************/
#define C64_EXROM_LOW   (1 << 0)
#define C64_EXROM_HIGH  (1 << 1)
#define C64_GAME_LOW    (1 << 2)
#define C64_GAME_HIGH   (1 << 3)
#define STATUS_LED_ON   (1 << 4)
#define STATUS_LED_OFF  (1 << 5)

#define MENU_BTN        (1 << 7)
#define SPECIAL_BTN     (1 << 8)
#define C64_RESET       (1 << 9)

#define C64_CRT_CONTROL(state) hle_crt_control(state)

/******************************************************************************
* Waiting: the only place where the firmware gives control back to VICE
******************************************************************************/
#define HLE_EVENTS  (KFF2HLE_EV_COMMAND|KFF2HLE_EV_BUTTON|   \
                     KFF2HLE_EV_C64RESET|KFF2HLE_EV_PLUG)

static bool hle_menu_button_irq;    // Menu button restarts to menu
static bool hle_reset_detect;       // C64 reset restarts the firmware
static u64 hle_timer_deadline;      // 0 = no timer running
static u64 hle_timer_period;        // reload value like SysTick (periodic)
static bool hle_own_reset;          // C64 reset by the firmware itself
static bool hle_crt_attached;       // Cartridge started in VICE

static u64 hle_clk(void)
{
    return HOST->clk();
}

static u64 hle_ms_to_clk(u32 ms)
{
    return ((u64)ms * HOST->cycles_per_second) / 1000;
}

static u64 hle_us_to_clk(u32 us)
{
    return ((u64)us * HOST->cycles_per_second) / 1000000;
}

// Like the interrupts of the real hardware: menu button and C64 reset
static void hle_handle_events(unsigned int events)
{
    if (events & KFF2HLE_EV_QUIT)
    {
        kff2hle_quit();             // Never returns, leaves kff2hle_main()
    }

    if (hle_menu_button_irq && (events & KFF2HLE_EV_BUTTON) &&
        (HOST->buttons() & KFF2HLE_BTN_MENU))
    {
        restart_to_menu();
    }

    // Menu button with a cartridge running in VICE: the KFF2 is plugged in
    // again, the button may already be released
    if (hle_menu_button_irq && hle_crt_attached &&
        (events & KFF2HLE_EV_PLUG) && HOST->plugged())
    {
        restart_to_menu();
    }

    if (hle_own_reset && (events & KFF2HLE_EV_C64RESET))
    {
        // Reset done by the firmware itself (c64_reset)
        hle_own_reset = false;
        events &= ~KFF2HLE_EV_C64RESET;
    }

    if (hle_reset_detect && (events & KFF2HLE_EV_C64RESET))
    {
        system_restart();
    }
}

static bool hle_trace;               // KFF2HLE_TRACE set: log every wait
static u32 hle_polls;               // Timer checks since the last wait

static unsigned int hle_wait(unsigned int events, u64 until_clk)
{
    unsigned int result = HOST->wait(events, until_clk);
    hle_polls = 0;
    if (hle_trace)
    {
        char buf[128];
        sprint(buf, "wait %x until %u -> %x at %u, cmd %x", events,
               (u32)until_clk, result, (u32)hle_clk(), crt_ram_buf[1]);
        hle_log(buf);
    }
    hle_handle_events(result);
    return result;
}

// Give control to VICE until something happens that the firmware may be
// waiting for. A running firmware timer limits the wait
static void hle_usb_flush(void);
static void usb_flush(void) { hle_usb_flush(); }
static void usb_tx_kick(void) { hle_usb_flush(); }

static void hle_yield(void)
{
    // With USB the firmware looks for data from the PC at least every 10 ms
    u64 until = hle_timer_deadline;
    if (HOST->usb_read)
    {
        hle_usb_flush();
        u64 usb = hle_clk() + hle_ms_to_clk(10);
        if (!until || usb < until)
        {
            until = usb;
        }
    }

    hle_wait(HLE_EVENTS|KFF2HLE_EV_TIMER, until);
}

/******************************************************************************
* Timer and delays (emulated time only)
******************************************************************************/
// Like VAL = 0 on the SysTick: the running period starts again, the timer
// keeps running (a timer that was never started stays stopped)
static inline void timer_reset(void)
{
    hle_timer_deadline = hle_timer_period ?
        hle_clk() + hle_timer_period + 1 : 0;
}

// SysTick on the hardware reloads itself: the timer is periodic, and
// timer_elapsed() (COUNTFLAG) is true once per period
static inline void timer_start_us(u32 us)
{
    hle_timer_period = hle_us_to_clk(us);
    hle_timer_deadline = hle_clk() + hle_timer_period + 1;
}

static inline void timer_start_ms(u32 ms)
{
    hle_timer_period = hle_ms_to_clk(ms);
    hle_timer_deadline = hle_clk() + hle_timer_period + 1;
}

// Deadline reached: count it once (like reading COUNTFLAG) and start the next
// period, so a waiting loop never gets a deadline in the past
static bool hle_timer_expired(void)
{
    u64 now = hle_clk();
    if (now < hle_timer_deadline)
    {
        return false;
    }

    if (hle_timer_period)
    {
        while (hle_timer_deadline <= now)
        {
            hle_timer_deadline += hle_timer_period;
        }
    }
    else
    {
        hle_timer_deadline = 0;
    }
    return true;
}

// Like on the hardware a check without waiting. Only when it is polled again
// without any wait in between (a loop on the timer alone), it lets the C64
// run until the deadline - otherwise a reply of the C64 that arrived in the
// meantime would only be seen after the deadline
static bool timer_elapsed(void)
{
    if (!hle_timer_deadline || hle_timer_expired())
    {
        return true;
    }

    if (hle_polls++)
    {
        hle_yield();
    }

    return hle_timer_expired();
}

static void hle_delay_clk(u64 clk)
{
    u64 until = hle_clk() + clk + 1;
    while (hle_clk() < until)
    {
        hle_wait(HLE_EVENTS|KFF2HLE_EV_TIMER, until);
    }
}

static inline void delay_us(u32 us)
{
    hle_delay_clk(hle_us_to_clk(us));
}

static void delay_ms(u32 ms)
{
    hle_delay_clk(hle_ms_to_clk(ms));
}

static inline u32 us_timer(void)
{
    return (u32)((hle_clk() * 1000000) / HOST->cycles_per_second);
}

/******************************************************************************
* Status LED and memory configuration
******************************************************************************/
static u32 hle_crt_state = C64_EXROM_HIGH|C64_GAME_HIGH;
static bool hle_led;

static void hle_crt_update(void)
{
    unsigned int mode;
    bool exrom = (hle_crt_state & C64_EXROM_LOW) != 0;
    bool game = (hle_crt_state & C64_GAME_LOW) != 0;

    if (exrom && game)
    {
        mode = KFF2HLE_CRT_16K;
    }
    else if (exrom)
    {
        mode = KFF2HLE_CRT_8K;
    }
    else if (game)
    {
        mode = KFF2HLE_CRT_ULTIMAX;
    }
    else
    {
        mode = KFF2HLE_CRT_NONE;
    }

    HOST->crt_control(mode | (hle_led ? KFF2HLE_LED_ON : 0));
}

// LED only (API 2): the C64 switches the memory configuration itself ($DE02,
// handled by VICE), so an LED change must not resend the configuration known
// to the firmware - on the real hardware the LED is a separate pin
static void hle_led_set(bool on)
{
    if (hle_led != on)
    {
        hle_led = on;
        HOST->crt_control(KFF2HLE_CRT_KEEP | (on ? KFF2HLE_LED_ON : 0));
    }
}

static void hle_crt_control(u32 state)
{
    bool led = hle_led;
    if (state & STATUS_LED_ON)
    {
        led = true;
    }
    if (state & STATUS_LED_OFF)
    {
        led = false;
    }

    if (!(state & (C64_EXROM_LOW|C64_EXROM_HIGH|C64_GAME_LOW|C64_GAME_HIGH)))
    {
        hle_led_set(led);
        return;
    }

    if (state & (C64_EXROM_LOW|C64_EXROM_HIGH))
    {
        hle_crt_state &= ~(C64_EXROM_LOW|C64_EXROM_HIGH);
        hle_crt_state |= state & (C64_EXROM_LOW|C64_EXROM_HIGH);
    }
    if (state & (C64_GAME_LOW|C64_GAME_HIGH))
    {
        hle_crt_state &= ~(C64_GAME_LOW|C64_GAME_HIGH);
        hle_crt_state |= state & (C64_GAME_LOW|C64_GAME_HIGH);
    }

    hle_led = led;
    hle_crt_update();
}

static inline void led_off(void)
{
    hle_led_set(false);
}

static inline void led_on(void)
{
    hle_led_set(true);
}

static void led_toggle(void)
{
    hle_led_set(!hle_led);
}

/******************************************************************************
* C64 interface
******************************************************************************/
static bool hle_interface_active;
static bool hle_c64_in_reset = true;

static inline bool c64_interface_active(void)
{
    return hle_interface_active;
}

static inline bool c64_is_ntsc(void)
{
    return HOST->cycles_per_second > 1000000;
}

static void c64_wait_valid_clock(void)
{
}

static void c64_reset_detect_enable(void)
{
    hle_reset_detect = true;
}

static inline void c64_reset_detect_disable(void)
{
    hle_reset_detect = false;
}

static void c64_reset(void)
{
    c64_reset_detect_disable();
    hle_c64_in_reset = true;
    hle_own_reset = true;
    HOST->c64_reset();
}

static void c64_reset_release(void)
{
    hle_c64_in_reset = false;
    if (cfg_file.boot_type != CFG_DIAG)
    {
        c64_reset_detect_enable();
    }
}

static inline bool c64_is_reset(void)
{
    return hle_c64_in_reset;
}

static void c64_interface(bool state)
{
    if (!state)
    {
        hle_interface_active = false;
        return;
    }

    if (hle_interface_active)
    {
        return;
    }

    if (hle_c64_in_reset)
    {
        c64_reset_release();
    }
    hle_interface_active = true;
}

static inline void c64_enable(void)
{
    c64_interface(true);
}

static void c64_disable(void)
{
    c64_interface(false);
    c64_reset();
}

static u32 button_pressed(void)
{
    // Polling a button: let some emulated time pass (like the debounce)
    hle_wait(HLE_EVENTS|KFF2HLE_EV_TIMER, hle_clk() + hle_ms_to_clk(12));

    unsigned int buttons = HOST->buttons();
    u32 result = 0;
    if (buttons & KFF2HLE_BTN_MENU)
    {
        result |= MENU_BTN;
    }
    if (buttons & KFF2HLE_BTN_SPECIAL)
    {
        result |= SPECIAL_BTN;
    }

    return result;
}

static inline bool menu_button_pressed(void)
{
    return (button_pressed() & MENU_BTN) != 0;
}

static inline bool special_button_pressed(void)
{
    return (button_pressed() & SPECIAL_BTN) != 0;
}

static void menu_button_enable(void)
{
    hle_menu_button_irq = true;
}

/******************************************************************************
* Restart (MCU reset on the real hardware)
******************************************************************************/
static bool power_on_reset;

NO_RETURN system_restart(void)
{
    c64_disable();
    filesystem_unmount();
    hle_led = false;
    kff2hle_restart();
}

NO_RETURN restart_to_menu(void)
{
    set_menu_signature();
    system_restart();
}

static inline bool kff_por_reset(void)
{
    return kff2hle_power_on;
}

/******************************************************************************
* USB: the host (VICE) connects it, e.g. to a TCP port; USART and flash: not
* available
******************************************************************************/
static u8 hle_usb_rx[64], hle_usb_tx[64];
static int hle_usb_rx_len, hle_usb_rx_pos, hle_usb_tx_len;

static void hle_usb_flush(void)
{
    if (hle_usb_tx_len)
    {
        HOST->usb_write(hle_usb_tx, hle_usb_tx_len);
        hle_usb_tx_len = 0;
    }
}

static void usb_disable(void)
{
}

// Data from the PC? Without data 1 ms of emulated time passes, so loops
// that wait for data with a timeout (cyccnt) end
static bool usb_gotc(void)
{
    if (hle_usb_rx_pos < hle_usb_rx_len)
    {
        return true;
    }
    if (!HOST->usb_read)
    {
        return false;
    }

    hle_usb_flush();
    hle_usb_rx_pos = 0;
    hle_usb_rx_len = HOST->usb_read(hle_usb_rx, sizeof(hle_usb_rx));
    if (hle_usb_rx_len > 0)
    {
        return true;
    }

    hle_usb_rx_len = 0;
    hle_wait(HLE_EVENTS|KFF2HLE_EV_TIMER, hle_clk() + hle_ms_to_clk(1));
    return false;
}

static char usb_getc(void)
{
    while (!usb_gotc());
    return (char)hle_usb_rx[hle_usb_rx_pos++];
}

static inline bool usb_can_putc(void)
{
    return HOST->usb_write != NULL;
}

static void usb_putc(char c)
{
    if (!HOST->usb_write)
    {
        return;
    }

    hle_usb_tx[hle_usb_tx_len++] = (u8)c;
    if (hle_usb_tx_len == sizeof(hle_usb_tx))
    {
        hle_usb_flush();
    }
}

static char hle_log_line[256];
static u32 hle_log_len;

static void usart_putc(char c)
{
    if (c == '\r')
    {
        return;
    }

    if (c == '\n' || hle_log_len >= sizeof(hle_log_line) - 1)
    {
        hle_log_line[hle_log_len] = 0;
        hle_log(hle_log_line);
        hle_log_len = 0;
        if (c == '\n')
        {
            return;
        }
    }

    hle_log_line[hle_log_len++] = c;
}

static inline void usart_wait_for_tx(void)
{
}

/******************************************************************************
* System
******************************************************************************/
static void configure_system(void)
{
    hle_trace = getenv("KFF2HLE_TRACE") != NULL;
    power_on_reset = kff_por_reset();
    hle_crt_state = C64_EXROM_HIGH|C64_GAME_HIGH;
    hle_led = false;
    hle_interface_active = false;
    hle_c64_in_reset = true;
}

/******************************************************************************
* SD card (FatFs disk I/O on the SD card image of VICE)
******************************************************************************/
#include "ff.h"
#include "diskio.h"

static DSTATUS hle_dstatus = STA_NOINIT;

DSTATUS disk_initialize(BYTE pdrv)
{
    if (pdrv || !HOST->sd_sectors())
    {
        hle_dstatus = STA_NOINIT|STA_NODISK;
    }
    else
    {
        hle_dstatus = 0;
    }

    return hle_dstatus;
}

DSTATUS disk_status(BYTE pdrv)
{
    return pdrv ? STA_NOINIT : hle_dstatus;
}

DRESULT disk_read(BYTE pdrv, BYTE* buf, DWORD sector, UINT count)
{
    if (pdrv || !count)
    {
        return RES_PARERR;
    }
    if (hle_dstatus & STA_NOINIT)
    {
        return RES_NOTRDY;
    }

    return HOST->sd_read(buf, sector, count) ? RES_ERROR : RES_OK;
}

DRESULT disk_write(BYTE pdrv, const BYTE* buf, DWORD sector, UINT count)
{
    if (pdrv || !count)
    {
        return RES_PARERR;
    }
    if (hle_dstatus & STA_NOINIT)
    {
        return RES_NOTRDY;
    }

    return HOST->sd_write(buf, sector, count) ? RES_ERROR : RES_OK;
}

DRESULT disk_ioctl(BYTE pdrv, BYTE cmd, void* buff)
{
    if (pdrv)
    {
        return RES_PARERR;
    }
    if (hle_dstatus & STA_NOINIT)
    {
        return RES_NOTRDY;
    }

    switch (cmd)
    {
        case CTRL_SYNC:
            return RES_OK;

        case GET_SECTOR_COUNT:
            *(LBA_t *)buff = HOST->sd_sectors();
            return RES_OK;

        case GET_SECTOR_SIZE:
            *(WORD *)buff = KFF2HLE_SD_SECTOR_SIZE;
            return RES_OK;

        case GET_BLOCK_SIZE:
            *(DWORD *)buff = 1;
            return RES_OK;
    }

    return RES_PARERR;
}

static inline bool disk_write_in_background(void)
{
    return false;
}

/******************************************************************************
* Clock (stm32h7b0xx/rtc.c): runs on the emulated cycles, so a test run is
* reproducible. Like the KFF2 without battery it is not set after power-on
* and survives a firmware restart (.uninit section).
******************************************************************************/
__attribute__((__section__(".uninit.rtc"))) static struct
{
    bool set;
    u64 seconds;            // Days since 1.1.1970 * 86400 + time when set
    u64 clk;                // Emulated cycles when set
} hle_rtc;

static void rtc_init(void) {}

static u32 hle_days(u32 y, u32 m, u32 d)
{
    y -= m <= 2;
    u32 era = y / 400, yoe = y - era * 400;
    u32 doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    return era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468;
}

static bool rtc_get(RTC_TIME *time)
{
    if (!hle_rtc.set)
    {
        return false;
    }

    u64 s = hle_rtc.seconds + (hle_clk() - hle_rtc.clk) / HOST->cycles_per_second;
    u32 z = s / 86400 + 719468, era = z / 146097, doe = z - era * 146097;
    u32 yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    u32 doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153;
    time->day = doy - (153 * mp + 2) / 5 + 1;
    time->month = mp < 10 ? mp + 3 : mp - 9;
    time->year = yoe + era * 400 + (time->month <= 2);
    time->hour = s % 86400 / 3600;
    time->minute = s % 3600 / 60;
    time->second = s % 60;
    time->reserved = 0;
    return true;
}

static void rtc_set(const RTC_TIME *time)
{
    hle_rtc.seconds = (u64)hle_days(time->year, time->month, time->day) * 86400 +
                      time->hour * 3600 + time->minute * 60 + time->second;
    hle_rtc.clk = hle_clk();
    hle_rtc.set = true;
}

DWORD get_fattime(void)
{
    RTC_TIME t;
    if (!rtc_get(&t))
    {
        return (DWORD)(2025 - 1980) << 25 | 1 << 21 | 1 << 16;
    }

    return (DWORD)(t.year - 1980) << 25 | (DWORD)t.month << 21 |
           (DWORD)t.day << 16 | (DWORD)t.hour << 11 |
           (DWORD)t.minute << 5 | t.second / 2;
}
