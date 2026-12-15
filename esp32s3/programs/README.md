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

A `/programs` válasza soronként: `TVCnet;<firmware verzió>;<WiFi neve>`, utána programonként `<fájl>;<méret>;<név>;<leírás>` (ékezet nélkül; a menü a nevet 25, a leírást 29 karakterig mutatja).

## Korlátok

- A betöltő és a menü a programot a 2200h, illetve a menü vége és a 7F00h közé tölti le: a legnagyobb program így kb. 23,5 KB (betöltő), illetve kb. 18 KB (menü). Ez a 32k-s gépen is így megy.
- A freeTVC-ben kipróbálva a 32k-1.2, 64k-1.2, 64k+-2.1 és 64k+-2.2 géppel. Az orosz 64k+ ROM-mal (MAME `tvc64pru`) nem, mert a képe nincs meg; ha abban a LOAD ugyanígy néz ki, azzal is megy.
- NanoSD kártyával a `LOAD` a kártyára megy; előtte `POKE 2821,5:POKE 2829,5`.
