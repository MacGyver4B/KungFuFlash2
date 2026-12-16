/*
******************************************************************************
**

**  File        : LinkerScript.ld
**
**  Author		: STM32CubeMX
**
**  Abstract    : Linker script for STM32H7B0VBTx series
**                128Kbytes FLASH and 1216Kbytes RAM
**
**                Set heap size, stack size and stack location according
**                to application requirements.
**
**                Set memory bank area and size if external memory is used.
**
**  Target      : STMicroelectronics STM32
**
**  Distribution: The file is distributed “as is,” without any warranty
**                of any kind.
**
*****************************************************************************
** @attention
**
** <h2><center>&copy; COPYRIGHT(c) 2019 STMicroelectronics</center></h2>
**
** Redistribution and use in source and binary forms, with or without modification,
** are permitted provided that the following conditions are met:
**   1. Redistributions of source code must retain the above copyright notice,
**      this list of conditions and the following disclaimer.
**   2. Redistributions in binary form must reproduce the above copyright notice,
**      this list of conditions and the following disclaimer in the documentation
**      and/or other materials provided with the distribution.
**   3. Neither the name of STMicroelectronics nor the names of its contributors
**      may be used to endorse or promote products derived from this software
**      without specific prior written permission.
**
** THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
** AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
** IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
** DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE
** FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
** DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
** SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
** CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
** OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
** OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
**
*****************************************************************************
*/

/* Entry Point */
ENTRY(Reset_Handler)

/* Highest address of the user mode stack */
_estack = ORIGIN(DTCMRAM) + LENGTH(DTCMRAM);    /* end of RAM */
/* Generate a link error if heap and stack don't fit into RAM */
_Min_Heap_Size = 0x2000;  /* required amount of heap  */
_Min_Stack_Size = 0x4000; /* required amount of stack */

/* Specify the memory areas */
MEMORY
{
ITCMRAM (xrw) : ORIGIN = 0x00000000, LENGTH = 64K
DTCMRAM (xrw) : ORIGIN = 0x20000000, LENGTH = 128K
AXISRAM (xrw) : ORIGIN = 0x24000000, LENGTH = 1024K
AHBSRAM (xrw) : ORIGIN = 0x30000000, LENGTH = 128K
SRDSRAM (xrw) : ORIGIN = 0x38000000, LENGTH = 32K
BKPRAM  (xrw) : ORIGIN = 0x38800000, LENGTH = 4K
/* Use first 96k of flash for the firmware */
FLASH (xr)    : ORIGIN = 0x08000000, LENGTH = 128K - 32K
}

/* Define output sections */
SECTIONS
{
  /* Used by the startup to load vector into ITCMRAM */
  _sivect = LOADADDR(.isr_vector);

  /* The startup code goes first into FLASH and ITCMRAM */
  .isr_vector :
  {
    . = ALIGN(4);
    _svect = .;          /* define a global symbol at vector start */
    KEEP(*(.isr_vector)) /* Startup code */
    . = ALIGN(4);
    _evect = .;         /* define a global symbols at end of vector */
  } >ITCMRAM AT> FLASH

  /* The program code or data that should only go into FLASH */
  .flash :
  {
    . = ALIGN(4);
    *(.flash)
    *(.flash*)
    /* Menu and loader code that runs from flash to keep the ITCM free. Only
       code that is not time critical and never runs while the flash is
       written (firmware update) or while a cartridge is active. The firmware
       update (upd_program in sd_handle_select) must stay in the ITCM -
       checked by check_flash_code.py after linking. */
    *(.text.sd_handle_c128_only_warning)
    *(.text.sd_handle_change_dir)
    *(.text.sd_handle_crt_unsupported)
    *(.text.sd_handle_dir)
    *(.text.sd_handle_dir.part.*)
    *(.text.sd_handle_dir_next_page)
    *(.text.sd_handle_dir_prev_page)
    *(.text.sd_handle_dir_up)
    *(.text.sd_handle_save_updated_crt)
    *(.text.sd_handle_save_updated_reu)
    *(.text.sd_handle_save_updated_sram)
    *(.text.sd_send_page)
    *(.text.sd_dir_open)
    *(.text.crt_load_file)
    *(.text.crt_swap_init)
    *(.text.crt_get_handler)
    *(.text.crt_load_header)
    *(.text.crt_install_eapi)
    *(.text.load_prg*)
    *(.text.load_crt)
    *(.text.load_disk)
    *(.text.load_txt)
    *(.text.load_cfg)
    *(.text.get_file_type)
    *(.text.diag_send_result)
    *(.text.d64_select)
    *(.text.d64_send_page)
    *(.text.d64_format_entry*)
    *(.text.d64_dir)
    *(.text.d64_dir_up)
    *(.text.d64_find_element)
    *(.text.t64_select)
    *(.text.t64_send_page)
    *(.text.t64_dir)
    *(.text.t64_dir_up)
    *(.text.t64_read_dir)
    *(.text.t64_open*)
    *(.text.t64_open_image)
    *(.text.write_crt_file)
    *(.text.save_updated_file)
    *(.text.handle_unsaved_image)
    *(.text.handle_file_options)
    *(.text.utilities_init)
    *(.text.util_is_resident)
    *(.text.util_check)
    *(.text.util_read_header)
    *(.text.util_load)
    *(.text.util_find_resident)
    *(.text.util_get)
    *(.text.util_find*)
    *(.text.util_entry_done)
    *(.text.util_dir_create)
    *(.text.util_rtc_set)
    *(.text.util_c64_start_prg)
    *(.text.util_ext_match)
    *(.text.util_next_item)
    *(.text.util_entry)
    *(.text.util_select)
    *(.text.util_add_items)
    *(.text.utilities_add_file_options)
    *(.text.util_open)
    *(.text.util_mount)
    *(.text.uprg_table_open)
    *(.text.uprg_table_next)
    *(.text.uprg_file)
    *(.text.uprg_start)
    *(.text.uprg_write_image)
    *(.text.uprg_select)
    *(.text.g64_align)
    *(.text.uprg_add)
    *(.text.util_dir_first)
    *(.text.util_dir_next)
    *(.text.rtc_init)
    *(.text.rtc_init_mode*)
    *(.text.rtc_set)
    *(.text.f_mkdir)
    *(.text.format_path*)
    *(.text.options_dir)
    *(.text.options_add_text_block)
    *(.text.options_add_text_element)
    *(.text.convert_to_screen_code)
    *(.text.basic_get_filename)
    *(.text.settings_device_text)
    *(.text.autoload_reu)
    *(.text.chdir_reu)
    *(.text.reu_load_named)
    *(.text.reu_image_extension)
    *(.text.reu_write_file)
    *(.text.reu_write_d64)
    *(.text.sd_reu_updated*)
    *(.text.g64conv)
    *(.text.g64_to_d64)
    *(.text.disk_reu_load)
    *(.text.disk_reu_save)
    *(.text.disk_reu_save_cfg)
    *(.text.disk_reu_set_image)
    *(.text.disk_reu_write*)
    *(.text.Reset_Handler)
    *(.text.Default_Handler)
    *(.text.SystemInit)
    . = ALIGN(4);
  } >FLASH

  /* Used by the startup to load code into ITCMRAM */
  _sitext = LOADADDR(.text);

  /* The program code and other data goes into FLASH and ITCMRAM */
  .text :
  {
    . = ALIGN(4);
    _stext = .;        /* define a global symbol at code start */
    *(.text)           /* .text sections (code) */
    *(.text*)          /* .text* sections (code) */
    *(.glue_7)         /* glue arm to thumb code */
    *(.glue_7t)        /* glue thumb to arm code */
    *(.eh_frame)

    PROVIDE_HIDDEN (__init_start = .);
    KEEP (*(.init))
    PROVIDE_HIDDEN (__init_end = .);
    PROVIDE_HIDDEN (__fini_start = .);
    KEEP (*(.fini))
    PROVIDE_HIDDEN (__fini_end = .);
    . = ALIGN(4);
    _etext = .;        /* define a global symbols at end of code */
  } >ITCMRAM AT> FLASH

  /* Uninitialized data section, not initialized to zero */
  /* goes first into DTCMRAM */
  .uninit (NOLOAD) :
  {
    . = ALIGN(4);
    *(SORT(.uninit.*))  /* .uninit.* sections */
    *(.uninit*)         /* .uninit* sections */
    . = ALIGN(4);
  } >DTCMRAM

  /* Used by the startup to initialize data */
  _sidata = LOADADDR(.rodata);

  /* Constant data goes into FLASH and DTCMRAM */
  .rodata :
  {
    . = ALIGN(4);
    _sdata = .;        /* create a global symbol at data start */
    *(.rodata)         /* .rodata sections (constants, strings, etc.) */
    *(.rodata*)        /* .rodata* sections (constants, strings, etc.) */
    . = ALIGN(4);
  } >DTCMRAM AT> FLASH

  .ARM.extab   : { *(.ARM.extab* .gnu.linkonce.armextab.*) } >DTCMRAM AT> FLASH
  .ARM : {
    __exidx_start = .;
    *(.ARM.exidx*)
    __exidx_end = .;
  } >DTCMRAM AT> FLASH

  .preinit_array     :
  {
    PROVIDE_HIDDEN (__preinit_array_start = .);
    KEEP (*(.preinit_array*))
    PROVIDE_HIDDEN (__preinit_array_end = .);
  } >DTCMRAM AT> FLASH
  .init_array :
  {
    PROVIDE_HIDDEN (__init_array_start = .);
    KEEP (*(SORT(.init_array.*)))
    KEEP (*(.init_array*))
    PROVIDE_HIDDEN (__init_array_end = .);
  } >DTCMRAM AT> FLASH
  .fini_array :
  {
    PROVIDE_HIDDEN (__fini_array_start = .);
    KEEP (*(SORT(.fini_array.*)))
    KEEP (*(.fini_array*))
    PROVIDE_HIDDEN (__fini_array_end = .);
  } >DTCMRAM AT> FLASH

  ASSERT(__init_start == __init_end, ".init section present but C runtime init/fini support is disabled")
  ASSERT(__fini_start == __fini_end, ".fini section present but C runtime init/fini support is disabled")
  ASSERT(__preinit_array_start == __preinit_array_end, ".preinit_array section present but C runtime init/fini support is disabled")
  ASSERT(__init_array_start == __init_array_end, ".init_array section present but C runtime init/fini support is disabled")
  ASSERT(__fini_array_start == __fini_array_end, ".fini_array section present but C runtime init/fini support is disabled")

  /* Initialized data sections goes into RAM, load LMA copy after code */
  .data :
  {
    . = ALIGN(4);
    *(.data)           /* .data sections */
    *(.data*)          /* .data* sections */
    . = ALIGN(4);
    _edata = .;        /* define a global symbol at data end */
  } >DTCMRAM AT> FLASH


  /* Uninitialized data section */
  . = ALIGN(4);
  .bss :
  {
    /* This is used by the startup in order to initialize the .bss secion */
    _sbss = .;         /* define a global symbol at bss start */
    __bss_start__ = _sbss;
    *(.bss)
    *(.bss*)
    *(COMMON)
    . = ALIGN(4);
    _ebss = .;         /* define a global symbol at bss end */
    __bss_end__ = _ebss;
  } >DTCMRAM

  /* User_heap_stack section, used to check that there is enough RAM left */
  ._user_heap_stack :
  {
    . = ALIGN(8);
    PROVIDE ( end = . );
    PROVIDE ( _end = . );
    . = . + _Min_Heap_Size;
    . = . + _Min_Stack_Size;
    . = ALIGN(8);
  } >DTCMRAM

  /* SRAM1 section
  * Used as an uninitialized data section
  */
  .sram1 (NOLOAD) :
  {
    . = ALIGN(4);
    *(SORT(.sram1.*))
    *(.sram1*)

    . = ALIGN(4);
  } >AXISRAM

  /* SRAM2 section
  * Used as an uninitialized data section
  */
  .sram2 (NOLOAD) :
  {
    . = ALIGN(4);
    *(SORT(.sram2.*))
    *(.sram2*)

    . = ALIGN(4);
  } >AHBSRAM

  /* Remove information from the standard libraries */
  /DISCARD/ :
  {
    libc.a ( * )
    libm.a ( * )
    libgcc.a ( * )
  }

  .ARM.attributes 0 : { *(.ARM.attributes) }
}
