; SPDX-License-Identifier: GPL-3.0-or-later
; TVCnet from the TVC side (PROTOKOLL.md), for sjasmplus: TVCnet in the right tape socket seen from the back (CH13, 05h b6).
; tn_speed picks the line speed: 0 = 2400 baud / T = 250 us, 1 = 9384 baud / T = 100 us, 2 = 18064 baud / T = 50 us.
; Interrupts must be off while tn_cmd runs (the timing is counted in T-states at 3.125 MHz, code outside video RAM).
;   tn_cmd: A = command code, HL = data, B = its length (0-255)
;           out: A = status, CY = no good reply after 8 tries; the reply in tn_reply (LEN, CTRL, data, CHK)

TN_PORT05 equ 0B12h             ; the ROM's copy of port 05h

tn_cmd:
        ld (tn_code),a
        ld (tn_data),hl
        ld a,b
        ld (tn_len),a
        call tn_setup
        ld a,8
        ld (tn_tries),a
.again: ld a,(tn_bit)
        ld c,a
        ld a,(tn_code)
        or c
        ld (tn_ctrl),a
        call tn_send
        call tn_recv
        ld a,(tn_timeout)
        or a
        jr nz,.retry
        ld hl,tn_ctrl
        ld a,(tn_reply+1)
        xor (hl)
        and 80h
        jr nz,.retry            ; the answer to another request
        ld a,(tn_bit)
        xor 80h
        ld (tn_bit),a
        ld a,(tn_reply+1)
        and 7Fh
        ret                     ; and clears CY
.retry: ld hl,tn_tries
        dec (hl)
        jr z,.fail
        call tn_quiet           ; the rest of a reply goes by, TVCnet sees the next request as new
        jr .again               ; same bit: TVCnet repeats its reply
.fail:  scf
        ret

; Waits until the tape input has had no edge for 10 ms, or 4000 edges went by
tn_quiet:
        ld c,20h
        ld de,4000
.new:   in a,(59h)
        and c
        ld b,a
        ld hl,601               ; 52 T a poll
.l:     in a,(59h)
        and c
        cp b
        jr nz,.edge
        dec hl
        ld a,h
        or l
        jr nz,.l
        ret
.edge:  dec de
        ld a,d
        or e
        jr nz,.new
        ret

; Writes tn_speed's timing into the code: the bit delay and the receiver's poll counts
tn_setup:
        ld a,(tn_speed)
        cp 3
        jr c,.ok
        xor a
.ok:    ld c,a
        ld b,0
        ld hl,tn_bitn
        add hl,bc
        ld a,(hl)
        ld (tn_byte.delay+1),a
        ld hl,tn_win1
        add hl,bc
        ld e,(hl)
        ld hl,tn_win2
        add hl,bc
        ld d,(hl)
        ld hl,tn_sites1
        ld b,(tn_sites2-tn_sites1)/2
        call .put
        ld e,d
        ld b,(tn_sites_end-tn_sites2)/2
.put:   ld a,(hl)
        inc hl
        push hl
        ld h,(hl)
        ld l,a
        ld (hl),e
        pop hl
        inc hl
        djnz .put
        ret

; The request in tn_ctrl, tn_len, tn_data
tn_send:
        ld a,(tn_len)
        ld b,a
        ld c,a
        ld a,(tn_ctrl)
        add a,c
        ld c,a                  ; checksum: LEN + CTRL + data
        ld hl,(tn_data)
        ld a,b
        or a
        jr z,.sum
.s:     ld a,(hl)
        add a,c
        ld c,a
        inc hl
        djnz .s
.sum:   ld a,c
        ld (tn_chk),a
        ld a,(tn_speed)
        or a
        jr z,.sync
        ld a,0A5h               ; TVCnet switches its UART on this one and loses it
        call tn_byte
        ld b,4
.gap:   call tn_byte.delay
        djnz .gap
.sync:  ld a,0A5h
        call tn_byte
        ld a,(tn_len)
        call tn_byte
        ld a,(tn_ctrl)
        call tn_byte
        ld a,(tn_len)
        or a
        jr z,.chk
        ld b,a
        ld hl,(tn_data)
.d:     ld a,(hl)
        inc hl
        push bc
        push hl
        call tn_byte
        pop hl
        pop bc
        djnz .d
.chk:   ld a,(tn_chk)
        jp tn_byte

; One 8N1 character on the motor line: a set bit pulls it low, so a start bit is 1 and a stop bit 0.
; A data bit takes 77 + 16 * (the delay's count) T.
tn_byte:
        ld c,a
        ld a,(TN_PORT05)
        and 3Fh
        ld d,a                  ; line high
        or 40h
        ld e,a                  ; line low
        ld a,e
        out (05h),a             ; start bit
        call .delay
        ld b,8
.bit:   rr c
        ld a,d
        jr c,.one
        ld a,e
.one:   out (05h),a
        call .delay
        djnz .bit
        ld a,d
        out (05h),a             ; stop bit
.delay: ld h,77                 ; set by tn_setup
.l:     dec h
        jr nz,.l
        ret

; A reply frame from 59h b5 to tn_reply (LEN, CTRL, data, CHK); tn_timeout: 0 good, 1 none, 2 lost edge, 3 checksum.
; Every half-period is a bit, T = 1, 2T = 0. A poll takes 35 T; window 1 (short) is the first tn_win1 polls after a
; 77 T path from the edge, window 2 (long) the next tn_win2 polls; no edge in either ends the frame.
; A lost edge before the FFh 6Ah mark starts over (the input settles during the preamble), at most 256 times.
tn_recv:
        xor a
        ld (tn_timeout),a
        ld (tn_hunts),a
        ld hl,tn_reply
        ld c,20h
.hunt:  in a,(59h)
        and c
        ld b,a
        ld de,0
.w0:    in a,(59h)
        and c
        cp b
        jr nz,.first
        dec de
        ld a,d
        or e
        jr nz,.w0
        ld a,1
        ld (tn_timeout),a
        ret
.first: ld de,0                 ; the sync shift register
.win:   ld b,0
        or a
        jp z,tn_sync.w0
        jp tn_sync.w1

; One level's polls for the edge that `edge` (nz: rising, z: falling) tells: window 1 jumps to `short`, window 2 to
; `long` (CY = 0 from AND); then the line was quiet too long
        MACRO TN_POLL win1, win2, poll2, short, long, edge
win1:   in a,(59h)
        and c
        jr edge,short
        djnz win1
win2:   ld b,0
poll2:  in a,(59h)
        and c
        jr edge,long
        djnz poll2
        ENDM

; The preamble's ones, then FFh 6Ah (newest bits in D, the byte before in E)
        MODULE tn_sync
        TN_POLL w0, n0, x0, s0, l0, nz
        jp @tn_rehunt
s0:     scf
l0:     rr d
        rr e
j0:     ld b,0
        ld a,d
        cp 6Ah
        jp nz,w1
        ld a,e
        inc a
        jp nz,w1
        ld de,8002h             ; D: an empty byte with its end mark, E: LEN and CTRL
        dec b                   ; this path is a poll longer
        jp @tn_hdr.w1
        TN_POLL w1, n1, x1, s1, l1, z
        jp @tn_rehunt
s1:     scf
l1:     rr d
        rr e
j1:     ld b,0
        ld a,d
        cp 6Ah
        jp nz,w0
        ld a,e
        inc a
        jp nz,w0
        ld de,8002h
        dec b
        jp @tn_hdr.w0
        ENDMODULE

; Bytes into (HL): the end mark in D falls into CY after eight bits; E counts the bytes left, then on to next0/next1
        MACRO TN_BYTES next0, next1
        TN_POLL w0, n0, x0, s0, l0, nz
        jp @tn_rend
s0:     scf
l0:     rr d
        ld (hl),d
j0:     ld b,0
        jr c,b0
        ld a,0                  ; makes the path 77 T
        jp w1
b0:     inc hl
        ld d,80h
        dec b                   ; this path is a poll longer
        dec e
        jp nz,w1
        jp next1
        TN_POLL w1, n1, x1, s1, l1, z
        jp @tn_rend
s1:     scf
l1:     rr d
        ld (hl),d
j1:     ld b,0
        jr c,b1
        ld a,0
        jp w0
b1:     inc hl
        ld d,80h
        dec b
        dec e
        jp nz,w0
        jp next0
        ENDM

        MODULE tn_hdr
        TN_BYTES @tn_body.w0, @tn_body.w1
        ENDMODULE
        MODULE tn_body
        TN_BYTES @tn_rend, @tn_rend   ; 256 bytes: data and CHK of the longest frame
        ENDMODULE

tn_rehunt:
        ld hl,tn_hunts
        dec (hl)
        jr z,tn_rlost
        ld hl,tn_reply
        jp tn_recv.hunt

tn_rlost:
        ld a,2
        ld (tn_timeout),a
        ret

; The line went quiet, or the longest frame is in: HL is past the last whole byte
tn_rend:
        ld de,tn_reply
        or a
        sbc hl,de
        ld a,(tn_reply)
        ld e,a
        ld d,0
        inc de
        inc de
        inc de
        or a
        sbc hl,de
        jr nz,tn_rlost          ; not LEN + 3 bytes
        ld hl,tn_reply
        ld a,(hl)
        ld b,a
        inc hl
        add a,(hl)              ; LEN + CTRL
        inc hl
        inc b
        dec b
        jr z,.chk
.sum:   add a,(hl)
        inc hl
        djnz .sum
.chk:   cp (hl)
        ret z
        ld a,3
        ld (tn_timeout),a
        ret

; Per speed: tn_byte's delay count, the receiver's window 1 and window 2 polls
tn_bitn:    db 77, 16, 6
tn_win1:    db 32, 12, 5
tn_win2:    db 45, 18, 9
tn_sites1:  dw tn_recv.win+1, tn_sync.j0+1, tn_sync.j1+1, tn_hdr.j0+1, tn_hdr.j1+1, tn_body.j0+1, tn_body.j1+1
tn_sites2:  dw tn_sync.n0+1, tn_sync.n1+1, tn_hdr.n0+1, tn_hdr.n1+1, tn_body.n0+1, tn_body.n1+1
tn_sites_end:

tn_hunts:   db 0                ; tn_recv's new starts left
tn_speed:   db 0                ; 0, 1 or 2
tn_tries:   db 0                ; after tn_cmd: 8 - the requests sent again (BASIC reads it at tn_speed + 1)
tn_bit:     db 0                ; the alternating bit of the next request
tn_code:    db 0
tn_ctrl:    db 0
tn_len:     db 0
tn_chk:     db 0
tn_data:    dw 0
tn_timeout: db 0
tn_reply:   ds 260
