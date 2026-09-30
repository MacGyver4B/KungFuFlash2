// SPDX-License-Identifier: MIT
// ROM-only Type-32 extension: $de00 selects 128 or 256 paired 8 KiB banks.
// Sparse images retain erased ($ff) data for missing banks and ROM halves.
// The bus callbacks only request a refill; SD reads run under the shared DMA hold.
__attribute__((section(".sram2.3"))) static FSIZE_t easyflash_extended_romh_offset[CRT_CACHE_LOGICAL_BANKS];

// Inspect the complete packet chain without changing the ordinary EF loader.
// A positive result defers loading to the persistent, foreground-owned file.
__attribute__((section(".flash"),noinline)) static int easyflash_extended_probe(FIL *file)
{
    FSIZE_t start = f_tell(file);
    bool extended = false;
    unsigned chips = 0;
    while (!f_eof(file))
    {
        CRT_CHIP_HEADER header;
        if (++chips > 512 || !crt_load_chip_header(file, &header)) return -1;
        FSIZE_t at = f_tell(file);
        FSIZE_t end = at + header.packet_length - sizeof(CRT_CHIP_HEADER);
        if (end < at || end > f_size(file) || !file_seek(file, end)) return -1;
        if (header.bank >= 64) extended = true;
    }
    if (!file_seek(file, start)) return -1;
    return extended ? 1 : 0;
}

__attribute__((section(".flash"),noinline)) static bool easyflash_extended_scan(FIL *file)
{
    u8 valid[CRT_CACHE_LOGICAL_BANKS] = {0};
    u16 highest = 0;
    unsigned chips = 0;
    for (unsigned bank = 0; bank < CRT_CACHE_LOGICAL_BANKS; bank++)
    {
        magic_desk_16_bank_offset[bank] = MD16_OFFSET_INVALID;
        easyflash_extended_romh_offset[bank] = MD16_OFFSET_INVALID;
    }
    while (!f_eof(file))
    {
        CRT_CHIP_HEADER header;
        if (!crt_load_chip_header(file, &header) || ++chips > 512 ||
            header.bank >= CRT_CACHE_LOGICAL_BANKS || header.image_size != 8192 ||
            header.packet_length != sizeof(CRT_CHIP_HEADER) + 8192 ||
            (header.chip_type != CRT_CHIP_ROM && header.chip_type != CRT_CHIP_FLASH) ||
            (header.start_address != 0x8000 && header.start_address != 0xa000 &&
             header.start_address != 0xe000))
            return false;
        unsigned half = header.start_address == 0x8000 ? 1 : 2;
        if (valid[header.bank] & half) return false;
        FSIZE_t at = f_tell(file);
        FSIZE_t end = at + header.packet_length - sizeof(CRT_CHIP_HEADER);
        if (end < at || end > f_size(file)) return false;
        valid[header.bank] |= half;
        if (half == 1) magic_desk_16_bank_offset[header.bank] = at;
        else easyflash_extended_romh_offset[header.bank] = at;
        if (highest < header.bank) highest = header.bank;
        if (!file_seek(file, end)) return false;
    }
    if (!chips || highest < 64) return false;
    u16 banks = highest >= 128 ? 256 : 128;
    memset(valid, 1, banks); // Missing address lines read as erased ROM.
    magic_desk_16_logical_banks = banks;
    magic_desk_16_cache_set_layout(valid);
    return true;
}

__attribute__((section(".flash"),noinline)) static bool easyflash_extended_read_bank(u8 bank, u8 *destination)
{
    if (!magic_desk_16_file_open) return false;
    FSIZE_t offsets[2] = {magic_desk_16_bank_offset[bank], easyflash_extended_romh_offset[bank]};
    for (unsigned half = 0; half < 2; half++)
    {
        u8 *out = destination + half * 8192;
        if (offsets[half] == MD16_OFFSET_INVALID) memset(out, 0xff, 8192);
        else if (!file_seek(&magic_desk_16_file, offsets[half]) ||
                 file_read(&magic_desk_16_file, out, 8192) != 8192) return false;
    }
    return true;
}

__attribute__((section(".flash"),noinline)) static bool load_easyflash_extended(void)
{
    crt_buf_invalidate();
    magic_desk_16_close_file();
    magic_desk_16_cache_reset();
    if (!cfg_file.file[0] || !chdir_last() ||
        !file_open(&magic_desk_16_file, cfg_file.file, FA_READ)) return false;
    magic_desk_16_file_open = true;
    CRT_HEADER header;
    bool loaded = crt_load_header(&magic_desk_16_file, &header) &&
        header.cartridge_type == CRT_EASYFLASH && header.exrom == 1 && header.game == 0 &&
        easyflash_extended_scan(&magic_desk_16_file);
    for (u8 slot = 0; loaded && slot < MD16_CACHE_SLOTS; slot++)
        loaded = easyflash_extended_read_bank(slot, crt_banks[slot]) &&
            magic_desk_16_cache_publish_loaded(slot, slot);
    if (!loaded || !magic_desk_16_cache_start(0))
    {
        magic_desk_16_close_file();
        magic_desk_16_cache_reset();
        return false;
    }
    easyflash_extended = true;
    crt_buf_valid(MD16_CACHE_SLOTS);
    return true;
}
