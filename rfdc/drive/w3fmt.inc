; w3drv - format a track (included in w3drv.a65 - resident, in page 4)
; Format a track - BUF+1 gap g, BUF+2/3 rest, BUF+4.. headers (10 per sector)
; Cycle exact - at most ~20 cycles of code between two bytes, counters in advance
format  lda #1
        sta fmode
        clc                     ; 337 + g -> fgl / fgy (hi + 1)
        lda #<337
        adc PAR+1
        sta fgl
        lda #2                  ; >337 + 1
        adc #0
        sta fgy
        ldx PAR+3               ; rest -> ftl / fty (hi + 1), lo is >= 10
        inx
        stx fty
        lda #0
        sta fhx
        lda secs
        sta fs
        lda #$55
        sta DATA2
        lda #$ff
        sta DDRA2
        lda PCR2
        and #$1f
        ora #$c0
        sta PCR2
        clv
        lda #$55                ; lead-in 36 bytes - the end of the track runs 4 bytes into it,
        ldx #36                 ; 32 remain before the header sync of sector 0
fo0     bvc fo0
        clv
        sta DATA2
        dex
        bne fo0
fo1     lda #$ff                ; 5 sync
        ldx #5
fo2     bvc fo2
        clv
        sta DATA2
        dex
        bne fo2
        ldx fhx                 ; 10 header bytes
        ldy #10
fo3     lda PAR+4,x
fo4     bvc fo4
        clv
        sta DATA2
        inx
        dey
        bne fo3
        stx fhx
        lda #$55                ; 337 + g gap bytes
        ldx fgl
        ldy fgy
fo6     bvc fo6
        clv
        sta DATA2
        dex
        bne fo6
        dey
        bne fo6
        dec fs
        bne fo1
        ldx PAR+2               ; rest - runs into the lead-in
        ldy fty
fo7     bvc fo7
        clv
        sta DATA2
        dex
        bne fo7
        dey
        bne fo7
