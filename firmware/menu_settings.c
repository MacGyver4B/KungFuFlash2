/*
 * Copyright (c) 2019-2024 Kim Jørgensen
 * Copyright (c) 2026 Holger Gryska, Lroby74 & Claude Opus 5.0 Code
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

static u16 settings_flags;

static u8 settings_refresh(OPTIONS_ELEMENT *element, const char *text)
{
    options_element_text(element, text);
    return menu->dir(menu->state);  // Refresh settings
}

static const char * setting_print(const char *setting, const char *value)
{
    sprint(scratch_buf, "%25s: %s", setting, value);
    return scratch_buf;
}

static const char * settings_basic_text(void)
{
    return setting_print("Persist BASIC selection",
        settings_flags & CFG_FLAG_NO_PERSIST ? "no" : "yes");
}

static u8 settings_basic_change(OPTIONS_STATE *state, OPTIONS_ELEMENT *element, u8 flags)
{
    if (settings_flags & CFG_FLAG_NO_PERSIST)
    {
        settings_flags &= ~CFG_FLAG_NO_PERSIST;
    }
    else
    {
        settings_flags |= CFG_FLAG_NO_PERSIST;
    }

    return settings_refresh(element, settings_basic_text());
}

static const char * settings_expansion_text(void)
{
    return setting_print("RAM expansion (REU)",
        settings_flags & CFG_FLAG_REU_DISABLED ? "no" : "yes");
}

static u8 settings_expansion_change(OPTIONS_STATE *state, OPTIONS_ELEMENT *element, u8 flags)
{
    if (settings_flags & CFG_FLAG_REU_DISABLED)
    {
        settings_flags &= ~CFG_FLAG_REU_DISABLED;
    }
    else
    {
        settings_flags |= CFG_FLAG_REU_DISABLED;
    }

    return settings_refresh(element, settings_expansion_text());
}

static const char * settings_clear_ram_text(void)
{
    return setting_print("Clear C64 RAM at start",
        settings_flags & CFG_FLAG_CLEAR_RAM ? "yes" : "no");
}

static u8 settings_clear_ram_change(OPTIONS_STATE *state, OPTIONS_ELEMENT *element, u8 flags)
{
    if (settings_flags & CFG_FLAG_CLEAR_RAM)
    {
        settings_flags &= ~CFG_FLAG_CLEAR_RAM;
    }
    else
    {
        settings_flags |= CFG_FLAG_CLEAR_RAM;
    }

    return settings_refresh(element, settings_clear_ram_text());
}

static const char * settings_autoload_reu_text(void)
{
    return setting_print("Autoload REU image",
        settings_flags & CFG_FLAG_REU_AUTOLOAD ? "yes" : "no");
}

static u8 settings_autoload_reu_change(OPTIONS_STATE *state, OPTIONS_ELEMENT *element, u8 flags)
{
    if (settings_flags & CFG_FLAG_REU_AUTOLOAD)
    {
        settings_flags &= ~CFG_FLAG_REU_AUTOLOAD;
    }
    else
    {
        settings_flags |= CFG_FLAG_REU_AUTOLOAD;
    }

    return settings_refresh(element, settings_autoload_reu_text());
}

static const char * settings_autostart_pxx_text(void)
{
    return setting_print("Autoboot programs",
        settings_flags & CFG_FLAG_AUTOSTART_PRG ? "yes" : "no");
}

static u8 settings_autostart_pxx_change(OPTIONS_STATE *state, OPTIONS_ELEMENT *element, u8 flags)
{
    if (settings_flags & CFG_FLAG_AUTOSTART_PRG)
    {
        settings_flags &= ~CFG_FLAG_AUTOSTART_PRG;
    }
    else
    {
        settings_flags |= CFG_FLAG_AUTOSTART_PRG;
    }

    return settings_refresh(element, settings_autostart_pxx_text());
}

static const char * settings_autostart_text(void)
{
    return setting_print("Autostart disk image",
        settings_flags & CFG_FLAG_AUTOSTART_D64 ? "yes" : "no");
}

static u8 settings_autostart_change(OPTIONS_STATE *state, OPTIONS_ELEMENT *element, u8 flags)
{
    if (settings_flags & CFG_FLAG_AUTOSTART_D64)
    {
        settings_flags &= ~CFG_FLAG_AUTOSTART_D64;
    }
    else
    {
        settings_flags |= CFG_FLAG_AUTOSTART_D64;
    }

    return settings_refresh(element, settings_autostart_text());
}

static u8 settings_device;

FLASH_CODE static const char * settings_device_text(void)
{
    char *buf = scratch_buf+ELEMENT_LENGTH;
    sprint(buf, "%u", settings_device);
    return setting_print("Permanent drive ID", buf);
}

static u8 settings_device_change(OPTIONS_STATE *state, OPTIONS_ELEMENT *element, u8 flags)
{
    if (++settings_device > DEVICE_BASE_MAX)
    {
        settings_device = DEVICE_BASE_MIN;
    }

    return settings_refresh(element, settings_device_text());
}

static u8 settings_extra;

// Secondary (floating) drive ID 8-11 next to the permanent one: automatic
// (first free one at the bus test before the drive emulation starts, shown
// in brackets) or fixed
static const char * settings_extra_text(void)
{
    char *buf = scratch_buf+ELEMENT_LENGTH;
    if (settings_extra)
    {
        sprint(buf, "%u", settings_extra);
    }
    else if (device_tested && cfg_file.device_extra >= 8 &&
             cfg_file.device_extra <= 11)
    {
        // the launcher tested the bus when the settings were opened
        sprint(buf, "auto (%u)", cfg_file.device_extra);
    }
    else
    {
        strcpy(buf, "auto");
    }
    return setting_print("Secondary drive ID", buf);
}

static u8 settings_extra_change(OPTIONS_STATE *state, OPTIONS_ELEMENT *element, u8 flags)
{
    if (!settings_extra)
    {
        settings_extra = 8;
    }
    else if (++settings_extra > 11)
    {
        settings_extra = 0;
    }

    return settings_refresh(element, settings_extra_text());
}

static const char * settings_pla_text(void)
{
    return setting_print("PLA for Kernal emulation",
        settings_flags & CFG_FLAG_PLA ? "fast" : "original");
}

static u8 settings_pla_change(OPTIONS_STATE *state, OPTIONS_ELEMENT *element, u8 flags)
{
    if (settings_flags & CFG_FLAG_PLA)
    {
        settings_flags &= ~CFG_FLAG_PLA;
    }
    else
    {
        settings_flags |= CFG_FLAG_PLA;
    }

    return settings_refresh(element, settings_pla_text());
}

static u8 settings_save(OPTIONS_STATE *state, OPTIONS_ELEMENT *element, u8 flags)
{
    cfg_file.flags = settings_flags;
    cfg_file.device_base = settings_device;
    cfg_file.device_fixed = settings_extra;

    sd_send_prg_message("Saving settings.");
    save_cfg();
    restart_to_menu();

    return CMD_NONE;
}

static u8 handle_settings(void)
{
    settings_flags = cfg_file.flags;
    settings_device = device_base();
    settings_extra = device_fixed();

    OPTIONS_STATE *options = options_init("Settings");
    options_add_empty(options);
    options_add_text_block(options, "Loaded REU image:");
    options_add_text_block(options, cfg_file.reu.file);
    options_add_text_element(options, settings_expansion_change, settings_expansion_text());
    options_add_text_element(options, settings_autoload_reu_change, settings_autoload_reu_text());
    options_add_text_element(options, settings_autostart_pxx_change, settings_autostart_pxx_text());
    options_add_text_element(options, settings_autostart_change, settings_autostart_text());
    options_add_text_element(options, settings_device_change, settings_device_text());
    options_add_text_element(options, settings_extra_change, settings_extra_text());
    options_add_text_element(options, settings_basic_change, settings_basic_text());
    options_add_text_element(options, settings_clear_ram_change, settings_clear_ram_text());
    options_add_text_element(options, settings_pla_change, settings_pla_text());
    options_add_text_element(options, settings_save, "Save");
    options_add_dir(options, "Cancel");
    return handle_options();
}
