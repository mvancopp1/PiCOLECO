	;
	; savemsg.asm -- ColecoVision "saving, do not power off" screen
	;                (no BIOS calls, no BIOS font)
	;
	; Assemble with gasm80:   gasm80 savemsg.asm -o savemsg.rom -l savemsg.lst
	;
	; Everything is done with direct hardware access:
	;   - TMS9918 VDP via ports $BE (data) and $BF (control/register)
	;   - SN76489 sound chip via port $FF (silenced)
	;   - own 5x7 font, embedded below (only the characters the text needs)
	;
	; Sets Graphics I mode (32x24 tiles), black screen, loads the font, clears
	; the screen and prints three lines centred on the screen, then idles:
	;
	;   row 10:  "Saving Cartridge Data"             (21 chars, col 5)
	;   row 11:  "!! Do Not Power Off !!"            (22 chars, col 5)
	;   row 12:  "!! or Reset the Colecovision !!"   (31 chars, col 0)
	;
	; 10 blank rows above, 11 below (24 rows can't be split evenly around 3
	; lines); odd-length lines put the spare column on the right.
	;
	; The only ROM-visible bits of the BIOS are the 10-byte header and the NMI
	; vector below; the program itself never calls into the BIOS and never
	; reads its font.  Interrupts stay disabled, so the NMI is never taken.
	;

org_addr: equ $6000
org_offset: equ $8000 - org_addr
VDP_DATA:	equ $be
VDP_CTRL:	equ $bf
PSG:		equ $ff

NAME_TABLE:	equ $1800	; VRAM layout (set by the register table below)
COLOR_TABLE:	equ $2000
SPRITE_ATTR:	equ $1b00
RAM_TOP:	equ $6400	; 1 KB Coleco RAM ($6000-$7FFF mirrored)

	org org_addr

ifndef pencil
	db	$55, $aa
	dw	$00
	dw	$00
	dw	$00
	dw	$00
	dw	start + org_offset
else
    db	"COPYRIGHT SOUNDIC"     ; Required $8000-$8010 signature
    jp	start + org_offset      ; $8011: Main Entry
    jp	nmi_handler             ; $8014: NMI Handler

nmi_handler:
	retn
    
org org_addr+34
	db	"2.02M!PICOLECO!2026"
endif

START:
	di
;	Move reset loop into 1k internal Coleco ram
    ld	hl, $8000	; Load source address into HL
    ld	de, org_addr	; Load destination address into DE
    ld	bc, 768		; Load number of bytes to copy into BC
    ldir			; Copy block of memory
	jp	RAM_START		; Execute reset loop

RAM_START:
	ld sp,RAM_TOP

;	Silence the SGM audio
	ld b, 3			; Loop counter (3 channels: A, B, and C)
	ld c, 8			; Start with Register 8 (Channel A Amplitude)
SgmLoop:
	ld a, c			; Move register index (8, 9, or 10) to Accumulator
	out ($50), a	; Send to SGM Address Port
	xor a			; Clear Accumulator (A = 0)
	out ($51), a	; Send 0 to SGM Data Port
	inc c			; Move to next register (9 = Chan B, 10 = Chan C)
	djnz SgmLoop	; Decrement B and loop if B > 0

	; Silence the sound chip: volume 15 (off) on all four channels.
	ld a,$9f
	out (PSG),a
	ld a,$bf
	out (PSG),a
	ld a,$df
	out (PSG),a
	ld a,$ff
	out (PSG),a

	; Reading the VDP status port resets its control-port byte latch, so the
	; register writes below start in a known state.
	in a,(VDP_CTRL)

	; VDP registers: 8 (value, $80+register) pairs.
	ld hl,VDP_REGS
	ld b,16
	ld c,VDP_CTRL
	otir

	; Clear the whole pattern table (2 KB) so every unused character is blank.
	ld hl,$0000
	ld bc,$0800
	ld e,$00
	call vram_fill

	; Load the font: each entry is <char code> followed by 8 pattern bytes.
	ld hl,FONT
.glyph:
	ld a,(hl)		; char code, 0 ends the table
	or a
	jr z,.fontdone
	inc hl
	push hl
	ld l,a			; VRAM address = code * 8
	ld h,0
	add hl,hl
	add hl,hl
	add hl,hl
	call vram_addr
	pop hl
	ld b,8
	ld c,VDP_DATA
	otir			; 8 pattern bytes, HL advances
	jr .glyph
.fontdone:

	; Colors: white on black for every group of 8 characters.
	ld hl,COLOR_TABLE
	ld bc,32
	ld e,$f1
	call vram_fill

	; No sprites.
	ld hl,SPRITE_ATTR
	ld bc,128
	ld e,$d0
	call vram_fill

	; Clear the screen: 768 name-table entries = space.
	ld hl,NAME_TABLE
	ld bc,768
	ld e,$20
	call vram_fill

	; Text.  VRAM address = NAME_TABLE + row*32 + (32 - length) / 2
	ld hl,NAME_TABLE+9*32+(32-(LINE1_END-LINE1))/2
	call vram_addr
	ld a,($8440)	; Display Msgs?
	ld hl,LINE_EMPTY 
	cp  $a5			; Yes.
	jr nz, l1_empty
	ld hl,LINE1
l1_empty:
	ld b,LINE1_END-LINE1
	ld c,VDP_DATA
	otir

	ld hl,NAME_TABLE+11*32+(32-(LINE2_END-LINE2))/2
	call vram_addr
	ld a,($8440)	; Display Msgs?
	ld hl,LINE_EMPTY 
	cp  $a5			; Yes.
	jr nz, l2_empty
	ld hl,LINE2
l2_empty:
	ld b,LINE2_END-LINE2
	ld c,VDP_DATA
	otir

	ld hl,NAME_TABLE+12*32+(32-(LINE3_END-LINE3))/2
	call vram_addr
	ld a,($8440)	; Display Msgs?
	ld hl,LINE_EMPTY 
	cp  $a5			; Yes.
	jr nz, l3_empty
	ld hl,LINE3
l3_empty:
	ld b,LINE3_END-LINE3
	ld c,VDP_DATA
	otir

	; Everything is in place: R1 = $C0 turns the screen on.
	ld a,$c0
	out (VDP_CTRL),a
	ld a,$81
	out (VDP_CTRL),a

floop:
	ld	a,($8441)	; Is the cart finished loading?
	ld	b, 2		; Loop counter 
floop1:
	nop
	djnz floop1		; Decrement B and loop if B > 0
	cp	$a5			; a5 = done
	jr	nz, floop	; Try again (wait until loaded)

sloop:
	ld	a,($8442)	; Is the cart finished loading?
	ld	b, 2		; Loop counter 
sloop1:
	nop
	djnz sloop1		; Decrement B and loop if B > 0
	cp	$5a			; 5a = done
	jr	nz, floop	; Try again (wait until loaded)

tloop:
	ld	a,($8441)	; Is the cart finished loading?
	ld	b, 2		; Loop counter 
tloop1:
	nop
	djnz tloop1		; Decrement B and loop if B > 0
	cp	$a5			; a5 = done
	jr	nz, floop	; Try again (wait until loaded)

foloop:
	ld	a,($8442)	; Is the cart finished loading?
	ld	b, 2		; Loop counter 
foloop1:
	nop
	djnz foloop1	; Decrement B and loop if B > 0
	cp	$5a			; 5a = done
	jr	nz, floop	; Try again (wait until loaded)

	ld	a,($8443)	; Let the PiColeco know you are resetting

	ld	 bc, $50	; Loop counter $6b8f = 200ms
siloop1:
	dec  bc
	ld   a,b
	or   c
	jr   nz,siloop1
    ld   a,$0D

	im   0
ResetVDP:
    ; -------------------------------------------------------------------------
    ; 1. Clear VDP Register 0 (Mode Bits)
    ;    Default: 0x00 (Configures structural Graphics I Mode)
    ; -------------------------------------------------------------------------
    ld	a, 0x00              ; Value to write
    out	(VDP_CTRL), a
    ld	a, 0x80              ; Bit 7 + Register 0
    out	(VDP_CTRL), a

    ; -------------------------------------------------------------------------
    ; 2. Clear VDP Register 1 (Blank Screen, Disable Interrupts, 8x8 Sprites)
    ;    Default: 0x00 
    ; -------------------------------------------------------------------------
    ld	a, 0x00              ; Value to write
    out	(VDP_CTRL), a
    ld	a, 0x81              ; Bit 7 + Register 1
    out	(VDP_CTRL), a

    ; -------------------------------------------------------------------------
    ; 3. Clear VDP Register 7 (Background color to transparent (black))
    ;    Default: 0x00 
    ; -------------------------------------------------------------------------
    ld	a, 0x00              ; Value to write
    out	(VDP_CTRL), a
    ld	a, 0x87              ; Bit 7 + Register 7
    out	(VDP_CTRL), a

    ; -------------------------------------------------------------------------
    ; 3. Flush Internal 14-bit Address Latch & Status Flags
    ;    Reading the status port resets the internal multi-byte toggle phase
    ;    and clears the transient F, C, and 5S flags.
    ; -------------------------------------------------------------------------
    in	a, (VDP_CTRL)

	ld   a, 0
	ld   r, a
	ld   i, a
	jp	0			; Reset (Execute form location zero like power-up)

; ---------------------------------------------------------------------------
; vram_addr: set the VDP write address to HL.
vram_addr:
	ld a,l
	out (VDP_CTRL),a
	ld a,h
	or $40			; bit 6 = write
	out (VDP_CTRL),a
	ret

; vram_fill: HL = VRAM address, BC = byte count, E = value.
vram_fill:
	call vram_addr
.loop:
	ld a,e
	out (VDP_DATA),a
	dec bc
	ld a,b
	or c
	jr nz,.loop
	ret

; ---------------------------------------------------------------------------
; Register values (R0..R7).  R1 starts with the screen blanked ($80).
VDP_REGS:
	db $00,$80		; R0: Graphics I, no external video
	db $80,$81		; R1: 16K VRAM, screen OFF, no interrupt
	db $06,$82		; R2: name table   $1800
	db $80,$83		; R3: color table  $2000
	db $00,$84		; R4: pattern table $0000
	db $36,$85		; R5: sprite attributes $1B00
	db $07,$86		; R6: sprite patterns $3800
	db $01,$87		; R7: backdrop black

LINE1:
	db "Saving Cartridge Data"
LINE1_END:
LINE2:
	db "!! Do Not Power Off !!"
LINE2_END:
LINE3:
	db "!! or Reset the Colecovision !!"
LINE3_END:
LINE_EMPTY:
	db "                               "
LINE_EMPTY_END:

; ---------------------------------------------------------------------------
; Font: char code, then 8 rows of pixels (bits 6..2 = the 5 columns).
FONT:
	db $21,$10,$10,$10,$10,$10,$00,$10,$00	; '!'
	db $43,$38,$44,$40,$40,$40,$44,$38,$00	; 'C'
	db $44,$70,$48,$44,$44,$44,$48,$70,$00	; 'D'
	db $4e,$44,$64,$54,$4c,$44,$44,$44,$00	; 'N'
	db $4f,$38,$44,$44,$44,$44,$44,$38,$00	; 'O'
	db $50,$78,$44,$44,$78,$40,$40,$40,$00	; 'P'
	db $52,$78,$44,$44,$78,$50,$48,$44,$00	; 'R'
	db $53,$3c,$40,$40,$38,$04,$04,$78,$00	; 'S'
	db $61,$00,$00,$38,$04,$3c,$44,$3c,$00	; 'a'
	db $63,$00,$00,$38,$44,$40,$44,$38,$00	; 'c'
	db $64,$04,$04,$34,$4c,$44,$4c,$34,$00	; 'd'
	db $65,$00,$00,$38,$44,$7c,$40,$38,$00	; 'e'
	db $66,$18,$24,$20,$70,$20,$20,$20,$00	; 'f'
	db $67,$00,$00,$3c,$44,$44,$3c,$04,$38	; 'g'
	db $68,$40,$40,$58,$64,$44,$44,$44,$00	; 'h'
	db $69,$10,$00,$30,$10,$10,$10,$38,$00	; 'i'
	db $6c,$30,$10,$10,$10,$10,$10,$38,$00	; 'l'
	db $6e,$00,$00,$58,$64,$44,$44,$44,$00	; 'n'
	db $6f,$00,$00,$38,$44,$44,$44,$38,$00	; 'o'
	db $72,$00,$00,$58,$64,$40,$40,$40,$00	; 'r'
	db $73,$00,$00,$3c,$40,$38,$04,$78,$00	; 's'
	db $74,$20,$20,$70,$20,$20,$24,$18,$00	; 't'
	db $76,$00,$00,$44,$44,$44,$28,$10,$00	; 'v'
	db $77,$00,$00,$44,$44,$54,$54,$28,$00	; 'w'
	db 0			; end of table

