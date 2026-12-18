; RFDC - C64 side - talking to the drive (device fdev, command channel 15)
; Kernal routines only, no BASIC.
; dopen    open the command channel (carry = no drive)
; dclose   close it
; mw       (src) -> drive at dad, dlen bytes, in chunks of 32 (M-W)
; me       M-E at dad
; mr       dlen (1..255) bytes from dad -> (src)
; warte    wait for a drive module to end - it holds DATA low while running
; A = time limit in seconds. Carry = error, A = 1 did not start, 2 timeout
; dcmd     send a DOS command (text after the jsr, 0-terminated), status -> dst
; dsend    send a DOS command from cbuf (cblen bytes), status -> dst

SETLFS  = $ffba
SETNAM  = $ffbd
OPEN    = $ffc0
CLOSE   = $ffc3
CHKIN   = $ffc6
CHKOUT  = $ffc9
CLRCHN  = $ffcc
CHRIN   = $ffcf
CHROUT  = $ffd2
GETIN   = $ffe4
READST  = $ffb7
JIFFY   = $a2                   ; low byte of the jiffy clock (60 Hz)
CI2PRA  = $dd00                 ; bit 7 = DATA (0 = low)

src     = $fb                   ; pointer (2 bytes)

dopen   lda #15
        ldx fdev
        ldy #15
        jsr SETLFS
        lda #0
        jsr SETNAM
        jsr OPEN
        ldx #15
        jsr CHKOUT
        php
        jsr CLRCHN
        plp
        bcs do9
        jsr READST
        and #$80                ; device not present
        beq do8
do9     sec
        rts
do8     clc
        rts

dclose  lda #15
        jmp CLOSE

; --- M-W in chunks of 32 bytes
mw      lda dlen
        ora dlen+1
        bne mw1
        rts
mw1     lda dlen+1              ; chunk = min(32, dlen)
        bne mw2
        lda dlen
        cmp #32
        bcc mw3
mw2     lda #32
mw3     sta dn
        ldx #15
        jsr CHKOUT
        lda #"M"
        jsr CHROUT
        lda #"-"
        jsr CHROUT
        lda #"W"
        jsr CHROUT
        lda dad
        jsr CHROUT
        lda dad+1
        jsr CHROUT
        lda dn
        jsr CHROUT
        ldy #0
mw4     lda (src),y
        jsr CHROUT
        iny
        cpy dn
        bne mw4
        jsr CLRCHN
        lda src
        clc
        adc dn
        sta src
        bcc mw5
        inc src+1
mw5     lda dad
        clc
        adc dn
        sta dad
        bcc mw6
        inc dad+1
mw6     lda dlen
        sec
        sbc dn
        sta dlen
        bcs mw
        dec dlen+1
        jmp mw

; --- M-E
me      ldx #15
        jsr CHKOUT
        lda #"M"
        jsr CHROUT
        lda #"-"
        jsr CHROUT
        lda #"E"
        jsr CHROUT
        lda dad
        jsr CHROUT
        lda dad+1
        jsr CHROUT
        jmp CLRCHN

; --- M-R, dlen bytes (1..255) to (src)
mr      ldx #15
        jsr CHKOUT
        lda #"M"
        jsr CHROUT
        lda #"-"
        jsr CHROUT
        lda #"R"
        jsr CHROUT
        lda dad
        jsr CHROUT
        lda dad+1
        jsr CHROUT
        lda dlen
        jsr CHROUT
        jsr CLRCHN
        ldx #15
        jsr CHKIN
        ldy #0
mr1     jsr CHRIN
        sta (src),y
        iny
        cpy dlen
        bne mr1
        jmp CLRCHN

; --- wait until the module releases DATA
; first 5 jiffies (end of the command), then DATA must be low (within 30 jiffies),
; then until DATA is high or the time limit (A seconds) is reached
warte   sta wsek
        lda #60
        sta wjif
        lda JIFFY
        clc
        adc #5
wa1     cmp JIFFY
        bne wa1
        lda JIFFY
        clc
        adc #30
        sta wend
wa2     bit CI2PRA              ; DATA low?
        bpl wa3
        lda JIFFY
        cmp wend
        bne wa2
        lda #1                  ; module did not start
        sec
        rts
wa3     lda JIFFY
        sta wend
wa4     bit CI2PRA
        bmi wa9                 ; DATA released = done
        lda JIFFY
        cmp wend
        beq wa4
        sta wend
        dec wjif
        bne wa4
        lda #60
        sta wjif
        dec wsek
        bne wa4
        lda #2
        sec
        rts
wa9     clc
        rts

; --- DOS command, text follows the jsr (0-terminated)
dcmd    pla
        sta dcp
        pla
        sta dcp+1
        ldy #0
        sty cblen
dc1     inc dcp
        bne dc2
        inc dcp+1
dc2     ldx #0
        lda (dcp,x)
        beq dc3
        ldx cblen
        sta cbuf,x
        inc cblen
        jmp dc1
dc3     lda dcp+1
        pha
        lda dcp
        pha
; --- send the command in cbuf, read the status (dst = number, dsts = text)
dsend   ldx #15
        jsr CHKOUT
        ldy #0
ds1     cpy cblen
        beq ds2
        lda cbuf,y
        jsr CHROUT
        iny
        jmp ds1
ds2     jsr CLRCHN
; --- read the status
dstat   ldx #15
        jsr CHKIN
        ldy #0
        sty $90                 ; ST - ends the line on EOI, a timeout or no device,
dt1     jsr CHRIN               ; so a drive without an answer cannot hang RFDC here
        cmp #13
        beq dt2
        cpy #40
        bcs dt1a
        sta dsts,y
        iny
dt1a    lda $90
        beq dt1
dt2     lda #0
        sta dsts,y
        jsr CLRCHN
        lda dsts                ; two digits -> dst
        and #$0f
        asl
        sta dst
        asl
        asl
        clc
        adc dst
        sta dst
        lda dsts+1
        and #$0f
        clc
        adc dst
        sta dst
        rts

dcp     = $fd                   ; pointer for dcmd (2 bytes)
fdev    .byt 8                  ; device of the 1541 (devices.inc)
dad     .word 0
dlen    .word 0
dn      .byt 0
wsek    .byt 0
wjif    .byt 0
wend    .byt 0
cblen   .byt 0
cbuf    .dsb 48,0
dst     .byt 0
dsts    .dsb 41,0
