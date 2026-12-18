; A homebrew test program for the Namco Z80 maze board, written for Emulate's
; tests. It fills the whole tile map (the side rows included) with a pattern
; the tests can predict, sets up eight sprites with every flip, programs the
; three sound voices, enables the vblank interrupt in IM 2, and from then on:
;
; - each vblank, counts the interrupt under whichever of two vectors it came
;   through and writes the other vector to the port, so the two handlers take
;   turns; moves the sprites; sweeps voice 1's frequency;
; - in its main loop, feeds the watchdog, copies IN0, IN1 and the DIP switches
;   into work RAM, turns voice 2 on while coin 1 is held, flips the screen
;   while P1 up is held, and hangs (DI, HALT) while 1P start is held so the
;   watchdog can be seen to reset it.
;
; The tests read the work RAM variables below, so their addresses are fixed.

VRAM        EQU 0x4000          ; tile codes
CRAM        EQU 0x4400          ; tile colours
SPRATTR     EQU 0x4FF0          ; sprite code/flips and colour, 8 pairs
LATCH       EQU 0x5000          ; write: 0 irq enable, 1 sound enable, 3 flip
IRQENABLE   EQU LATCH + 0
SOUNDENABLE EQU LATCH + 1
FLIPSCREEN  EQU LATCH + 3
SOUND       EQU 0x5040          ; the 32 nibble registers
SPRPOS      EQU 0x5060          ; sprite x, y pairs
WATCHDOG    EQU 0x50C0
IN0         EQU 0x5000          ; read
IN1         EQU 0x5040
DSW         EQU 0x5080

BOOTS       EQU 0x4C00          ; incremented at every reset, never cleared
VBLCOUNT    EQU 0x4C02          ; 16-bit count of vblank interrupts
COUNTA      EQU 0x4C04          ; 16-bit count through vector A
COUNTB      EQU 0x4C06          ; 16-bit count through vector B
INPUT0      EQU 0x4C08          ; the last value read from each port
INPUT1      EQU 0x4C09
DIPS        EQU 0x4C0A
READY       EQU 0x4C0B          ; 0x5A once set-up is done
LOOPS       EQU 0x4C0C          ; 16-bit count of main loop passes
STACKTOP    EQU 0x4FC0

VECTORS     EQU 0x0F00          ; the IM 2 table's page
VECA        EQU 0x10            ; the two vector bytes the port takes turns at
VECB        EQU 0x12

            ORG 0x0000
            DI
            JP START

            ORG VECTORS + VECA
            DW ISRA
            DW ISRB

            ORG 0x0100
START:      LD SP, STACKTOP
            XOR A
            LD (IRQENABLE), A
            LD (SOUNDENABLE), A
            LD (FLIPSCREEN), A
            LD (READY), A
            LD A, (BOOTS)
            INC A
            LD (BOOTS), A
            LD HL, 0
            LD (VBLCOUNT), HL
            LD (COUNTA), HL
            LD (COUNTB), HL
            LD (LOOPS), HL

; Every tile: code = offset & 0xFF, colour = offset >> 5 (& 0x1F).
            LD HL, VRAM
TILELOOP:   LD (WATCHDOG), A
            LD (HL), L
            LD A, L
            RLCA
            RLCA
            RLCA
            AND 0x07
            LD B, A
            LD A, H
            AND 0x03
            RLCA
            RLCA
            RLCA
            OR B
            SET 2, H            ; the same offset in colour RAM
            LD (HL), A
            RES 2, H
            INC HL
            LD A, H
            CP 0x44
            JR NZ, TILELOOP

; The sprites' codes, flips and colours, then their first positions.
            LD HL, SPRITES
            LD DE, SPRATTR
            LD BC, 16
            LDIR
            XOR A
            CALL PLACESPRITES

; The sound voices, from a table of register, value pairs.
            LD HL, SOUNDINIT
SOUNDLOOP:  LD A, (HL)
            CP 0xFF
            JR Z, SOUNDDONE
            ADD A, SOUND & 0xFF
            LD E, A
            LD D, SOUND >> 8
            INC HL
            LD A, (HL)
            LD (DE), A
            INC HL
            JR SOUNDLOOP
SOUNDDONE:  LD A, 1
            LD (SOUNDENABLE), A

; IM 2 through the table at VECTORS, vector A first.
            LD A, VECTORS >> 8
            LD I, A
            IM 2
            LD A, VECA
            OUT (0), A
            LD A, 1
            LD (IRQENABLE), A
            LD A, 0x5A
            LD (READY), A
            EI

MAIN:       LD (WATCHDOG), A
            LD A, (IN0)
            LD (INPUT0), A
            LD B, A
            LD A, (IN1)
            LD (INPUT1), A
            LD C, A
            LD A, (DSW)
            LD (DIPS), A

            BIT 5, B            ; coin 1 (active low): voice 2 at full volume
            LD A, 0
            JR NZ, NOCOIN
            LD A, 15
NOCOIN:     LD (SOUND + 0x1A), A

            BIT 0, B            ; P1 up: flip the screen
            LD A, 0
            JR NZ, NOFLIP
            LD A, 1
NOFLIP:     LD (FLIPSCREEN), A

            BIT 5, C            ; 1P start: hang until the watchdog bites
            JR Z, HANG

            LD HL, (LOOPS)
            INC HL
            LD (LOOPS), HL
            JP MAIN

HANG:       DI
            HALT

; Vector A's handler hands over to B and back.
ISRA:       PUSH AF
            PUSH HL
            LD A, VECB
            OUT (0), A
            LD HL, (COUNTA)
            INC HL
            LD (COUNTA), HL
            JR COMMON

ISRB:       PUSH AF
            PUSH HL
            LD A, VECA
            OUT (0), A
            LD HL, (COUNTB)
            INC HL
            LD (COUNTB), HL

COMMON:     PUSH BC
            PUSH DE
            LD HL, (VBLCOUNT)
            INC HL
            LD (VBLCOUNT), HL
            LD A, L
            CALL PLACESPRITES

; Voice 1's frequency bits 8-15 follow the interrupt count.
            LD A, (VBLCOUNT)
            LD (SOUND + 0x12), A
            RRCA
            RRCA
            RRCA
            RRCA
            LD (SOUND + 0x13), A

            POP DE
            POP BC
            POP HL
            POP AF
            EI
            RETI

; Sprite n at x = XBASE[n] + A, y = YBASE[n] - A.
PLACESPRITES:
            LD C, A
            LD HL, SPRITEBASE
            LD DE, SPRPOS
            LD B, 8
PLACENEXT:  LD A, (HL)
            ADD A, C
            LD (DE), A
            INC HL
            INC DE
            LD A, (HL)
            SUB C
            LD (DE), A
            INC HL
            INC DE
            DJNZ PLACENEXT
            RET

; Code << 2 | flips (sprite n has flip bits n & 3), then colour.
SPRITES:    DB 1 * 4 + 0, 1
            DB 2 * 4 + 1, 2
            DB 3 * 4 + 2, 3
            DB 4 * 4 + 3, 4
            DB 5 * 4 + 0, 5
            DB 6 * 4 + 1, 6
            DB 7 * 4 + 2, 7
            DB 8 * 4 + 3, 8

SPRITEBASE: DB 0x40, 0x30
            DB 0x58, 0x48
            DB 0x70, 0x60
            DB 0x88, 0x78
            DB 0xA0, 0x90
            DB 0xB8, 0xA8
            DB 0xD0, 0xC0
            DB 0xE8, 0xD8

; Register offset, value. Voice 1: waveform 1, volume 15, frequency 0x00800
; to start (the vblank handler then sets bits 8-15). Voice 2: waveform 2,
; frequency 0x01000, silent until coin 1. Voice 3: waveform 3, volume 8,
; frequency 0x012C0 (about 440 Hz at 96 kHz).
SOUNDINIT:  DB 0x05, 1
            DB 0x10, 0
            DB 0x11, 0
            DB 0x12, 8
            DB 0x13, 0
            DB 0x14, 0
            DB 0x15, 15
            DB 0x0A, 2
            DB 0x16, 0
            DB 0x17, 0
            DB 0x18, 1
            DB 0x19, 0
            DB 0x1A, 0
            DB 0x0F, 3
            DB 0x1B, 0x0C
            DB 0x1C, 0x02
            DB 0x1D, 0x01
            DB 0x1E, 0
            DB 0x1F, 8
            DB 0xFF
