#!/usr/bin/env python3
"""genck.py - ckl.inc: checksum loop of the C64 (xor over all bytes). 16 bytes per pass, eor abs,y with the page
patched per page, ~5 cycles per byte. Out - A = sum. Uses X, Y and the zero page byte ckp (pages)."""
N = 16
o = []
o.append('        lda #0')
o.append('        sta cks')
o.append('        lda #>DBUF')
o.append('        sta ckp')
o.append('ckpg    lda ckp                 ; page into the 16 eor instructions')
for k in range(N):
    o.append('        sta ce%d+2' % k)
o.append('        lda cks')
o.append('        ldy #0')
o.append('ck1')
for k in range(N):
    o.append('ce%d     eor DBUF+%d,y' % (k, k))
o.append('        tax                     ; next 16 bytes')
o.append('        tya')
o.append('        clc')
o.append('        adc #%d' % N)
o.append('        tay')
o.append('        txa')
o.append('        bcc ck1')
o.append('        sta cks')
o.append('        inc ckp')
o.append('        lda ckp')
o.append('        cmp #>(DBUF+20*256)')
o.append('        beq ckd')
o.append('        jmp ckpg')
o.append('ckd     lda cks')
open('ckl.inc', 'w').write('\n'.join(o) + '\n')
