# SPDX-License-Identifier: GPL-3.0-or-later
# A program loaded at 19EFh as a CAS file with AUTORUN: make_cas.py IN.bin OUT.CAS
import sys

program = open(sys.argv[1], "rb").read()
size = 128 + 16 + len(program)
cas = bytearray(128)
cas[0] = 0x11                     # a program file (not buffered)
cas[2] = size // 128 & 0xFF
cas[3] = size // 128 >> 8
cas[4] = size % 128
header = bytearray(16)
header[1] = 0x01                  # program
header[2] = len(program) & 0xFF
header[3] = len(program) >> 8
header[4] = 0xFF                  # AUTORUN
open(sys.argv[2], "wb").write(bytes(cas + header + program))
print(f"{sys.argv[2]}: {len(program)} bytes")
