#!/usr/bin/env python3
"""check_flash_code.py <elf> - the firmware update must not run from flash.

Some menu and loader code runs from flash (see the .flash section in the
linker script). The firmware update erases and writes that flash, so
everything that can run from the start of the update until the restart
must be in the ITCM:
  - sd_handle_select itself (upd_program and the flash_* functions are
    inlined there; its other branches may call code in flash)
  - led_toggle, save_cfg, restart_to_menu and the flash_* functions if not
    inlined, and everything they call."""
import re, subprocess, sys

FLASH = 0x08000000
ROOTS = r'(upd_program|flash_|led_toggle|save_cfg|restart_to_menu)'

dis = subprocess.check_output(['arm-none-eabi-objdump', '-d', sys.argv[1]], text=True)
addr, calls, cur = {}, {}, None
for line in dis.splitlines():
    m = re.match(r'^([0-9a-f]{8}) <(.+)>:$', line)
    if m:
        cur = m.group(2)
        addr[cur] = int(m.group(1), 16)
        calls[cur] = set()
    elif cur:
        calls[cur].update(re.findall(r'\bb(?:l|lx|\.w|)\s+[0-9a-f]+ <([^>+]+)>', line))

# Functions that can run during the update (the root functions and all they call)
todo = [n for n in addr if re.match(ROOTS, n)]
seen = set()
while todo:
    name = todo.pop()
    if name not in seen:
        seen.add(name)
        todo += calls.get(name, ())

bad = sorted(n for n in seen if addr.get(n, 0) >= FLASH or n.endswith('_veneer'))
for name in bad:
    print('check_flash_code: %s runs from flash but is used by the firmware update' % name)
if not 0 < addr.get('sd_handle_select', FLASH) < FLASH:
    print('check_flash_code: sd_handle_select (firmware update) must be in the ITCM')
    bad.append('sd_handle_select')
sys.exit(1 if bad else 0)
