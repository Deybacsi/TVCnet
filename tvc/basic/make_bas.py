# SPDX-License-Identifier: GPL-3.0-or-later
# Builds the BASIC listings: src/NAME.bas + the shared subroutines + its helper as DATA lines -> NAME.bas.
# Usage: python3 make_bas.py SJASMPLUS
import pathlib
import subprocess
import sys
import tempfile

here = pathlib.Path(__file__).resolve().parent

# helper source: LOMEM (None: its TOP rounded up to 256), BASIC variables set to its symbols
HELPERS = {
    "helper.asm": (8192, {}),
    "bench.asm": (None, {"K": "calib", "V": "wave", "X": "PARAM"}),
}
PROGRAM_HELPER = {"bench.bas": "bench.asm"}


def build(source, work):
    stem = pathlib.Path(source).stem
    subprocess.run([sys.argv[1], "--nologo", "--msg=war", f"--sym={stem}.sym", str(here / source)], cwd=work, check=True)
    code = (pathlib.Path(work) / f"{stem}.bin").read_bytes()
    symbols = {}
    for line in (pathlib.Path(work) / f"{stem}.sym").read_text().splitlines():
        name, _, value = line.partition(": EQU ")
        if value:
            symbols[name] = int(value, 16)
    lomem, exports = HELPERS[source]
    top = symbols.get("TOP", symbols["RQ"] + 257)
    if lomem is None:
        lomem = (top + 255) & ~255
    if top > lomem:
        sys.exit(f"{source}: the helper and its buffers do not fit under LOMEM")
    start, reply, request = symbols["start"], symbols["tn_reply"], symbols["RQ"]
    extra = ":".join(f"{var}={symbols[name]}" for var, name in exports.items())
    shared = f"""1 LOMEM {lomem}
2 DIM D$*254
3 GOSUB 9000
4 POKE Y,0:REM sebesseg: 0, 1 vagy 2 (BENCH 5)
8000 REM C: parancs, D$: adat -> Z: allapot (-1: nincs valasz)
8010 L=LEN(D$):POKE Q,C:POKE Q+1,L
8020 IF L THEN FOR I=1 TO L:POKE Q+1+I,ORD(D$(I:I)):NEXT I
8030 Z=USR(M)
8040 RETURN
8100 REM A valasz kiirasa
8110 R=PEEK(W):IF R=0 THEN RETURN
8120 FOR I=0 TO R-1:B=PEEK(W+2+I)
8130 IF B=13 OR (B=10 AND P<>13) THEN PRINT
8140 IF B>31 AND B<127 THEN PRINT CHR$(B);
8150 P=B:NEXT I:RETURN
8200 REM N kiirasa szokozok nelkul
8210 N$=STR$(N):IF N$(1:1)=" " THEN N$=N$(2:LEN(N$))
8220 PRINT N$;:RETURN
8300 REM Beallitas telefonrol (WiFi nelkul)
8310 PRINT "WiFi beallitasa telefonrol:"
8320 PRINT "csatlakozz a TVCnet WiFi-re,"
8330 PRINT "majd nyisd meg: 10.0.0.1"
8340 RETURN
9000 REM A TVCnet gepi kod betoltese
9010 M={start}:Q={request}:W={reply}:Y={symbols["tn_speed"]}:S=0
{"9015 " + extra + chr(10) if extra else ""}9020 FOR I=0 TO {len(code) - 1}:READ B:POKE M+I,B:S=S+B:NEXT I
9030 IF S<>{sum(code)} THEN PRINT "Hibas DATA sor!":STOP
9040 C=1:D$="":GOSUB 8000
9050 IF Z THEN PRINT "A TVCnet nem valaszol:";Z:STOP
9060 RETURN
"""
    data = [f"{9100 + 10 * n} DATA {','.join(str(b) for b in code[i:i + 16])}"
            for n, i in enumerate(range(0, len(code), 16))]
    print(f"{source}: {len(code)} bytes at {start}, request {request}, reply {reply}, LOMEM {lomem}")
    return shared.splitlines() + data


with tempfile.TemporaryDirectory() as work:
    helpers = {source: build(source, work) for source in HELPERS}

for source in sorted((here / "src").glob("*.bas")):
    lines = {}
    # The DATA lines take a while to POKE: the program says what it is doing meanwhile
    notice = f'9005 PRINT "{source.stem.upper()}: betoltes, kis turelmet"'  # one 32-column line
    for line in source.read_text().splitlines() + helpers[PROGRAM_HELPER.get(source.name, "helper.asm")] + [notice]:
        number = int(line.split(" ", 1)[0])
        if number in lines:
            sys.exit(f"{source.name}: line {number} twice")
        lines[number] = line
    (here / source.name).write_text("".join(lines[n] + "\n" for n in sorted(lines)))
    print(f"{source.name}: {len(lines)} lines")
