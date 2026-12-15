org_addr: equ $6000
org_offset: equ $8000 - org_addr
; Different headers needed for Colecovision and Pencil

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

start:
;	Disable Interrupts
	di
;	Move reset loop into 1k internal Coleco ram
    ld	hl, $8000	; Load source address into HL
    ld	de, org_addr	; Load destination address into DE
    ld	bc, 250		; Load number of bytes to copy into BC
    ldir			; Copy block of memory
	jp	RAM_START	; Execute reset loop

;	Not sure Pencil has peripherals at the SGM ports and
;	no SGM support in current Pencil carts, so we will not
;	do this just in case.
RAM_START:
ifndef pencil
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
endif

; Silence the PSG audio
IinitPsgAudio:
	ld a, $9F		; Latch Channel 0, Volume Register, 0xF (Mute)
	out ($FF), a

	ld a, $BF		; Latch Channel 1, Volume Register, 0xF (Mute)
	out ($FF), a

	ld a, $DF		; Latch Channel 2, Volume Register, 0xF (Mute)
	out ($FF), a

	ld a, $FF		; Latch Channel 3 (Noise), Volume Register, 0xF (Mute)
	out ($FF), a
	
ResetVDP:
    ; -------------------------------------------------------------------------
    ; 1. Clear VDP Register 0 (Mode Bits)
    ;    Default: 0x00 (Configures structural Graphics I Mode)
    ; -------------------------------------------------------------------------
    ld	a, 0x00              ; Value to write
    out	($a1), a
    ld	a, 0x80              ; Bit 7 + Register 0
    out	($a1), a

    ; -------------------------------------------------------------------------
    ; 2. Clear VDP Register 1 (Blank Screen, Disable Interrupts, 8x8 Sprites)
    ;    Default: 0x00 
    ; -------------------------------------------------------------------------
    ld	a, 0x00              ; Value to write
    out	($a1), a
    ld	a, 0x81              ; Bit 7 + Register 1
    out	($a1), a

    ; -------------------------------------------------------------------------
    ; 3. Clear VDP Register 7 (Background color to transparent (black))
    ;    Default: 0x00 
    ; -------------------------------------------------------------------------
    ld	a, 0x00              ; Value to write
    out	($a1), a
    ld	a, 0x87              ; Bit 7 + Register 7
    out	($a1), a

    ; -------------------------------------------------------------------------
    ; 3. Flush Internal 14-bit Address Latch & Status Flags
    ;    Reading the status port resets the internal multi-byte toggle phase
    ;    and clears the transient F, C, and 5S flags.
    ; -------------------------------------------------------------------------
    in	a, ($a1)
	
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

	ld	a,($8443)	; Let the PiColeco know you are resetting
	; Give time for PiColeco to enter new cart type loop
	; and delay after reset on an adam.
	ld	 bc, $ac1	; Loop counter $6b8f = 200ms
tloop1:
	dec  bc
	ld   a,b
	or   c
	jr   nz,tloop1

	im   0
	ld   a, 0
	ld   r, a
	ld   i, a
	jp	0			; Reset (Execute form location zero like power-up)
