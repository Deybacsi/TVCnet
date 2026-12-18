# Beépített TVC programok

A firmware-be fordított CAS fájlok (`programs.cpp`, `platformio.ini` `board_build.embed_files`).

| Fájl | Honnan | Mire |
|---|---|---|
| `BOOT.CAS` | `tvc/boot.asm` (sjasmplus), `tvc/make_cas.py` | a betöltő: ezt játssza le a TVCnet magnóként a `LOAD`-ra |
| `MENU.CAS` | tvcnet-tools `menu/menu.ras` (`menu/build.sh`) | a menü: a programok listája és indítása |
| `PCNET.CAS` | tvcnet-tools `pcnet/tvc/pcnet.cas` | PCnet TVC |
| `TERM.CAS` | tvcnet-tools `examples/term.cas` | terminál a Hayes modemhez |
| `GET.CAS` | tvcnet-tools `examples/get.cas` | URL vagy könyvjelző letöltése és kiírása |
| `BENCH.CAS` | `tvc/basic/BENCH.CAS` | a vonal sebességmérése (BASIC) |

## Indulás a TVC-n

1. A TVC-n `LOAD`. A ROM bekapcsolja a motort (a jobb oldali aljzat, 05h b6), a vonal legalább 50 ms-ig él nélkül alacsony (az élmegszakítás méri, nem mintavétel, mert egy kérés adatbitjei is alacsonyak); a TVCnet ebből tudja, hogy lejátssza a `BOOT.CAS`-t a ROM szalagformátumában (`tape_player.cpp`, blokkonként 1500 periódus vezetőhang), a gyárinál kb. 1,45-ször gyorsabb jellel (`tape.hpp`: 1 = 260 µs, vezetőhang 340 µs, 0 = 390 µs, szinkron 736 µs). A ROM `LOAD`-ja ezt minden ROM verzióval olvassa (1.x és 2.x olvasója azonos); a `BOOT.CAS` így kb. 6,1 s. A menüt és a programokat már a betöltő hozza a gyors vonalon, azokat a magnó sebessége nem érinti.
2. A betöltő (1686 byte, AUTORUN) kék hátterű, fehér betűs képernyőre vált (mint a menü), lekéri a `http://127.0.0.1/bootinfo` címet (első byte: `M` a menü jön, `P` egy program; utána a címsor: `TVCnet` és a firmware verziója, sárgával; a sorvég után az, amit betölt), kiírja, majd a gyors vonalon lekéri a `http://127.0.0.1/boot` címet, folyamatjelzővel (a teljes, 32 oszlopos sor: `[` 30 szürke pont `]`, a pontok helyére sárga `#` kerül; a teljes méret a letöltött CAS fájl programfejlécéből jön, az első darabból): ez a LOAD célja, alapból a menü, a weboldal Programok fülén más program is választható. Egy programot a ROM színeivel és törölt képernyővel indít, a menüt a kék képernyőn hagyja.
3. A letöltött CAS fájlt úgy indítja el, ahogy a ROM LOAD-ja tenné (2.2: E4E8h, 2.1: E4E7h, 1.2: E951h): programfejléc a 19DFh-ra, üres program, a program a 19EFh-ra, a BASIC mutatói, RUN. A ROM rutinjainak címét a ROM-ban keresi meg a LOAD kódjának mintájával. Az ismert ROM-ok (1.2, 2.1, 2.2) mind ilyenek; ha egy ROM-ban nincs meg a minta, kiírja: „Ismeretlen ROM”.
4. A menü a letöltéshez ugyanilyen folyamatjelzőt mutat (a méret a programlistából jön), indítás előtt kiírja: „<név> indul...”. A listát a `http://127.0.0.1/programs`, a programokat a `http://127.0.0.1/cas/NÉV.CAS` címről kéri. Ezeket a firmware helyben szolgálja ki (`esp_network.cpp`), WiFi nélkül is.

A `/programs` válasza soronként: `TVCnet;<firmware verzió>;<WiFi neve>;<jelerősség, dBm>;<idő>`, utána programonként `<fájl>;<méret>;<név>;<leírás>` (a menü a nevet 25, a leírást 30 karakterig mutatja). WiFi nélkül a név és a jelerősség üres; az idő (`ÉÉÉÉ-HH-NN ÓÓ:PP:MM`) üres, amíg nem jött meg az internetről (NTP). A szöveg a TVC karakterkódjaival megy, ékezetesen (Á 80h ... Ű 88h, á 90h ... ű 98h); ami a TVC-n nincs meg, `?` lesz. A `/bootinfo` ugyanígy.

Amelyik program nem fér el a menü mellett a memóriában (16 KB felett), azt a ROM `LOAD`-ja tölti be: a menü lekéri a `http://127.0.0.1/tape/NÉV.CAS` címet (a válasz `OK`, vagy 404), erre a TVCnet a következő `LOAD`-ra ezt a programot játssza le a `BOOT.CAS` helyett, AUTORUN-nal, ha az 10 másodpercen belül megjön; a menü pedig egy `10 LOAD` BASIC programként indítja el a `LOAD`-ot. Ez kb. 362 byte/s (20 KB 56 s, 40 KB 109 s), és a program a menü helyére is tölthet, így csak a gép szabad memóriája a határ. Ha a motor lejátszás közben 100 ms-ra kikapcsol (ESC), a TVCnet leállítja a lejátszást, és legfeljebb 3 s múlva újra válaszol.

A menü az órát maga lépteti a TVC képkocka-megszakításából (20,096 ms), és csak indulásnál, éjfélkor és az R billentyűre kéri le újra.

A beépített programok után a TVCnet flash fájltárolójának `.CAS` fájljai jönnek (legfeljebb 8, a menü 12 programot mutat): a név a fájlnév `.CAS` nélkül, a leírás „Saját program (flash)”. A `/cas/NÉV.CAS` ezeket is kiszolgálja (legfeljebb 48 KB-ig). A menüben csak az első 9 sornak van száma, a többit a nyilakkal lehet kiválasztani. A tárolóba a PC tölt fel (`pcnet --drive flash put`, vagy a weboldal API-ja), vagy egy TVC program a `FWRITE` paranccsal ([PROTOKOLL.md](../../PROTOKOLL.md#fájltároló-flist-fread-fwrite-fdel)).

## Korlátok

- A betöltő a programot a 2200h és a 7F00h közé tölti le: a weboldalon választott LOAD cél így legfeljebb kb. 23,5 KB lehet. A menü a gyors vonalon a saját vége és a 8000h közé tölt: a 16 213 byte-nál nagyobb CAS fájl már a ROM `LOAD`-jával jön (a `PCNET.CAS` 16 176 byte, 37 byte-tal a határ alatt). Ez a 32k-s gépen is így megy.
- A freeTVC-ben kipróbálva a 32k-1.2, 64k-1.2, 64k+-2.1 és 64k+-2.2 géppel. Az orosz 64k+ ROM-mal (MAME `tvc64pru`) nem, mert a képe nincs meg; ha abban a LOAD ugyanígy néz ki, azzal is megy.
- NanoSD kártyával a `LOAD` a kártyára megy; előtte `POKE 2821,5:POKE 2829,5`.
