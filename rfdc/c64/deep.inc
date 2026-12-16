; RFDC - C64 side - deep clean (shared part)
; Loads drive/deepclean.a65 (dc.bin, dcbin..dcend in the program) and erases
; tracks dvon..dbis including the half tracks, one call per track (time limit 5 s),
; progress "*" per track, at the end "ERASED IN x S" (time since t0).
; Used by RFDC-DEEPCLEAN (tracks 1-40.5).
; Needs drv.inc, number.inc and from the program prt, pnum8, zeit, pzeit, t0, d0,
; pbuf (4 bytes). Carry = drive hangs.

deep    jsr prt
        .byt "ERASING TRACK ", 0
        lda dvon
        jsr pnum8
        jsr prt
        .byt "-", 0
        lda dbis
        jsr pnum8
        jsr prt
        .byt " WITH HALF TRACKS ...", 13, 0
        lda #<dcbin
        sta src
        lda #>dcbin
        sta src+1
        lda #<$0300
        sta dad
        lda #>$0300
        sta dad+1
        lda #<(dcend-dcbin)
        sta dlen
        lda #>(dcend-dcbin)
        sta dlen+1
        jsr mw
        lda dvon
        sta dtr
dp1     lda dtr                 ; hs = 2 * track, anz = 2 (track and the half track after it)
        asl
        sta pbuf
        ldx #2
        stx pbuf+1
        ldx #0                  ; first
        lda dtr
        cmp dvon
        bne dp3
        inx
dp3     stx pbuf+2
        ldx #0                  ; last
        lda dtr
        cmp dbis
        bne dp4
        inx
dp4     stx pbuf+3
        lda #<pbuf
        sta src
        lda #>pbuf
        sta src+1
        lda #<$0600
        sta dad
        lda #>$0600
        sta dad+1
        lda #4
        sta dlen
        lda #0
        sta dlen+1
        jsr mw
        lda #<$0300
        sta dad
        lda #>$0300
        sta dad+1
        jsr me
        lda #5
        jsr warte
        bcs dp9
        lda #"*"                ; progress per track
        jsr CHROUT
        lda dtr
        cmp dbis
        beq dp5
        inc dtr
        jmp dp1
dp5
        lda #13
        jsr CHROUT
        jsr zeit
        sec
        sbc t0
        sta d0
        txa
        sbc t0+1
        sta d0+1
        jsr prt
        .byt "ERASED IN ", 0
        jsr pzeit
        jsr prt
        .byt " S", 13, 0
        clc
dp9     rts

dvon    .byt 1                  ; first track
dbis    .byt 40                 ; last track, the half track after it is erased too (40.5).
                                ; Not further - some heads hit the stop beyond track 41.
dtr     .byt 0
