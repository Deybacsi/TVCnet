# Magnós betöltés teszt (tapetest)

Tesztfirmware: a TVCnet a ROM saját szalagformátumában játszik le egy beépített CAS fájlt a magnó bemenetre, amikor a TVC `LOAD` parancsa bekapcsolja a motort. WiFi és TVCnet protokoll nincs benne.

## Fordítás és feltöltés

```
cd esp32s3
pio run -e tapetest -t upload
```

Ugyanazt a partíciós táblát használja, a mentett WiFi-beállítás megmarad. Utána a rendes firmware: `pio run -e esp32s3zero -t upload`.

## Használat

1. A TVCnet a jobb oldali magnó aljzatban (a gép hátulját nézve, 05h b6).
2. A TVC-n: `LOAD`.
3. A program betöltődik; az AUTORUN jelzésű magától elindul.

A bal oldali aljzatban (05h b7) a `LOAD` elé `POKE 2924,64` kell. NanoSD kártyával a LOAD a kártyáról olvas; a magnóra a `POKE 2821,5:POKE 2829,5` állítja vissza (freeTVC-ben kipróbálva), a kártyára a `POKE 2821,131:POKE 2829,131`.

A `POKE 2924,64` a REMRED (0B6Ch) változót állítja: alapból (80h) a ROM a LOAD alatt a b6 motort kapcsolja, 40h-val a b7-et. A beállítás a következő resetig marad.

## Programok

A BOOT gomb a következő programra vált. A LED színe:

| LED | Program | Méret | AUTORUN | A képernyőn |
|---|---|---|---|---|
| fehér | `AUTO` | 46 byte | igen | `TVCNET LOAD OK`, `AUTORUN MUKODIK` |
| sárga | `NOAUTO` | 39 byte | nem | csak `ok`; `RUN` után `TVCNET LOAD OK, KEZZEL RUN` |
| lila | `BIG` | 5410 byte | igen | `NAGY PROGRAM`, `OK, HIBATLAN` (80 DATA sor hossza) |

Lejátszás közben a LED kék, a fájl végén zöld, hiba (nincs memória) esetén piros.

## Működés

- A motor vonal 50 ms-nál hosszabb alacsony szintje a "motor be".
- Blokkonként 1500 periódus vezetőhang (a ROM kb. 1315-öt kér), utána a szinkron, a byte-ok és 5 periódus zárás (`common/include/tvcnet/tape.hpp`).
- Minden "motor be" a következő blokkot játssza. Ha a motor a blokk után is be van kapcsolva, 300 ms szünet után jön a következő. 2 s kikapcsolt motor után az első blokkal kezd újra.
- A CAS fájlokat a freeTVC-ben a ROM `SAVE` parancsa írta (`POKE 5895,255` az AUTORUN-hoz).
