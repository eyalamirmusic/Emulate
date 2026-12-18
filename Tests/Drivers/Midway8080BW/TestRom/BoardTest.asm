; A homebrew test program for the Midway 8080 black-and-white board, written
; for Emulate's tests. It draws a known pattern into video RAM, checks the
; shift register against a table, counts both interrupts, moves a block down
; the raster once a vblank, echoes the input ports into RAM, drives the sound
; ports from the inputs and feeds the watchdog, except when 1P Start asks it to
; hang so the watchdog can be seen to reset it.
;
; The tests read the work RAM variables below, so their addresses are fixed.

BOOTS       EQU 0x2000          ; incremented at every reset, never cleared
MIDCOUNT    EQU 0x2002          ; 16-bit count of RST 1 (mid-screen)
VBLCOUNT    EQU 0x2004          ; 16-bit count of RST 2 (vblank)
BLOCKADDR   EQU 0x2006          ; video RAM address of the moving block's top
SHIFTOK     EQU 0x2008          ; 1 when every shift result matched, else 0xFF
INPUT0      EQU 0x2009          ; the last value read from each input port
INPUT1      EQU 0x200A
INPUT2      EQU 0x200B
SHIFTOUT    EQU 0x2010          ; the eight results read for offsets 0 to 7
STACKTOP    EQU 0x2400

VIDEO       EQU 0x2400          ; 224 raster lines of 32 bytes
LINEBYTES   EQU 32
MARKER      EQU VIDEO + 10 * LINEBYTES + 2
BLOCKSTART  EQU VIDEO + 32 * LINEBYTES + 16
BLOCKLIMIT  EQU 0x3A            ; high byte of line 176: wrap back to line 32

SHIFTLOW    EQU 0x5A            ; written first, ends up in the low byte
SHIFTHIGH   EQU 0xC3
SHIFTVALUE  EQU SHIFTHIGH * 256 + SHIFTLOW

            ORG 0x0000
            JMP START

            ORG 0x0008          ; RST 1: the beam is at line 96
            JMP MIDSCREEN

            ORG 0x0010          ; RST 2: the beam is at line 224, vblank
            JMP VBLANK

START:      LXI SP, STACKTOP
            LDA BOOTS
            INR A
            STA BOOTS
            LXI H, 0
            SHLD MIDCOUNT
            SHLD VBLCOUNT

; Clear video RAM, feeding the watchdog as it goes.
            LXI H, VIDEO
CLEAR:      MVI M, 0
            OUT 6
            INX H
            MOV A, H
            CPI 0x40
            JNZ CLEAR

; A frame: the first and last byte of every line (raster x 0 and 255), and
; all of lines 0 and 223.
            LXI H, VIDEO
            LXI D, LINEBYTES - 1
            MVI C, 224
SIDES:      MVI M, 0x01
            DAD D
            MVI M, 0x80
            INX H
            DCR C
            JNZ SIDES

            LXI H, VIDEO
            CALL FILLLINE
            LXI H, VIDEO + 223 * LINEBYTES
            CALL FILLLINE

; An asymmetric marker: raster x 16 and 18 on line 10.
            MVI A, 0x05
            STA MARKER

; The shift register: two data writes, then the result at every offset.
            MVI A, SHIFTLOW
            OUT 4
            MVI A, SHIFTHIGH
            OUT 4
            LXI H, SHIFTOUT
            LXI D, EXPECTED
            MVI B, 0
            MVI C, 1
SHIFTLOOP:  MOV A, B
            OUT 2
            IN 3
            MOV M, A
            XCHG
            CMP M
            JZ SHIFTNEXT
            MVI C, 0xFF
SHIFTNEXT:  XCHG
            INX H
            INX D
            INR B
            MOV A, B
            CPI 8
            JNZ SHIFTLOOP
            MOV A, C
            STA SHIFTOK

            LXI H, BLOCKSTART
            SHLD BLOCKADDR

            MVI A, 0x20         ; sound amplifier on, no sounds
            OUT 3
            XRA A
            OUT 5
            EI

; The main loop: feed the watchdog, echo the inputs, and play sounds from them.
MAIN:       OUT 6
            IN 0
            STA INPUT0
            IN 2
            STA INPUT2
            IN 1
            STA INPUT1
            MOV B, A
            ANI 0x04            ; 1P Start: hang until the watchdog bites
            JNZ HANG
            MOV A, B
            ANI 0x10            ; 1P Shot: port 3 bit 1
            JZ NOSHOT
            MVI A, 0x22
            JMP SOUND3
NOSHOT:     MVI A, 0x20
SOUND3:     OUT 3
            MOV A, B
            ANI 0x20            ; 1P Left: port 5 bit 0
            JZ SOUND5
            MVI A, 0x01
SOUND5:     OUT 5
            JMP MAIN

HANG:       DI
            HLT

FILLLINE:   MVI B, LINEBYTES
FILLNEXT:   MVI M, 0xFF
            INX H
            DCR B
            JNZ FILLNEXT
            RET

MIDSCREEN:  PUSH PSW
            PUSH H
            LHLD MIDCOUNT
            INX H
            SHLD MIDCOUNT
            POP H
            POP PSW
            EI
            RET

; Erase the 8-line block, move it one line down (back to line 32 past line
; 175) and draw it again.
VBLANK:     PUSH PSW
            PUSH B
            PUSH D
            PUSH H
            LHLD VBLCOUNT
            INX H
            SHLD VBLCOUNT

            LHLD BLOCKADDR
            MVI A, 0x00
            CALL DRAWBLOCK

            LHLD BLOCKADDR
            LXI D, LINEBYTES
            DAD D
            MOV A, H
            CPI BLOCKLIMIT
            JC NOWRAP
            LXI H, BLOCKSTART
NOWRAP:     SHLD BLOCKADDR
            MVI A, 0xFF
            CALL DRAWBLOCK

            POP H
            POP D
            POP B
            POP PSW
            EI
            RET

; A into 8 lines from HL down.
DRAWBLOCK:  LXI D, LINEBYTES
            MVI B, 8
DRAWNEXT:   MOV M, A
            DAD D
            DCR B
            JNZ DRAWNEXT
            RET

; What port 3 returns for each offset: bits 15-8 at 0, down to bits 8-1 at 7.
EXPECTED:   DB (SHIFTVALUE >> 8) & 0xFF, (SHIFTVALUE >> 7) & 0xFF
            DB (SHIFTVALUE >> 6) & 0xFF, (SHIFTVALUE >> 5) & 0xFF
            DB (SHIFTVALUE >> 4) & 0xFF, (SHIFTVALUE >> 3) & 0xFF
            DB (SHIFTVALUE >> 2) & 0xFF, (SHIFTVALUE >> 1) & 0xFF
