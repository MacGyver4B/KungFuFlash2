/*
 * Copyright (c) 2019-2026 Kim Jørgensen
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

#define COMPILER_BARRIER() asm volatile("" ::: "memory")

#define EXPORT __attribute__((externally_visible))
#define IRQ_HANDLER EXPORT __attribute__((used)) void
#define FORCE_INLINE __attribute__((always_inline)) static inline
#define NO_RETURN __attribute__((noreturn)) static void

// Code that runs from the flash instead of the ITCM, to keep the ITCM free.
// Only for code that is not time critical and never runs while the flash is
// written (firmware update) or while a cartridge is active.
// check_flash_code.py lists all of it after linking and checks the update.
#define FLASH_CODE __attribute__((section(".flash.text")))

#define ARRAY_COUNT(array) (sizeof(array) / sizeof(*(array)))

typedef uint64_t u64;
typedef int64_t s64;
typedef uint32_t u32;
typedef int32_t s32;
typedef uint16_t u16;
typedef int16_t s16;
typedef uint8_t u8;
typedef int8_t s8;
