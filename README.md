# TVCnet

A TVCnet egy WiFi modul a Videoton TV Computerhez. A TVC magnó aljzatába kell dugni, a gépet nem kell megbontani hozzá.

Az alapvető cél vele az volt, hogy a legkevesebb elektronikai tudással is elkészíthető legyen otthon, a lehető legegyszerűbben, és legolcsóbban. 

![TVCnet](kepek/tvcnet.png)

Youtube videó egy kis BBS-ezésről a [term.bas](tvc/basic/term.bas) segítségével BASIC-ből:
https://www.youtube.com/watch?v=79AWBII_jSw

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

- **Valódi TVC-n tesztelve**: a `PING`, `ECHO`, `WIFI`, a `GET` HTTP-n, és a `TERM` (TCP kapcsolat Hayes AT parancsokkal). 
- A protokoll, a firmware közös része és a TVC programok a [freeTVC](https://github.com/LaM3rzLG/FreeTVC) emulátorban is működnek.
- A 2400 baud egyelőre **csak egy teszt**. Gyorsabbat még egyelőre nem próbáltam, ezért a sebesség lehet nagyobb is. Az elméleti maximum kb 11 000 - 16 000 baud.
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

Első használatkor a `WIFI` programmal kell megadni a WiFi hálózat nevét és jelszavát. A TVCnet elmenti őket, és bekapcsoláskor magától csatlakozik. A hálózat nevében nem lehet vessző, mert a `WIFI` parancs az első vesszőnél választja el a nevet a jelszótól (a jelszóban lehet).

## Fejlesztőknek

| Mappa | Tartalom |
|---|---|
| `common/` | hardverfüggetlen C++17: keret, vonali kód, parancs- és állapotkódok, a modem (váltakozó bit, parancsok, `NEXT`), a Hayes modem (`TERM`), a HAL felület. Ugyanez a kód fordul a freeTVC emulátorba is, ezért Arduino és ESP-IDF fejléc nem lehet benne. |
| `esp32s3/` | az ESP hardverfüggő része (UART vétel, RMT adás, WiFi, HTTP, TCP); PlatformIO projekt |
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
- freeTVC: a repó gyökerét FetchContenttel húzza be (`tvcnet_common` könyvtár). Fejlesztés közben a helyi mappát így adhatod meg: `-DFETCHCONTENT_SOURCE_DIR_TVCNET=<ez a mappa>`.

## AI disclaimer

A TVCnet Claude Code segítségével készült. A kezdeti hosszas tervezéstől kezdve a tesztelésen át a dokumentáció írásig minden lépésnél igénybe vettem. Egy ilyen kaliberű hobbiprojekt egymagamban hónapokig tartott volna. Így megvolt pár hét alatt.

Vagyis ez nem egy 1 promptos "csinálj nekem egy WiFi modemet TVC-hez, és ne hibázz" típusú low-effort vibecode projekt volt.

## Licensz

Használd bármire, javítsd, kalapáld, építs belőle valami nagyon szupert ;)