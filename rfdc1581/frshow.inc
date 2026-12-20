; frshow.inc - results of frdrv.a65 (fdc1581-frame), res = drive $094C..$09DB

frshow  lda res
        and #2
        beq fw1
        jsr prt
        .byt "WD TIMEOUT", 13, 0
fw1     jsr prt
        .byt "VARYING BYTES ", 0
        lda res+1
        ldx res+2
        jsr pd16
        jsr prt
        .byt 13, "16 BYTES MIN ", 0
        lda res+3
        ldx res+4
        jsr pd16
        jsr prt
        .byt " MAX ", 0
        lda res+5
        ldx res+6
        jsr pd16
        jsr prt
        .byt " CYCLES", 13, "  (PLAN 1021-1029) GAP ", 0
        lda res+7
        jsr pdec8
        jsr prt
        .byt "-", 0
        lda res+8
        jsr pdec8
        jsr prt
        .byt 13, "511 GAPS", 0
        ldx #0
fw2     stx ex
        txa
        beq fw2a
        cmp #10
        bne fw3
fw2a
        lda #13
        jsr CHROUT
fw3     lda #" "
        jsr CHROUT
        ldx ex
        lda res+$14,x
        pha
        lda res+$15,x
        tax
        pla
        jsr pd16
        ldx ex
        inx
        inx
        cpx #20
        bne fw2
        jsr prt
        .byt 13, "REF STATUS", 0
        ldx #0
fw4     stx ex
        lda #" "
        jsr CHROUT
        ldx ex
        lda res+$0a,x
        jsr phex
        ldx ex
        inx
        cpx #10
        bne fw4
        jsr prt
        .byt 13, "D (+8 = RFDC1581) LD = LOST DATA SECTORS"
        .byt 13, "ER = BYTES BEFORE DRQ (* = 10 OR MORE)"
        .byt 13, "      000000000011111111112222"
        .byt 13, "      012345678901234567890123"
        .byt 13, "16 LD ", 0
        ldx #$30
        jsr frrow
        jsr prt
        .byt 13, "16 ER ", 0
        ldx #$48
        jsr frrow
        jsr prt
        .byt 13, " 8 LD ", 0
        ldx #$60
        jsr frrow
        jsr prt
        .byt 13, " 8 ER ", 0
        ldx #$78
        jsr frrow
        lda #13
        jsr CHROUT
        rts

; 24 counts from res+x - . for 0, 1-9, * for 10 or more
frrow   ldy #24
fr1     lda res,x
        beq fr2
        cmp #10
        bcs fr3
        ora #"0"
        bne fr4
fr2     lda #"."
        bne fr4
fr3     lda #"*"
fr4     jsr CHROUT
        inx
        dey
        bne fr1
        rts
