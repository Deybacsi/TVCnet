; SPDX-License-Identifier: GPL-3.0-or-later
; TVCnet bootstrap loader (sjasmplus): the ROM's LOAD gets this from the TVCnet's tape playback; it GETs
; http://127.0.0.1/boot (the LOAD target's CAS file, the menu by default) on the fast line and starts it the way
; the ROM's LOAD would (esp32s3/programs/README.md). make_cas.py turns boot.bin into BOOT.CAS (AUTORUN).
; -DTEST: the freeTVC test's local server on port 8085.

        DEVICE NOSLOT64K
        org 19EFh

; The BASIC line 10 PRINT USR(6659): the ROM's LOAD runs it (AUTORUN), the code starts at 1A03h
        db 0Fh, 0Ah, 00h, 0DDh, " USR", 96h, "6659", 95h, 0FFh
        db 0, 0, 0, 0, 0

BUF     equ 2200h               ; the CAS file goes here; this code and tn_reply end below it
LIMIT   equ 7F00h - TR_LEN      ; the file, then the copier, must end below 7F00h (video RAM may be paged above 8000h)
HDR     equ 19DFh               ; the ROM's program header (19E3h: AUTORUN)
BAR     equ 30                  ; the progress bar: [ 30 dots ] fill the 32-column line; # signs replace the dots
BAR_ROW equ 5                   ; its row (ED CPOS counts from 1)

start:
        ld a,(0B4Fh)            ; BORDER
        ld (old_border),a
        ld hl,(0B4Dh)           ; INK, PAPER
        ld (old_colors),hl
        call blue_screen
        call find_load
        jp nz,err_rom
        ld a,2                  ; the fastest speed; the slowest if that gets no reply
        ld (tn_speed),a
        ld a,01h                ; PING
        ld b,0
        call cmd
        jr nc,.get
        xor a
        ld (tn_speed),a
        ld a,01h
        ld b,0
        call cmd
        jp c,err_line
.get:   ld hl,url_info          ; the screen's text: the title line, then what comes
        ld b,url_info_end-url_info
        call get
        jp c,err_line
        jp nz,err_get
        ld a,2                  ; the title in yellow
        ld (0B4Dh),a
.info:  call next
        jp c,err_line
        cp 03h
        jr z,.show
        cp 04h
        jp nz,err_get
.show:  push af
        call show_info
        pop af
        cp 04h
        jr nz,.info
        call bar_frame
        ld hl,url               ; the LOAD target's CAS file
        ld b,url_end-url
        call get
        jp c,err_line
        jp nz,err_get
        ld de,BUF
.next:  push de
        call next
        pop de
        jp c,err_line
.data:  cp 03h
        jr z,.copy
        cp 04h
        jp nz,err_get
.copy:  push af
        ld a,(tn_reply)
        ld c,a
        ld b,0
        ld hl,LIMIT
        or a
        sbc hl,de
        sbc hl,bc
        jp c,err_big
        ld hl,tn_reply+2
        ld a,c
        or a
        jr z,.dot
        ldir
.dot:   push de
        ld hl,(bar_per)         ; after the first piece: the file's size from its program header, + 144
        ld a,h
        or l
        jr nz,.per
        ld bc,(BUF+130)
        ld hl,144
        add hl,bc
        ld b,h
        ld c,l
        ld de,BAR
        call div16
        inc bc
        ld (bar_per),bc         ; one # per this many bytes
.per:   pop de
        push de
        ld h,d                  ; the bytes so far / bar_per: the # signs due
        ld l,e
        ld bc,BUF
        or a
        sbc hl,bc
        ld b,h
        ld c,l
        ld de,(bar_per)
        call div16
        ld a,c
        ld (bar_due),a
.bar:   ld a,(bar_shown)
        ld hl,bar_due
        cp (hl)
        jr nc,.bar_end
        inc a
        ld (bar_shown),a
        inc a                   ; the # over the dot in column 2 + the ones before
        ld b,a
        ld c,BAR_ROW
        call cpos
        ld c,'#'
        rst 30h
        db 21h
        jr .bar
.bar_end:
        pop de
        pop af
        cp 04h
        jr nz,.next

; A CAS program file: 128-byte CAS header (11h), the program header (00h, 01h, length), the program
        push de                 ; the end of the file: the copier goes there
        ld hl,BUF+144
        ex de,hl
        or a
        sbc hl,de
        jp c,err_file           ; shorter than the headers
        ld bc,(BUF+130)         ; the program's length
        or a
        sbc hl,bc
        jp c,err_file
        ld a,(BUF)
        cp 11h
        jp nz,err_file
        ld hl,(BUF+128)
        ld de,0100h
        or a
        sbc hl,de
        jp nz,err_file
        ld hl,BUF+128           ; the program header where the ROM's LOAD puts it
        ld de,HDR
        ld bc,16
        ldir
        ld a,0FFh               ; AUTORUN: the program picked on the web page always starts
        ld (HDR+4),a
        pop de                  ; IX stays untouched: BASIC keeps its system variables' base (1700h) there
        push de
        ld hl,tramp
        ld bc,TR_LEN
        ldir
        pop hl
        push hl                 ; the copier's address, for the RET below
        ld de,tr_len-tramp
        add hl,de
        ld de,(BUF+130)
        ld (hl),e
        inc hl
        ld (hl),d
        call restore_vars       ; BORDER, INK, PAPER as before LOAD: the menu saves these as its originals
        ld a,(info_flag)        ; the menu sets its own palette and screen; a program gets the ROM's, cleared
        cp 'M'
        ret z
        call restore_colors
        rst 30h                 ; CLS
        db 05h
        ret

; Copies the program to the start of the BASIC program and starts it, as the ROM's LOAD does after reading:
; empty the program (HL = its start), the program in its place, the BASIC pointers, then RUN (or the command
; loop without AUTORUN). find_load writes the ROM's addresses in.
tramp:
tr_sp   equ $+1
        ld sp,0                 ; the command loop's stack
tr_empty equ $+1
        call 0
        push hl                 ; the program's start, kept as LOAD keeps it
        ex de,hl
        ld hl,BUF+144
tr_len  equ $+1
        ld bc,0
        ldir
tr_ptrs equ $+1
        call 0
        pop hl
        ld a,(HDR+4)
        or a
tr_prompt equ $+1
        jp z,0
tr_run  equ $+1
        jp 0
TR_LEN  equ $-tramp

; Finds the end of the ROM's LOAD by its code, the same in every known ROM (1.2: E951h, 2.1: E4E7h,
; 2.2: E4E8h): CALL empty / PUSH HL / LD DE,(19E1h) ... RST 10h / CALL pointers / CALL close / POP HL /
; LD A,(19E3h) / OR A / JP Z,command loop / JP run. The addresses go into the copier; Z if found.
find_load:
        ld hl,0C000h            ; the system ROM in page 3
.tail:  ld de,pat_tail
        call match
        jr z,.found
        inc hl
        ld a,h
        cp 0FFh
        jr c,.tail
        or a                    ; NZ: not found
        ret
.found: push hl
        ld de,2
        add hl,de
        ld de,tr_ptrs
        call put_word
        pop hl
        push hl
        ld de,13
        add hl,de
        ld de,tr_prompt
        call put_word
        pop hl
        push hl
        ld de,16
        add hl,de
        ld de,tr_run
        call put_word
        pop hl
        ld de,64                ; the start of LOAD is at most 64 bytes before
        or a
        sbc hl,de
        ld b,64
.head:  ld de,pat_head
        push bc
        call match
        pop bc
        jr z,.head_ok
        inc hl
        djnz .head
        inc b                   ; NZ: not found
        ret
.head_ok:
        inc hl
        ld de,tr_empty
        call put_word
        ld hl,(tr_prompt)       ; the command loop's own LD SP,nn, if it starts with one
        ld a,(hl)
        cp 31h
        jr nz,.no_sp
        inc hl
        ld de,tr_sp
        call put_word
        xor a
        ret
.no_sp: ld (tr_sp),sp           ; the stack stays where it is
        xor a
        ret

; Z if the bytes at HL match the pattern at DE (length, then bytes; FFh matches any byte); HL is kept
match:  push hl
        ld a,(de)
        ld b,a
        inc de
.byte:  ld a,(de)
        cp 0FFh
        jr z,.any
        cp (hl)
        jr nz,.out
.any:   inc de
        inc hl
        djnz .byte
        xor a
.out:   pop hl
        ret

pat_tail:
        db 16, 0D7h, 0CDh, 0FFh, 0FFh, 0CDh, 0FFh, 0FFh, 0E1h, 3Ah, 0E3h, 19h, 0B7h, 0CAh, 0FFh, 0FFh, 0C3h
pat_head:
        db 8, 0CDh, 0FFh, 0FFh, 0E5h, 0EDh, 5Bh, 0E1h, 19h

; The word at HL to DE; HL moves past it
put_word:
        ld a,(hl)
        ld (de),a
        inc hl
        inc de
        ld a,(hl)
        ld (de),a
        inc hl
        ret

; tn_cmd with interrupts off; A, HL, B as tn_cmd
cmd:    di
        call tn_cmd
        ei
        ret

; GET of the URL at HL, B long: CY no reply, NZ an error status
get:    ld a,10h
        call cmd
        ret c
        or a
        ret

; The progress bar's frame in row BAR_ROW: white [ ], grey dots; then INK yellow for the # signs
bar_frame:
        ld b,1
        ld c,BAR_ROW
        call cpos
        ld a,1
        ld (0B4Dh),a
        ld c,'['
        rst 30h
        db 21h
        ld a,3
        ld (0B4Dh),a
        ld b,BAR
.dot:   push bc
        ld c,'.'
        rst 30h
        db 21h
        pop bc
        djnz .dot
        ld a,1
        ld (0B4Dh),a
        ld c,']'
        rst 30h
        db 21h
        ld a,2
        ld (0B4Dh),a
        ret

; The cursor to column B, row C (ED CPOS, both from 1)
cpos:   rst 30h
        db 23h
        ret

; BC = BC / DE, HL = the remainder (restoring division; the quotient bits come inverted, hence the CPLs)
div16:  ld hl,0
        ld a,b
        ld b,16
.loop:  rl c
        rla
        adc hl,hl
        sbc hl,de
        jr nc,.fits
        add hl,de
.fits:  djnz .loop
        rl c
        rla
        cpl
        ld b,a
        ld a,c
        cpl
        ld c,a
        ret

; NEXT until it is not BUSY (about 20 ms between): A = status, CY no reply; the data is in tn_reply
next:   ld a,11h                ; as much as fits
        ld b,0
        call cmd
        ret c
        cp 02h
        ret nz
        ld bc,2600
.wait:  dec bc
        ld a,b
        or c
        jr nz,.wait
        jr next

; The /bootinfo text in tn_reply: its first byte is M or P (info_flag), a line feed starts the white part
show_info:
        ld hl,tn_reply+2
        ld a,(tn_reply)
        or a
        ret z
        ld b,a
.char:  ld c,(hl)
        inc hl
        push bc
        push hl
        call info_char
        pop hl
        pop bc
        djnz .char
        ret
info_char:
        ld a,(info_flag)
        or a
        jr nz,.text
        ld a,c
        ld (info_flag),a
        ret
.text:  ld a,c
        cp 0Ah
        jr nz,.out
        ld a,1
        ld (0B4Dh),a
        ld hl,txt_crlf2
        jp print
.out:   rst 30h                 ; ED CHOUT, C = the character
        db 21h
        ret

; The menu's look, the TVCnet case: blue background (palette 0), white (1), yellow (2), grey (3); CLS
blue_screen:
        ld hl,pal_blue
        call set_palette
        ld a,(old_border)       ; the border is on the odd bits; NanoSD uses bit 0
        and 1
        or 82h
        ld (0B4Fh),a
        ld hl,0001h             ; INK 1, PAPER 0
        ld (0B4Dh),hl
        rst 30h                 ; CLS
        db 05h
        ret

; The ROM's palette (colour or black and white by port 59h b6, as its GRAPHICS does), border, INK, PAPER
restore_colors:
        in a,(59h)
        bit 6,a
        ld hl,pal_colour
        jr nz,.set
        ld hl,pal_bw
.set:   call set_palette
restore_vars:
        ld a,(old_border)
        ld (0B4Fh),a
        ld hl,(old_colors)
        ld (0B4Dh),hl
        ret

; Ports 60h-63h from the four bytes at HL
set_palette:
        ld c,60h
        ld b,4
.p:     ld a,(hl)
        out (c),a
        inc hl
        inc c
        djnz .p
        ret

pal_blue:   db 41h, 55h, 54h, 15h
pal_colour: db 00h, 50h, 44h, 41h
pal_bw:     db 00h, 55h, 50h, 44h
old_border: db 0
old_colors: dw 0
info_flag:  db 0
bar_per:    dw 0
bar_due:    db 0
bar_shown:  db 0

; Prints a zero-ended text through the editor (ED CHOUT)
print:  ld a,(hl)
        or a
        ret z
        ld c,a
        rst 30h
        db 21h
        inc hl
        jr print

err_rom:  ld hl,txt_rom
        jr fail
err_line: ld hl,txt_line
        jr fail
err_get:  ld hl,txt_get
        jr fail
err_big:  pop af
          ld hl,txt_big
        jr fail
err_file: pop de
          ld hl,txt_file
fail:   call print
        call restore_colors     ; the message stays, in the ROM's colours
        ret                     ; back to BASIC

        IFDEF TEST
url:    db "http://127.0.0.1:8085/boot"
url_end:
url_info: db "http://127.0.0.1:8085/bootinfo"
url_info_end:
        ELSE
url:    db "http://127.0.0.1/boot"
url_end:
url_info: db "http://127.0.0.1/bootinfo"
url_info_end:
        ENDIF

txt_crlf2: db 0Dh, 0Ah, 0Dh, 0Ah, 0
txt_rom:   db 0Dh, 0Ah, "Ismeretlen ROM", 0Dh, 0Ah, 0
txt_line:  db 0Dh, 0Ah, "A TVCnet nem valaszol", 0Dh, 0Ah, 0
txt_get:   db 0Dh, 0Ah, "Letoltesi hiba", 0Dh, 0Ah, 0
txt_big:   db 0Dh, 0Ah, "Nem fer el", 0Dh, 0Ah, 0
txt_file:  db 0Dh, 0Ah, "Nem programfajl", 0Dh, 0Ah, 0

        include "tvcnet.inc"    ; ends with tn_reply: ds 260, which is not saved
code_end equ tn_reply
        ASSERT tn_reply + 260 <= BUF
        SAVEBIN "boot.bin", 19EFh, code_end-19EFh
