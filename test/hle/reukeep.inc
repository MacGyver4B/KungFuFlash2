; REU DMA of 256 bytes between $C000+page*256 and REU $bb1234, bank in A,
; command in Y ($90 = C64 -> REU, $91 = REU -> C64), page in X
dma     sta $df06
        stx $df03
        lda #$00
        sta $df02
        sta $df07
        sta $df0a
        lda #$34
        sta $df04
        lda #$12
        sta $df05
        lda #1
        sta $df08
        sty $df01
        rts

; print the text at (X/Y), 0-terminated
print   stx $fb
        sty $fc
        ldy #0
pr1     lda ($fb),y
        beq pr2
        jsr $ffd2
        iny
        bne pr1
pr2     rts
