/*
 * Real-time clock (RTC of the STM32H7B0), clocked from the 25 MHz HSE
 * divided by 50 (500 kHz, prescalers 125 x 4000 = 1 Hz).
 *
 * The KFF2 has no battery: the clock runs while the C64 is on, also over a
 * reset of the microcontroller (restart to the menu), but it is lost when the
 * C64 is switched off. The clock is "set" once a date was written
 * (RTC_ICSR_INITS); until then FatFs uses a fixed date.
 * RCC_CFGR (with the HSE divider for the RTC) is reset with the
 * microcontroller, so rtc_init() runs right after the system clock setup.
 */

#define RTC_HSE_DIV     50
#define RTC_PREDIV_A    (125 - 1)
#define RTC_PREDIV_S    (4000 - 1)

static void rtc_unlock(void)
{
    RTC->WPR = 0xca;
    RTC->WPR = 0x53;
}

static void rtc_lock(void)
{
    RTC->WPR = 0xff;
}

FLASH_CODE static void rtc_init_mode(bool on)
{
    if (on)
    {
        SET_BIT(RTC->ICSR, RTC_ICSR_INIT);
        while (!(RTC->ICSR & RTC_ICSR_INITF));
    }
    else
    {
        CLEAR_BIT(RTC->ICSR, RTC_ICSR_INIT);
    }
}

FLASH_CODE static void rtc_init(void)
{
    MODIFY_REG(RCC->CFGR, RCC_CFGR_RTCPRE, RTC_HSE_DIV << RCC_CFGR_RTCPRE_Pos);
    RCC->APB4ENR |= RCC_APB4ENR_RTCAPBEN;
    (void)RCC->APB4ENR;

    // Access to the backup domain (RCC_BDCR, RTC)
    SET_BIT(PWR->CR1, PWR_CR1_DBP);
    while (!(PWR->CR1 & PWR_CR1_DBP));

    const u32 sel = (3 << RCC_BDCR_RTCSEL_Pos) | RCC_BDCR_RTCEN;  // HSE
    if ((RCC->BDCR & (RCC_BDCR_RTCSEL|RCC_BDCR_RTCEN)) == sel)
    {
        return;     // Already running (restart while the C64 was on)
    }

    // The clock source can only be changed after a backup domain reset
    if (RCC->BDCR & RCC_BDCR_RTCSEL)
    {
        SET_BIT(RCC->BDCR, RCC_BDCR_BDRST);
        CLEAR_BIT(RCC->BDCR, RCC_BDCR_BDRST);
    }
    MODIFY_REG(RCC->BDCR, RCC_BDCR_RTCSEL|RCC_BDCR_RTCEN, sel);

    rtc_unlock();
    rtc_init_mode(true);
    RTC->PRER = RTC_PREDIV_S;
    RTC->PRER = RTC_PREDIV_S | (RTC_PREDIV_A << RTC_PRER_PREDIV_A_Pos);
    rtc_init_mode(false);
    rtc_lock();
}

static u8 rtc_from_bcd(u32 bcd)
{
    return (u8)((bcd >> 4) * 10 + (bcd & 0x0f));
}

static u32 rtc_to_bcd(u8 value)
{
    return ((value / 10) << 4) | (value % 10);
}

// False if the clock was not set since the C64 was switched on
static bool rtc_get(RTC_TIME *time)
{
    if (!(RTC->ICSR & RTC_ICSR_INITS))
    {
        return false;
    }

    // Reading TR locks DR until it is read; read twice for a consistent pair
    u32 tr, dr;
    do
    {
        tr = RTC->TR;
        dr = RTC->DR;
    }
    while (tr != RTC->TR || dr != RTC->DR);

    time->year = 2000 + rtc_from_bcd((dr >> RTC_DR_YU_Pos) & 0xff);
    time->month = rtc_from_bcd((dr >> RTC_DR_MU_Pos) & 0x1f);
    time->day = rtc_from_bcd((dr >> RTC_DR_DU_Pos) & 0x3f);
    time->hour = rtc_from_bcd((tr >> RTC_TR_HU_Pos) & 0x3f);
    time->minute = rtc_from_bcd((tr >> RTC_TR_MNU_Pos) & 0x7f);
    time->second = rtc_from_bcd((tr >> RTC_TR_SU_Pos) & 0x7f);
    time->reserved = 0;
    return true;
}

// Years 2000-2099 (the RTC counts two digits)
FLASH_CODE static void rtc_set(const RTC_TIME *time)
{
    if (time->year < 2000 || time->year > 2099 || !time->month ||
        time->month > 12 || !time->day || time->day > 31 ||
        time->hour > 23 || time->minute > 59 || time->second > 59)
    {
        return;
    }

    u32 tr = (rtc_to_bcd(time->hour) << RTC_TR_HU_Pos) |
             (rtc_to_bcd(time->minute) << RTC_TR_MNU_Pos) |
             (rtc_to_bcd(time->second) << RTC_TR_SU_Pos);
    u32 dr = (rtc_to_bcd(time->year - 2000) << RTC_DR_YU_Pos) |
             (1 << RTC_DR_WDU_Pos) |    // Weekday not used (1-7 required)
             (rtc_to_bcd(time->month) << RTC_DR_MU_Pos) |
             (rtc_to_bcd(time->day) << RTC_DR_DU_Pos);

    rtc_unlock();
    rtc_init_mode(true);
    RTC->TR = tr;
    RTC->DR = dr;
    rtc_init_mode(false);
    rtc_lock();
}

// Time stamp for FatFs (FF_FS_NORTC = 0): the clock if set, else 1.1.2025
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
