# TVCnet

A TVCnet egy WiFi modul a Videoton TV Computerhez. A TVC magnó aljzatába kell dugni, a gépet nem kell megbontani hozzá.

Az alapvető cél vele az volt, hogy a legkevesebb elektronikai tudással is elkészíthető legyen otthon, a lehető legegyszerűbben, és legolcsóbban. 

![TVCnet](kepek/tvcnet.png)

Youtube videó egy kis BBS-ezésről a [term.bas](tvc/basic/term.bas) segítségével BASIC-ből: https://youtu.be/qOE5enYchuo

## Mire jó?

- weboldal vagy fájl letöltése HTTP-n és HTTPS-en
- TCP kapcsolat egy szerverrel, például egy BBS-sel
- Hayes modemként AT parancsokkal is kezelhető, így egy egyszerű **BASIC** program vagy egy terminálprogram is használhatja
- **bármire**, amit fejlesztesz rá, pl:
  - iRC kliens
  - FTP kliens
  - telnet
  - chatprogram
  - online játékok egymás ellen, hálózaton keresztül
  - programok átvitele a TVC és a PC-d között
  - 8TML "web" böngésző, lásd [T8wn.com](https://t8wn.com)

## Állapot

- A protokoll, a firmware közös része és a TVC programok a [freeTVC](https://github.com/LaM3rzLG/FreeTVC) emulátorban is működnek.
- Három sebességmód van: 2400 baud, kb. 9400 és kb. 18 000 baud (a TVC felé T = 250, 100 és 50 µs). Leírás: [PROTOKOLL.md](PROTOKOLL.md#sebességmódok).
- A HTTPS egyelőre tanúsítvány-ellenőrzés nélkül működik.
- Az egész projekt "működő prototípus" állapotban van. Rengeteg minden javítható és továbbfejleszthető még rajta. Az alapfunkciók működnek, és tesztelve vannak.

## Hogyan működik

- A TVC a magnó két jelvonalán beszélget a TVCnet-tel:
  - a motorvezérlő lábon soros jelként küldi a kérést;
  - a magnó bemenetén impulzuskódként kapja a választ.
- Mindig a TVC kérdez, a TVCnet csak válaszol.
- A hálózati munkát a TVCnet végzi. A TVC csak kéréseket küld, és darabonként megkapja az eredményt.



## Mi kell hozzá

Egy [ESP32-S3-Zero](https://www.waveshare.com/esp32-s3-zero.htm), egy 5 pólusú, 180°-os DIN dugó és két db ellenállás. 

## Leírások:

- [HARDVER.md](HARDVER.md): alkatrészek, bekötés, táp, első próba
- [FIRMWARE.md](FIRMWARE.md): a firmware feltöltése, kész bin fájlból vagy fordítással
- [PROTOKOLL.md](PROTOKOLL.md): a vonal, a keret és a parancsok, TVC programíróknak

## TVC programok

- [tvc/basic/](tvc/basic/README.md): TVC BASIC példák CAS fájlként is:
  - `PING`: kipróbálja a kapcsolatot;
  - `WIFI`: beállítja a WiFi-t;
  - `GET`: letölt egy URL-t;
  - `TERM`: egyszerű terminál.
- [tvc/](tvc/README.md): Z80 assembly rutinok (`tvcnet.inc`) és tesztprogramok, sjasmplus-szal fordíthatók.

Első használatkor meg kell adni a WiFi hálózatot, kétféleképpen:

- **Telefonról:** WiFi nélkül a TVCnet saját, `TVCnet` nevű hálózatot indít. Erre csatlakozva megnyílik a beállító oldal (ha nem, a `http://10.0.0.1` címen), ahol hálózatot lehet keresni és jelszót megadni. Részletek: [FIRMWARE.md](FIRMWARE.md#weboldal).
- **A TVC-ről** a `WIFI` programmal. A hálózat nevében itt nem lehet vessző, mert a `WIFI` parancs az első vesszőnél választja el a nevet a jelszótól (a jelszóban lehet).

A TVCnet legfeljebb 3 hálózatot jegyez meg, és bekapcsoláskor a legerősebb elérhetőre csatlakozik. A weboldalán (`http://tvcnet.local`) látszik az állapot és a napló, és könyvjelzőket is lehet felvenni: rövid neveket hosszú URL-ekhez és BBS címekhez.

## Fejlesztőknek

| Mappa | Tartalom |
|---|---|
| `common/` | hardverfüggetlen C++17: keret, vonali kód, parancs- és állapotkódok, a modem (váltakozó bit, parancsok, `NEXT`), a Hayes modem (`TERM`), a HAL felület. Ugyanez a kód fordul a freeTVC emulátorba is, ezért Arduino és ESP-IDF fejléc nem lehet benne. |
| `esp32s3/` | az ESP hardverfüggő része (UART vétel, RMT adás, WiFi, beállító hálózat, HTTP, TCP, weboldal a `web/` mappában); PlatformIO projekt |
| `tests/` | a `common/` host tesztjei hamis hálózattal |
| `tvc/` | TVC oldali programok: assembly rutinok és tesztek, BASIC példák |

- A `common/` és a gazda közötti határ a `common/include/tvcnet/hal.hpp`.
- Host tesztek (Linux, CMake, Ninja, C++ fordító):

  ```sh
  cmake -S . -B build -G Ninja && cmake --build build && ./build/tvcnet_tests
  ```

- ESP részletek:
  - platform: pioarduino 55.03.312-1 (Arduino-ESP32 3.3.12);
  - lap: `waveshare_esp32_s3_zero` (4 MB flash, quad PSRAM);
  - a `common/` a `symlink://../common` könyvtárként kerül be.
- freeTVC: a repó gyökerét FetchContenttel húzza be (`tvcnet_common` könyvtár), a `main` ág egy rögzített commitját. Az új firmware-t a freeTVC `tools/tvcnet/update_pin.sh` szkriptje hozza be. Fejlesztés közben a helyi mappát így adhatod meg: `-DFETCHCONTENT_SOURCE_DIR_TVCNET=<ez a mappa>`.

## AI disclaimer

A TVCnet Claude Code segítségével készült. A kezdeti hosszas tervezéstől kezdve a tesztelésen át a dokumentáció írásig minden lépésnél igénybe vettem. Egy ilyen kaliberű hobbiprojekt egymagamban hónapokig tartott volna. Így megvolt pár hét alatt.

Vagyis ez nem egy 1 promptos "csinálj nekem egy WiFi modemet TVC-hez, és ne hibázz" típusú low-effort vibecode projekt volt.

## Licensz

Használd bármire, javítsd, kalapáld, építs belőle valami nagyon szupert ;)