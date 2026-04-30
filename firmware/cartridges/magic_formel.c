/*
 * Copyright (c) 2019-2025 Kim Jørgensen and Holger Gryska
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
 *
 * 3.00 (gcc-arm-none-eabi-10.3)   tested on PAL  250407, 250425, 250466 and 250469 with original PLA
 *                                           PAL  250407 with XCPLA, N82S100N and GAL20V8B PLA
 *                                           NTSC 250407 with original and EPROM PLA
 * each GPIO str access takes 21.5 ns even with non-load/store instruction inbetween
 */

#define PAL_PHI2_ADR_STABLE      153
#define NTSC_PHI2_ADR_STABLE     147

//GPIOA base address register offsets (maximum 0xFFF)
#define GPIOA_OTYPER             0x04        // RESET, IRQ, NMI, DMA, GAME, EXROM
#define GPIOA_BSRR               0x18
#define GPIOB_IDR                GPIOB_BASE-GPIOA_BASE+0x10  // R/W, IO1, IO2, BA, ROML, ROMH
//GPIOD base address register offsets
#define GPIOD_MODER              0x00        // D0 - D8
#define GPIOD_ODR                0x14
#define GPIOE_MODER              GPIOE_BASE-GPIOD_BASE  // A0 - A15
#define GPIOE_IDR                GPIOE_BASE-GPIOD_BASE+0x10

static u32 gpioa_config;                     // GPIOA output configuration

static u32 mf_freeze_PB7_ff2;                // bit 0: ff2 Q, bit 1: PB7, bit 2: Ultimax
static u8  mf_enable_ff1;                    // bit 0: ff1 Q_
static u8  mf_PA4;                           // bit 0: PA4
static u8  mf_PB5;                           // bit 0: PB5
static u8  mf_ram_page;                      // RAM bank
static u8  mf_rom_page;                      // ROM bank

static u8  mf_MC6821_CRA;                    // MC6821 control register port A
static u8  mf_MC6821_DDRA;                   // MC6821 data direction register port A
static u8  mf_MC6821_ORA;                    // MC6821 output register port A
static u8  mf_MC6821_CRB;                    // MC6821 control register port B
static u8  mf_MC6821_DDRB;                   // MC6821 data direction register port B
static u8  mf_MC6821_ORB;                    // MC6821 output register port B

/******************************************************************************
* C64 bus read callback (CPU cycle)
******************************************************************************/
FORCE_INLINE bool mf_read_handler(u32 control, u32 addr)
{
    if (!(control & C64_IO1) && !mf_PA4) {                          // Module RAM read access in IO1
        C64_DATA_WRITE(crt_ram_buf[(addr & 0xff) + ((u32)mf_ram_page << 8)]);
        return true;
    }
    return false;
}

/******************************************************************************
* C64 bus write callback (CPU cycle)
******************************************************************************/
FORCE_INLINE void mf_write_handler(u32 control, u32 addr, u32 data)
{
    if (!(control & C64_IO2) && ((mf_PA4 == 0) | (mf_freeze_PB7_ff2 & 1))) { // MC6821 write access in IO2
        if ((addr & 0xC0) == 0x00) {                                //   Port A
            if (mf_MC6821_CRA & 4) {                                //     Output Register ORA
                mf_MC6821_ORA = (addr & 0x3f) | ((data & 2) << 6);
            }
            else {                                                  //     Data Direction Register DDRA
                mf_MC6821_DDRA = (addr & 0x3f) | ((data & 2) << 6); //       C64 A0 - A5 + D1
            }
        }
        else if ((addr & 0xC0) == 0x80) {                           //   Port B
            if (mf_MC6821_CRB & 4) {                                //     Output Register ORB
                mf_MC6821_ORB = (addr & 0x3f) | ((data & 2) << 6);
                if ((mf_MC6821_CRB & 0x38) == 0x28) {
                    mf_freeze_PB7_ff2 &= ~1;                        //       CB2 pulse after PRB write sets FREEZE ff2 Q L
                    C64_CRT_CONTROL(STATUS_LED_OFF|C64_NMI_HIGH);   //       release NMI if ff2 Q L
                }
            }
            else {                                                  //     Data Direction Register DDRB
                mf_MC6821_DDRB = (addr & 0x3f) | ((data & 2) << 6); //       C64 A0 - A5 + D1
            }
        }
        else if ((addr & 0xC0) == 0x40) {                           //   Control Register CRA
            mf_MC6821_CRA = addr & 0x3f;                            //     C64 A0 - A5
        }
        else {                                                      //   Control Register CRB
            mf_MC6821_CRB = addr & 0x3f;                            //     C64 A0 - A5
        }

        if (mf_MC6821_ORA & 8) { mf_MC6821_ORA &= ~4; }             //   ignore PA2 for 32kB EPROM
        mf_PA4 = ((mf_MC6821_ORA & mf_MC6821_DDRA) >> 4) & 1;       //   PA4
        
        mf_ram_page = mf_MC6821_ORB & mf_MC6821_DDRB & 0x1f;        //   PB0 - PB4 scrambled 3,2,0,1,4
        mf_PB5 = ((mf_MC6821_ORB & mf_MC6821_DDRB) >> 5) & 1;       //   PB5
        if (!(mf_PB5)) {                                            //   PB5 L
           mf_enable_ff1 = 1;                                       //     CLR_ L sets ENABLE ff1 Q_ H
           C64_CRT_CONTROL(C64_NMI_HIGH);                           //     release NMI if ff1 Q_ H
        }
        mf_freeze_PB7_ff2 = (mf_freeze_PB7_ff2 & ~2) | (((mf_MC6821_ORB & mf_MC6821_DDRB) >> 6) & 2); //   PB7
    }
    else if (!(control & C64_IO1) && !mf_PA4) {                     // Module RAM write access in IO1
        crt_ram_buf[(addr & 0xff) + ((u32)mf_ram_page << 8)] = (u8)data;
        return;
    }
    else if ((addr == 0x0001) && mf_PB5) {                          // $0001 write access
        mf_enable_ff1 = 0;                                          //   set ff1 Q_ L and enable module
        mf_freeze_PB7_ff2 |= 1;                                     //   set ff2 Q H and enable freeze
        C64_CRT_CONTROL(C64_NMI_LOW);                               //   pull NMI L (3 write cycles following for PC and SR)
    }
    
    mf_rom_page = (mf_enable_ff1) ? mf_MC6821_ORA & mf_MC6821_DDRA & 0x0f : 0; // set ROM page (PA0 - PA3 L via diodes if ff1 Q_ L)     
    crt_rom_ptr = crt_buf + 0x2000 - 0xe000 + ((u32)mf_rom_page << 14);        // calculate ROM pointer for selected page
}

/******************************************************************************
* C64 bus read callback (early VIC-II cycle)
******************************************************************************/
FORCE_INLINE void mf_early_vic_handler(u32 control)
{
    if (control & SPECIAL_BTN) {
        special_button = SPECIAL_PRESSED;
    }
    else if (special_button) {                                      // if freeze button pressed
        special_button = SPECIAL_RELEASED;
        mf_freeze_PB7_ff2 |= 1;                                     //   set ff2 Q H and enable freeze
        C64_CRT_CONTROL(STATUS_LED_ON|C64_NMI_LOW);                 //   pull NMI L (3 write cycles following for PC and SR)
    }
}

static void mf_init(void)
{
    mf_enable_ff1 = 0;                                              // reset enable ff1 Q_ L
    mf_freeze_PB7_ff2 = 1;                                          // reset freeze ff2 Q H and PB7 ROM enable L
    mf_ram_page = 0;                                                // reset RAM bank
    mf_rom_page = 0;                                                // reset ROM bank
    mf_PA4 = 0;
    mf_PB5 = 0;
    mf_MC6821_CRA = 0;                                              // reset MC6821 registers
    mf_MC6821_DDRA = 0;
    mf_MC6821_ORA = 0;
    mf_MC6821_CRB = 0;
    mf_MC6821_DDRB = 0;
    mf_MC6821_DDRB = 0;
    crt_rom_ptr = crt_buf + 0x2000 - 0xe000;                        // KFF2 stores ROMH in 16k banks with 8k offset - C64 address offset
    C64_CRT_CONTROL(STATUS_LED_OFF|C64_NMI_LOW|CRT_PORT_ULTIMAX);
}

__attribute__((optimize("Os")))                                                 
static void mf_pal_handler(void)                                                
{
    register u32 control    asm("r8");                              // registers used for operands in functional calls
    register u32 addr       asm("r9");

    register u32 gpioa_base asm("r10") = GPIOA_BASE;                // GPIOA base address (C64 CONTROL)
    register u32 gpiod_base asm("r11") = GPIOD_BASE;                // GPIOD base address (C64 ADDR and DATA)
    register u32 dwt_base   asm("r12") = DWT_BASE;                  // DWT base address (CYCCNT register address offset #4) */

    while (true)                                                                
    {                                                                           
        DWT->CYCCNT = DWT->COMP3 + TIM1->CNT;                       // use debug cycle counter which is faster to access than timer        
        COMPILER_BARRIER();
        gpioa_config = GPIOA->OTYPER;                               // load GPIOA configuration
        asm (
            ".balign 4 \n\t"
            "wait_%=: \n\t"                                         // WAIT_UNTIL(PAL_PHI2_ADR_STABLE);
            "ldr  r7, [%[dwt_base], #4] \n\t"                       // C64 address & control stable 170 ns after PHI2 L->H (35 ns jitter)
            "cmp  r7, %[pal_phi2_adr_stable]-1 \n\t"
            "bls  wait_%= \n\t"

            "ldr  %[control], [%[gpioa_base], %[gpiob_idr]] \n\t"   // control = C64_CONTROL_READ();
            "ldr  %[addr], [%[gpiod_base], %[gpioe_idr]] \n\t"      // addr = C64_ADDR_READ();
            :  [control] "+r" (control), [addr] "+r" (addr)
            :  [mf_freeze_PB7_ff2] "r" (mf_freeze_PB7_ff2), [kernal_rom] "r" (crt_rom_ptr), [gpioa_config] "r" (gpioa_config),
               [dwt_base] "r" (dwt_base), [pal_phi2_adr_stable] "i" (PAL_PHI2_ADR_STABLE),
               [gpioa_base] "r" (gpioa_base), [gpioa_bsrr] "i" (GPIOA_BSRR), [gpiob_idr] "i" (GPIOB_IDR),
               [gpiod_base] "r" (gpiod_base), [gpioe_idr] "i" (GPIOE_IDR)
            : "r7", "cc" );

        asm goto (                                                  // no output operands supported for goto in gcc-arm-none-eabi-10.3
            "tst  %[control], %[c64_write] \n\t"                    // if ((control & C64_WRITE) &&
            "beq  %l[mf_pal_write] \n\t"
            "tst  %[control], %[c64_ba] \n\t"                       //    (control & C64_BA) &&
            "beq  %l[mf_pal_vic] \n\t"
            "cmp  %[addr], #0xe000 \n\t"                            //    (addr >= 0xe000) &&
            "bcc  %l[mf_pal_read] \n\t"
            "cbz  %[mf_freeze_PB7_ff2], %l[mf_pal_read] \n\t"       //    (mf_freeze_PB7_ff2 != 0))

            "mf_pal_read_kernal: \n\t"
            "movs r7, %[c64_game_low] \n\t"
            "str  r7, [%[gpioa_base], %[gpioa_bsrr]] \n\t"          //   GAME H->L 265-295 ns after PHI2 L->H (Ultimax CRT mode)
            "bic  %[gpioa_config], %[gpioa_config], %[c64_game_high] \n\t"
            "str  %[gpioa_config], [%[gpioa_base], %[gpioa_otyper]] \n\t"        //   change GAME output to push-pull for faster rise time
            "ldrb r7, [%[kernal_rom], %[addr]] \n\t" 
            "strb r7, [%[gpiod_base], %[gpiod_odr]] \n\t"           //   read crt_rom_ptr[addr] data;
            "movw r7, #0x5555 \n\t"
            "strh r7, [%[gpiod_base]] \n\t"                         //   enable C64 data bus earliest 30 ns after GAME H->L (PLA latency)

            "wait_%=: \n\t"                                         //   WAIT_UNTIL(PAL_PHI2_CPU_END);
            "ldr  r7, [%[dwt_base], #4] \n\t"
            "cmp  r7, %[pal_phi2_cpu_end]-1 \n\t"
            "bls  wait_%= \n\t"

            "mov  r7, #0 \n\t"
            "strh r7, [%[gpiod_base]] \n\t"                         //   release C64 data bus 10-20 ns after PHI2 H->L
            "mov  r7, %[c64_game_high] \n\t"
            "str  r7, [%[gpioa_base], %[gpioa_bsrr]] \n\t"          //   GAME L->H 30-42 ns after PHI2 H->L (none CRT mode)
            "orr  %[gpioa_config], %[gpioa_config], %[c64_game_exrom_high] \n\t"
            "str  %[gpioa_config], [%[gpioa_base], %[gpioa_otyper]] \n\t"  //   change GAME and EXROM output to back to open-drain
            :: [control] "r" (control), [addr] "r" (addr),
               [mf_freeze_PB7_ff2] "r" (mf_freeze_PB7_ff2), [kernal_rom] "r" (crt_rom_ptr), [gpioa_config] "r" (gpioa_config),
               [dwt_base] "r" (dwt_base), [pal_phi2_cpu_end] "i" (PAL_PHI2_CPU_END),
               [gpioa_base] "r" (gpioa_base), [gpioa_otyper] "i" (GPIOA_OTYPER), [gpioa_bsrr] "i" (GPIOA_BSRR),
               [gpiod_base] "r" (gpiod_base), [gpiod_odr] "i" (GPIOD_ODR),
               [c64_write] "i" (C64_WRITE), [c64_ba] "i" (C64_BA),
               [c64_game_low] "i" (C64_GAME_LOW), [c64_game_high] "i" (C64_GAME_HIGH),
               [c64_game_exrom_high] "i" (C64_GAME_HIGH|C64_EXROM_HIGH)
            : "r7", "cc" : mf_pal_read, mf_pal_write, mf_pal_vic );
        goto mf_pal_vic;

    mf_pal_read:
        WAIT_UNTIL(PAL_PHI2_CPU_START);
        if (mf_read_handler(control, addr)) {
            WAIT_UNTIL(PAL_PHI2_CPU_END);
            C64_DATA_INPUT();
        }
        goto mf_pal_vic;

    mf_pal_write:
        WAIT_UNTIL(PAL_PHI2_CPU_START);                             // read C64 data bus 230 ns after PHI2 L->H
        u32 data = C64_DATA_READ();
        mf_write_handler(control, addr, data);

    mf_pal_vic:
        if ((control & (C64_RESET|MENU_BTN)) != C64_RESET) {                                                                       
           break;                                                   // allow reset or menu button interrupt handler to run
        }
        WAIT_UNTIL(PAL_PHI2_VIC_START);
        mf_early_vic_handler(control);  
        
        COMPILER_BARRIER();                                                     
    }                                                                           
    C64_INTERFACE_DISABLE();                                                    
}

__attribute__((optimize("Os")))                                                 
static void mf_ntsc_handler(void)                                                
{
    register u32 control    asm("r8");                              // registers used for operands in functional calls
    register u32 addr       asm("r9");

    register u32 gpioa_base asm("r10") = GPIOA_BASE;                // GPIOA base address (C64 CONTROL)
    register u32 gpiod_base asm("r11") = GPIOD_BASE;                // GPIOD base address (C64 ADDR and DATA)
    register u32 dwt_base   asm("r12") = DWT_BASE;                  // DWT base address (CYCCNT register address offset #4) */

    while (true)                                                                
    {                                                                           
        DWT->CYCCNT = DWT->COMP3 + TIM1->CNT;                       // use debug cycle counter which is faster to access than timer        
        COMPILER_BARRIER();
        gpioa_config = GPIOA->OTYPER;                               // load GPIOA configuration
        asm (
            ".balign 4 \n\t"
            "wait_%=: \n\t"                                         // WAIT_UNTIL(NTSC_PHI2_ADR_STABLE);
            "ldr  r7, [%[dwt_base], #4] \n\t"                       // C64 address & control stable 170 ns after PHI2 L->H (35 ns jitter)
            "cmp  r7, %[ntsc_phi2_adr_stable]-1 \n\t"
            "bls  wait_%= \n\t"

            "ldr  %[control], [%[gpioa_base], %[gpiob_idr]] \n\t"   // control = C64_CONTROL_READ();
            "ldr  %[addr], [%[gpiod_base], %[gpioe_idr]] \n\t"      // addr = C64_ADDR_READ();
            :  [control] "+r" (control), [addr] "+r" (addr)
            :  [mf_freeze_PB7_ff2] "r" (mf_freeze_PB7_ff2), [kernal_rom] "r" (crt_rom_ptr), [gpioa_config] "r" (gpioa_config),
               [dwt_base] "r" (dwt_base), [ntsc_phi2_adr_stable] "i" (NTSC_PHI2_ADR_STABLE),
               [gpioa_base] "r" (gpioa_base), [gpioa_bsrr] "i" (GPIOA_BSRR), [gpiob_idr] "i" (GPIOB_IDR),
               [gpiod_base] "r" (gpiod_base), [gpioe_idr] "i" (GPIOE_IDR)
            : "r7", "cc" );

        asm goto (                                                  // no output operands supported for goto in gcc-arm-none-eabi-10.3
            "tst  %[control], %[c64_write] \n\t"                    // if ((control & C64_WRITE) &&
            "beq  %l[mf_ntsc_write] \n\t"
            "tst  %[control], %[c64_ba] \n\t"                       //    (control & C64_BA) &&
            "beq  %l[mf_ntsc_vic] \n\t"
            "cmp  %[addr], #0xe000 \n\t"                            //    (addr >= 0xe000) &&
            "bcc  %l[mf_ntsc_read] \n\t"
            "cbz  %[mf_freeze_PB7_ff2], %l[mf_ntsc_read] \n\t"      //    (mf_freeze_PB7_ff2 != 0))

            "mf_ntsc_read_kernal: \n\t"
            "movs r7, %[c64_game_low] \n\t"
            "str  r7, [%[gpioa_base], %[gpioa_bsrr]] \n\t"          //   GAME H->L 265-295 ns after PHI2 L->H (Ultimax CRT mode)
            "bic  %[gpioa_config], %[gpioa_config], %[c64_game_high] \n\t"
            "str  %[gpioa_config], [%[gpioa_base], %[gpioa_otyper]] \n\t"        //   change GAME output to push-pull for faster rise time
            "ldrb r7, [%[kernal_rom], %[addr]] \n\t" 
            "strb r7, [%[gpiod_base], %[gpiod_odr]] \n\t"           //   read crt_rom_ptr[addr] data;
            "movw r7, #0x5555 \n\t"
            "strh r7, [%[gpiod_base]] \n\t"                         //   enable C64 data bus earliest 30 ns after GAME H->L (PLA latency)

            "wait_%=: \n\t"                                         //   WAIT_UNTIL(NTSC_PHI2_CPU_END);
            "ldr  r7, [%[dwt_base], #4] \n\t"
            "cmp  r7, %[ntsc_phi2_cpu_end]-1 \n\t"
            "bls  wait_%= \n\t"

            "mov  r7, #0 \n\t"
            "strh r7, [%[gpiod_base]] \n\t"                         //   release C64 data bus 10-20 ns after PHI2 H->L
            "mov  r7, %[c64_game_high] \n\t"
            "str  r7, [%[gpioa_base], %[gpioa_bsrr]] \n\t"          //   GAME L->H 30-42 ns after PHI2 H->L (none CRT mode)
            "orr  %[gpioa_config], %[gpioa_config], %[c64_game_exrom_high] \n\t"
            "str  %[gpioa_config], [%[gpioa_base], %[gpioa_otyper]] \n\t"  //   change GAME and EXROM output to back to open-drain
            :: [control] "r" (control), [addr] "r" (addr),
               [mf_freeze_PB7_ff2] "r" (mf_freeze_PB7_ff2), [kernal_rom] "r" (crt_rom_ptr), [gpioa_config] "r" (gpioa_config),
               [dwt_base] "r" (dwt_base), [ntsc_phi2_cpu_end] "i" (NTSC_PHI2_CPU_END),
               [gpioa_base] "r" (gpioa_base), [gpioa_otyper] "i" (GPIOA_OTYPER), [gpioa_bsrr] "i" (GPIOA_BSRR),
               [gpiod_base] "r" (gpiod_base), [gpiod_odr] "i" (GPIOD_ODR),
               [c64_write] "i" (C64_WRITE), [c64_ba] "i" (C64_BA),
               [c64_game_low] "i" (C64_GAME_LOW), [c64_game_high] "i" (C64_GAME_HIGH),
               [c64_game_exrom_high] "i" (C64_GAME_HIGH|C64_EXROM_HIGH)
            : "r7", "cc" : mf_ntsc_read, mf_ntsc_write, mf_ntsc_vic );
        goto mf_ntsc_vic;

    mf_ntsc_read:
        WAIT_UNTIL(NTSC_PHI2_CPU_START);
        if (mf_read_handler(control, addr)) {
            WAIT_UNTIL(NTSC_PHI2_CPU_END);
            C64_DATA_INPUT();
        }
        goto mf_ntsc_vic;

    mf_ntsc_write:
        WAIT_UNTIL(NTSC_PHI2_CPU_START);                            // read C64 data bus 230 ns after PHI2 L->H
        u32 data = C64_DATA_READ();
        mf_write_handler(control, addr, data);

    mf_ntsc_vic:
        if ((control & (C64_RESET|MENU_BTN)) != C64_RESET) {                                                                       
           break;                                                   // allow reset or menu button interrupt handler to run
        }
        WAIT_UNTIL(NTSC_PHI2_VIC_START);
        mf_early_vic_handler(control);  
        
        COMPILER_BARRIER();                                                     
    }                                                                           
    C64_INTERFACE_DISABLE();                                                    
}