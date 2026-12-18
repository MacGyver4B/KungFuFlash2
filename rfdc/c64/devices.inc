; RFDC - C64 side - find the KFF2 and the 1541
; The KFF2 answers on its base device (12-30, default 12) and on the first
; number of 8-11 that no other device used at start-up. A tool started from
; the KFF2 utility menu is loaded from that number (FA = $BA).
; gstart   call first - remembers the device the program was loaded from (FA)
; geraete  finds the KFF2 and the 1541, sets kdev (0 = no KFF2) and fdev,
; shows both. Carry = no 1541 found on 8-11.
; KFF2 - "R-I" on the load device, else on 12; the answer "00,KFF2,..." = KFF2.
; 1541 - first device of 8-11 that is present, does not answer as KFF2 (a real
; 1541 answers "R-I" with a syntax error) and has "1541" in its DOS message
; (73 after "UI", e.g. "CBM DOS V2.6 1541"). Other drives (1571, 1581, SD2IEC)
; are skipped.
; KFF2 with an older firmware (no R-I, it answers "00, OK") - if no KFF2
; answered, "UI" on the load device and on 12; "73,KUNG FU FLASH ..." = such a
; KFF2. RFDC then works without it (no SD images) and says so.

FA      = $ba

gstart  lda FA
        sta glade
        rts

geraete jsr gready              ; drives finished their start-up
        lda #8                  ; first the 1541 - "UI" on 8-11 (as RFDC1581)
        sta gnr
ge4     lda gnr
        sta fdev
        jsr ist1541
        bcc ge6
        inc gnr
        lda gnr
        cmp #12
        bcc ge4
        jsr prt
        .byt 18, "NO 1541 ON DEVICE 8-11", 146, 13, 0
        sec
        rts
ge6     lda #0                  ; then the KFF2 - "R-I" on the load device, else on 12
        sta kdev
        lda glade
        cmp #8
        bcc ge1
        cmp #31
        bcs ge1
        cmp gnr
        beq ge1
        jsr istkff
        bcc ge2
ge1     lda #12
        jsr istkff
        bcc ge2
        jsr altkff              ; no KFF2 - one with an older firmware?
        jmp ge3
ge2     lda fdev
        sta kdev
ge3     lda gnr
        sta fdev
        jsr prt
        .byt "1541 ON DEVICE ", 0
        lda fdev
        jsr gzahl
        lda kdev
        beq ge7
        jsr prt
        .byt ", KFF2 ON ", 0
        lda kdev
        jsr gzahl
ge7     jsr prt
        .byt 13, 0
        clc
        rts

; --- wait until 3 s after the reset of the C64 (jiffy clock TI). With the KFF2 a
; program can run 1 s after power-on, while a 1541 still tests its RAM: a drive
; that sees ATN before its DOS runs misses the ATN edge, holds DATA and the
; Kernal waits for it forever. Without effect if the C64 has run longer.
gready  cli
gr1     lda $a0
        ora $a1
        bne gr9
        lda $a2
        cmp #180
        bcc gr1
gr9     rts

; --- check device A. Carry clear = KFF2. Else gfehl = 1 not present,
; gfehl = 0 present, but not a KFF2.
istkff  sta fdev
        lda #0
        sta $90                 ; clear ST (old "not present" status)
        lda #1
        sta gfehl
        jsr dopen
        bcs ik9
        lda #0
        sta gfehl
        jsr dcmd
        .byt "R-I", 0
        jsr dclose
        ldx #7
ik1     lda dsts,x
        cmp gkff,x
        bne ik8
        dex
        bpl ik1
        clc
        rts
ik8     sec
        rts
ik9     jsr dclose
        sec
        rts

; --- KFF2 with an older firmware on the load device or on 12? Then a note.
altkff  lda glade
        cmp #8
        bcc ak1
        cmp #31
        bcs ak1
        jsr istkfu
        bcc ak2
ak1     lda #12
        jsr istkfu
        bcs ak9
ak2     jsr prt
        .byt "KFF2 FIRMWARE TOO OLD -", 13, "NO SD AND IMAGE FUNCTIONS", 13, 0
ak9     rts

; --- device A - carry clear = its DOS message after "UI" is "73,KUNG FU FLASH"
istkfu  sta fdev
        lda #0
        sta $90
        jsr dopen
        bcs ku9
        jsr dcmd
        .byt "UI", 0
        jsr dclose
        ldx #15
ku1     lda dsts,x
        cmp gkfu,x
        bne ku8
        dex
        bpl ku1
        clc
        rts
ku8     sec
        rts
ku9     jsr dclose
        sec
        rts

; --- device fdev - carry clear = its DOS message (after "UI") contains "1541"
ist1541 jsr dopen
        bcs i19
        jsr dcmd
        .byt "UI", 0
        jsr dclose
        ldx #0
i11     lda dsts,x
        beq i18
        cmp #"1"
        bne i12
        lda dsts+1,x
        cmp #"5"
        bne i12
        lda dsts+2,x
        cmp #"4"
        bne i12
        lda dsts+3,x
        cmp #"1"
        bne i12
        clc
        rts
i12     inx
        bne i11
i18     sec
        rts
i19     jsr dclose
        sec
        rts

; --- print the number 0-99 in A
gzahl   ldx #"0"-1
gq1     inx
        sec
        sbc #10
        bcs gq1
        adc #10+"0"
        pha
        txa
        cmp #"0"
        beq gq2
        jsr CHROUT
gq2     pla
        jmp CHROUT

gkff    .byt "00,KFF2,"
gkfu    .byt "73,KUNG FU FLASH"
glade   .byt 0
gnr     .byt 0
gfehl   .byt 0
kdev    .byt 0
