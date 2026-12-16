; RFDC - C64 side - arithmetic and output
;
; prt      print the text after the jsr (0-terminated)
; pdec     print d0..d2 (24 bit) as decimal
; usec     steps (nn, 16 bit) of the measurement -> us in d0..d2 = 105 n + 14 int(n/256) + 52
; rpm100   us in d0..d2 -> rpm * 100 in d0..d1 (6 000 000 000 / us)
; prpm     print rpm * 100 (d0..d1) as "299.37"
; gaps     ta/tb (us, 24 bit) -> gap[4], vor[4], rest[4]; carry = not possible
; (cp = ta/bt, cx = tb/bt+1, rs = max(NAHTAB+2, up((tb-ta)/bt)),
; gap = (cp-rs-ns*353)/ns, vor = cx-cp-1+NAHTAB+NAHTUE, rest = cp-ns*(353+gap)-NAHTAB)
; Written are vor + ns*(353+gap) + rest = tb/bt + NAHTUE bytes. The end of the track
; overwrites the start of its own lead-in (no old content under the seam) and ends
; NAHTAB bytes before the sync of sector 0, calculated with the fastest measured
; revolution (ta).

NAHTAB  = 18                    ; distance seam - sync of sector 0 (with 10 the track end ran
                                ; into the sync now and then on real drives)
NAHTUE  = 7                     ; overlap of the track end with its own lead-in
; div24    d0..d2 / dv (up to 128) -> d0..d2, remainder rr

prt     pla
        sta pp
        pla
        sta pp+1
pt1     inc pp
        bne pt2
        inc pp+1
pt2     ldx #0
        lda (pp,x)
        beq pt3
        jsr CHROUT
        jmp pt1
pt3     lda pp+1
        pha
        lda pp
        pha
        rts

pdec    ldx #0                  ; digits in reverse order
pd1     lda #10
        sta dv
        txa
        pha
        jsr div24
        pla
        tax
        lda rr
        ora #"0"
        sta ziff,x
        inx
        lda d0
        ora d0+1
        ora d0+2
        bne pd1
pd2     dex
        lda ziff,x
        jsr CHROUT
        txa
        bne pd2
        rts

div24   lda #0
        sta rr
        ldx #24
dl1     asl d0
        rol d0+1
        rol d0+2
        rol rr
        lda rr
        cmp dv
        bcc dl2
        sbc dv
        sta rr
        inc d0
dl2     dex
        bne dl1
        rts

usec    lda nn
        sta d0
        sta ss
        lda nn+1
        sta d0+1
        sta ss+1
        lda #0
        sta d0+2
        sta ss+2
        ldy #3
        jsr shad
        ldy #2
        jsr shad
        ldy #1
        jsr shad
        lda nn+1                ; 14 * hi + 52
        asl
        asl
        asl
        asl
        sec
        sbc nn+1
        sec
        sbc nn+1
        clc
        adc #52
        clc
        adc d0
        sta d0
        bcc us1
        inc d0+1
        bne us1
        inc d0+2
us1     rts
shad    asl ss
        rol ss+1
        rol ss+2
        dey
        bne shad
        clc
        lda d0
        adc ss
        sta d0
        lda d0+1
        adc ss+1
        sta d0+1
        lda d0+2
        adc ss+2
        sta d0+2
        rts

; --- 6 000 000 000 / us (40 bit by 24 bit)
rpm100  ldx #2
rp0     lda d0,x
        sta dvs,x
        dex
        bpl rp0
        lda #$00                ; 6e9 = $01 65A0 BC00
        sta q40
        lda #$bc
        sta q40+1
        lda #$a0
        sta q40+2
        lda #$65
        sta q40+3
        lda #$01
        sta q40+4
        lda #0
        sta r24
        sta r24+1
        sta r24+2
        ldx #40
rp1     asl q40
        rol q40+1
        rol q40+2
        rol q40+3
        rol q40+4
        rol r24
        rol r24+1
        rol r24+2
        lda r24
        sec
        sbc dvs
        tay
        lda r24+1
        sbc dvs+1
        sta tm
        lda r24+2
        sbc dvs+2
        bcc rp2
        sta r24+2
        lda tm
        sta r24+1
        sty r24
        inc q40
rp2     dex
        bne rp1
        lda q40
        sta d0
        lda q40+1
        sta d0+1
        lda #0
        sta d0+2
        rts

prpm    lda #100
        sta dv
        jsr div24
        lda rr
        pha
        jsr pdec
        lda #"."
        jsr CHROUT
        pla
        sta d0
        lda #0
        sta d0+1
        sta d0+2
        lda d0
        cmp #10
        bcs pr1
        lda #"0"
        jsr CHROUT
pr1     jmp pdec

; --- gaps per zone
gaps    ldx #3
gz      stx zone
        lda bttab,x
        sta dv
        ldx #2
gz1     lda ta,x
        sta d0,x
        dex
        bpl gz1
        jsr div24
        lda d0
        sta cp
        lda d0+1
        sta cp+1
        ldx #2
gz2     lda tb,x
        sta d0,x
        dex
        bpl gz2
        jsr div24
        lda d0
        sec
        sbc cp
        clc
        adc #NAHTAB+NAHTUE
        ldx zone
        sta vor,x
        lda tb
        sec
        sbc ta
        sta d0
        lda tb+1
        sbc ta+1
        sta d0+1
        lda tb+2
        sbc ta+2
        sta d0+2
        lda dv
        sec
        sbc #1
        clc
        adc d0
        sta d0
        bcc gz3
        inc d0+1
        bne gz3
        inc d0+2
gz3     jsr div24
        lda d0+1
        ora d0+2
        bne gzf
        lda d0
        cmp #200
        bcs gzf
        cmp #NAHTAB+2           ; reserve - run-out rs+rr-NAHTAB at least 2
        bcs gz4
        lda #NAHTAB+2
gz4     ldx zone
        sta rsz,x
        sta rs
        lda cp
        sec
        sbc rs
        sta w16
        lda cp+1
        sbc #0
        sta w16+1
        lda w16
        sec
        sbc ktlo,x
        sta d0
        lda w16+1
        sbc kthi,x
        sta d0+1
        bcc gzf
        lda #0
        sta d0+2
        lda nstab,x
        sta dv
        jsr div24
        lda d0+1
        bne gzf
        lda d0
        cmp #4
        bcc gzf
        ldx zone
        sta gap,x
        lda rs
        clc
        adc rr
        sec
        sbc #NAHTAB
        sta rest,x
        dex
        bmi gzok
        jmp gz
gzok    clc
        rts
gzf     sec
        rts

bttab   .byt 32,30,28,26        ; us per byte, zone 0..3
nstab   .byt 17,18,19,21
ktlo    .byt <6001,<6354,<6707,<7413
kthi    .byt >6001,>6354,>6707,>7413

pp      = $fd                   ; used only briefly (like dcp)
d0      .byt 0,0,0
dv      .byt 0
rr      .byt 0
ss      .byt 0,0,0
nn      .word 0
ziff    .dsb 10,0
dvs     .byt 0,0,0
q40     .byt 0,0,0,0,0
r24     .byt 0,0,0
tm      .byt 0
zone    .byt 0
cp      .word 0
rs      .byt 0
w16     .word 0
ta      .byt 0,0,0
tb      .byt 0,0,0
gap     .byt 0,0,0,0
vor     .byt 0,0,0,0
rest    .byt 0,0,0,0
rsz     .byt 0,0,0,0
