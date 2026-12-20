; zeit.inc - fdc1581-zeit, C64 side. The drive (zdrv.a65) measures 4 revolutions and sends
; each itself (5152 bytes - drive $0A00-$1E1F, stamps, first stamps, status, flags) with its
; own bit protocol, then resets. Here to $2000-$707F, optionally SAVE "1581ZEIT" to drive 8
; (82 blocks). Evaluated on the PC (zeit81.py).

ZBUF    = $2000
ZLEN    = 5152
ZEND    = ZBUF + 4 * ZLEN
zp2     = $fd                   ; pointer (2)

zeit    jsr prt
        .byt "4 REVOLUTIONS OF TRACK 40 (ABOUT 40 S)", 13, 0
        lda #0
        sta zrep
        lda #<ZBUF
        sta src
        lda #>ZBUF
        sta src+1
        jsr listen              ; M-E $0300 - once, the drive sends the data itself
        ldx #0
ze1     lda cmde,x
        jsr CIOUT
        inx
        cpx #5
        bne ze1
        sei
        lda $d011
        and #$ef
        sta $d011
        jsr UNLSN
        jsr clock
        lda $d011
        ora #$10
        sta $d011
        cli
zr1     jsr waitdone            ; one revolution measured - DATA released
        bcc zr1a
        jsr prt
        .byt "DRIVE DOES NOT FINISH", 13, 0
        jmp fin
zr1a    sei
        lda #<ZLEN
        sta za
        lda #>ZLEN
        sta za+1
zr2     jsr rxb
        ldy #0
        sta (src),y
        inc src
        bne zr4
        inc src+1
zr4     lda za
        bne zr5
        dec za+1
zr5     dec za
        lda za
        ora za+1
        bne zr2
        cli
        sec                     ; the last 32 bytes (drive $1E00-$1E1F) to res
        lda src
        sbc #32
        sta zp2
        lda src+1
        sbc #0
        sta zp2+1
        ldy #31
zr3     lda (zp2),y
        sta res,y
        dey
        bpl zr3
        jsr prt                 ; status at +$14, flags at +$1E
        .byt "REV ", 0
        lda zrep
        clc
        adc #"1"
        jsr CHROUT
        ldx #0
zr6     stx ex
        lda #" "
        jsr CHROUT
        ldx ex
        lda res+$14,x
        jsr phex
        ldx ex
        inx
        cpx #10
        bne zr6
        lda res+$1e
        beq zr7
        jsr prt
        .byt " TIMEOUT", 0
zr7     lda #13
        jsr CHROUT
        inc zrep
        lda zrep
        cmp #4
        beq zs0
        jmp zr1
zs0     lda #0                  ; the drive resets - 3 s
        sta $a1
        sta $a2
zw      lda $a2
        cmp #180
        bcc zw
        jsr prt
        .byt 13, "S = SAVE 1581ZEIT TO DRIVE 8 (82 BLOCKS)", 13
        .byt "OTHER KEY = END", 13, 0
zk      jsr GETIN
        beq zk
        cmp #"S"
        bne zs9
        lda #zname9-zname
        ldx #<zname
        ldy #>zname
        jsr $ffbd               ; SETNAM
        lda #1
        ldx #DRIVE
        ldy #0
        jsr $ffba               ; SETLFS
        lda #<ZBUF
        sta src
        lda #>ZBUF
        sta src+1
        lda #src
        ldx #<ZEND
        ldy #>ZEND
        jsr $ffd8               ; SAVE
        bcs zs8
        jsr prt
        .byt "SAVED", 13, 0
        jmp fin
zs8     jsr prt
        .byt "SAVE ERROR", 13, 0
zs9     jmp fin

; one byte from the drive - per bit CLK low (request), ~26 cycles, read DATA (low = 1),
; release CLK, ~26 cycles. MSB first.
rxb     ldy #8
rx1     lda $dd00
        ora #$10
        sta $dd00
        ldx #5
rx2     dex
        bne rx2
        lda $dd00
        asl                     ; C = DATA (1 = released = bit 0)
        rol zb
        lda $dd00
        and #$ef
        sta $dd00
        ldx #5
rx3     dex
        bne rx3
        dey
        bne rx1
        lda zb
        eor #$ff
        rts

zname   .byt "1581ZEIT"
zname9
zrep    .byt 0
zb      .byt 0
za      .word 0
