; SPDX-License-Identifier: GPL-3.0-or-later
; TVCnet measurements for BENCH (PROTOKOLL.md "Mérés"): Z=USR(M) a request as in helper.asm, Z=USR(K) CALIB, Z=USR(V) WAVE.
        DEVICE ZXSPECTRUM48
        org 1A00h
NSAMP   equ 4096                ; tape input samples per WAVE, one INI (16 T) each
MAXRUNS equ 1000                ; run lengths sent to TVCnet at most
PART    equ 250                 ; run lengths per RUNS request

start:  di
        call request
        ei
        ret

; The request at RQ (command, length, data); HL = its status, or FFFFh without a good reply
request:
        ld a,(RQ+1)
        ld b,a
        ld hl,RQ+2
        ld a,(RQ)
        call tn_cmd
        ld h,0
        ld l,a
        ret nc
        ld hl,0FFFFh
        ret

; CALIB from RQ, then motor line edges: every 13 * (PARAM+1) + 49 T if PARAM is 0, else (PARAM+2) bytes of 55h
calib:  di
        call request
        ld a,h
        or l
        jr nz,.end
        ld bc,2404              ; 20 ms: TVCnet starts timing
        call bn_wait
        ld a,(PARAM)
        or a
        jr nz,.bytes
        ld hl,(RQ+2)
        ld a,(TN_PORT05)
        and 3Fh
        ld d,a
        ld a,(PARAM+1)
        ld e,a
.loop:  ld a,d                  ; 13 * E + 49 T per edge
        xor 40h
        ld d,a
        out (05h),a
        ld b,e
.delay: djnz .delay
        dec hl
        ld a,h
        or l
        jp nz,.loop
        ld a,d
        and 0BFh
        out (05h),a
        jr .ok
.bytes: ld bc,(PARAM+2)
.byte:  push bc
        ld a,55h
        call tn_byte
        pop bc
        dec bc
        ld a,b
        or c
        jr nz,.byte
.ok:    ld hl,0
.end:   ei
        ret

; WAVE from RQ, 10 ms from its first edge (the input settles), sample 59h, run lengths to TVCnet (RUNS); HL = 0, 1 (no
; wave) or as in request
wave:   di
        call bn_gen
        call request
        ld a,h
        or l
        jr nz,.end
        ld bc,601               ; 5 ms: the reply's last edges
        call bn_wait
        in a,(59h)
        and 20h
        ld b,a
        ld hl,0
.wait:  in a,(59h)
        and 20h
        cp b
        jr nz,.seen
        dec hl
        ld a,h
        or l
        jr nz,.wait
        ld hl,1
        jr .end
.seen:  ld bc,1202              ; 10 ms
        call bn_wait
        ld hl,SAMPLES
        ld c,59h
        ld d,NSAMP/256
        call INIS
        call bn_runs
        call bn_send
.end:   ei
        ret

; 26 T per BC
bn_wait:
        dec bc
        ld a,b
        or c
        jr nz,bn_wait
        ret

; INIS: 256 INI, DEC D, JP NZ,INIS, RET
bn_gen: ld hl,INIS
        ld b,0
.ini:   ld (hl),0EDh
        inc hl
        ld (hl),0A2h
        inc hl
        djnz .ini
        ld (hl),15h
        inc hl
        ld (hl),0C2h
        inc hl
        ld (hl),low INIS
        inc hl
        ld (hl),high INIS
        inc hl
        ld (hl),0C9h
        ret

; The samples' b5 as run lengths (at most 255), in place from SAMPLES; the last, unfinished run is left out
bn_runs:
        ld hl,SAMPLES
        ld de,SAMPLES
        ld a,(hl)
        and 20h
        ld (bn_first),a
        ld c,a
        ld b,0
.next:  ld a,(hl)
        inc hl
        and 20h
        cp c
        jr nz,.edge
        inc b
        jr nz,.on
        dec b
        jr .on
.edge:  ld c,a
        ld a,b
        ld (de),a
        inc de
        ld b,1
.on:    ld a,h
        cp high (SAMPLES + NSAMP)
        jr nz,.next
        ex de,hl
        ld de,SAMPLES
        or a
        sbc hl,de
        ld de,MAXRUNS
        or a
        sbc hl,de
        jr c,.fits
        ld hl,0
.fits:  add hl,de
        ld (bn_count),hl
        ret

; RUNS requests: offset, the level of run 0, up to PART run lengths; the header overwrites ones already sent
bn_send:
        ld hl,0
        ld (bn_off),hl
.part:  ld hl,(bn_count)
        ld de,(bn_off)
        or a
        sbc hl,de
        ld a,h
        or l
        ret z
        ld a,h
        or a
        jr nz,.full
        ld a,l
        cp PART
        jr c,.size
.full:  ld a,PART
.size:  ld (bn_part),a
        ld hl,SAMPLES-3
        add hl,de
        ld (hl),e
        inc hl
        ld (hl),d
        inc hl
        ld a,(bn_first)
        ld (hl),a
        dec hl
        dec hl
        ld a,(bn_part)
        add a,3
        ld b,a
        ld a,72h
        call tn_cmd
        jr c,.fail
        or a
        jr nz,.fail
        ld hl,(bn_off)
        ld a,(bn_part)
        ld e,a
        ld d,0
        add hl,de
        ld (bn_off),hl
        jr .part
.fail:  ld h,0
        ld l,a
        ret nc
        ld hl,0FFFFh
        ret

        include "../tvcnet.inc"
RQ      equ tn_reply+260        ; command, length, data
PARAM   equ RQ+257
bn_first equ PARAM+4
bn_part equ bn_first+1
bn_off  equ bn_part+1
bn_count equ bn_off+2
INIS    equ bn_count+2          ; 517 bytes
SAMPLES equ (INIS + 517 + 3 + 255) & 0FF00h
TOP     equ SAMPLES + NSAMP
        SAVEBIN "bench.bin", start, tn_reply - start
