# TVC BASIC példák

Egyszerű BASIC programok a TVCnet kipróbálásához. A TVCnet a jobb oldali magnó aljzatban van, a TVC hátulját nézve (CH13, 05h b6).

| Program | Mit csinál |
|---|---|
| `PING` | `PING`, `ECHO`, `STATUS`: kiírja a protokoll verzióját, a visszakapott szöveget, a WiFi állapotát és az IP címet |
| `WIFI` | bekéri a WiFi nevét és jelszavát, elküldi a TVCnet-nek (`WIFI`), és megvárja a csatlakozást |
| `GET` | bekér egy URL-t vagy könyvjelző nevet (üresen: `http://example.com/`), letölti (`GET`, `NEXT`), és kiírja |
| `TERM` | egyszerű terminál a `TERM` paranccsal: Hayes AT parancsok (`ATI`, `ATDhost:port`, `+++`, `ATH`, `AT&Gurl`), lásd [PROTOKOLL.md](../../PROTOKOLL.md) |
| `BENCH` | sebességmérés, az eredményt a képernyőre írja (lásd lent) |

- A `.CAS` fájlok betölthetők (`LOAD "PING"`, utána `RUN`); a `.bas` fájlok ugyanezek szövegként, begépeléshez.
- **Sebesség:** a 4. sor (`4 POKE Y,0`) adja meg: 0 (2400 baud, T = 250 µs, a régi protokoll), 1 (kb. 3-szor gyorsabb) vagy 2 (kb. 6-szor gyorsabb). Hogy a gépeden melyik megy biztosan, a `BENCH` 5-ös pontja mutatja meg. Leírás: [PROTOKOLL.md](../../PROTOKOLL.md#sebességmódok).
- 1.2-es és 2.x-es ROM-mal is mennek; freeTVC-ben (2.2, a `PING` 1.2-vel is) kipróbálva. A `BENCH` freeTVC-ben 1.2-vel is fut.

## Hogyan működik

- A TVCnet vonalát BASIC-ből nem lehet kezelni (legalább 2400 baud, 250 µs-os félperiódusok), ezért egy kis gépi kódú rutin (`helper.asm`, a `../tvcnet.inc` rutinjaival) végzi a kérést és a választ. A program a 9100-tól kezdődő DATA sorokból POKE-olja be a 6656-os (1A00h) címre.
- `1 LOMEM 8192` a BASIC programot 8192-re (2000h) teszi, így alatta hely marad a rutinnak és a puffereinek.
- A közös alprogramok (minden programban ugyanazok):
  - `GOSUB 8000`: kérés. `C` = a parancs kódja, `D$` = az adat; vissza: `Z` = az állapot (0 = `OK`, -1 = nincs válasz). A válasz a `W` címen van: `PEEK(W)` a hossza, az adat `W+2`-től.
  - `GOSUB 8100`: kiírja a válasz adatát (CR és LF új sort ad).
  - `GOSUB 8200`: kiírja `N`-et szóközök nélkül.
  - `GOSUB 8300`: kiírja, hogyan lehet a WiFi-t telefonról beállítani (a TVCnet `TVCnet` nevű hálózata, `10.0.0.1`). A `PING`, a `GET` és a `TERM` WiFi nélkül, a `WIFI` sikertelen csatlakozás után hívja.
  - `GOSUB 9000`: kiírja a program nevét és hogy tölt (a DATA sorok POKE-olása több másodperc), betölti a gépi kódot, és küld egy `PING`-et. `Y` a `tn_speed` címe; `PEEK(Y+1)` egy kérés után 8 mínusz az ismétlések száma.
- A TVC BASIC sajátosságai, amikre figyelni kell: a 18 karakternél hosszabb stringet dimenzionálni kell (`DIM U$*254`); az összefűzés jele a `&`; részstring: `A$(2:4)`; karakterkód: `ORD`; a `FOR I=1 TO 0` egyszer lefut.
- A `TERM` lassú gépelést bír: az `INKEY$` csak egy leütést tárol, és hosszú kiírás közben a leütések elvesznek. Kilépés: CTRL+ESC; a nyitott kapcsolatot előbb `+++` és `ATH` bontja.
- A WiFi hálózat nevében nem lehet vessző: a `WIFI` parancs az első vesszőnél választja el a nevet a jelszótól. A jelszóban lehet vessző, de ezt a `WIFI` programmal nem próbáltam ki. Telefonról, a TVCnet weboldalán ilyen korlát nincs.

## BENCH: sebességmérés

A `BENCH` a TVCnet vonalainak valódi sebességét méri a TVC-n. Az eredmény a képernyőre kerül, így le lehet fényképezni. Menü:

1. **Orajel (motor vonal):** a TVC 1000 élt ad a motor vonalon, kb. 1 ms-onként, pontosan 3117 órajelciklusonként. A TVCnet az ESP ciklusszámlálójával méri az élközöket, és kiszámolja a TVC tényleges órajelét. Névleges érték: 3,1250 MHz, 997,44 µs.
2. **Bitido 2400 baudon:** a TVC 100 darab 55h byte-ot küld a `tvcnet.inc` adó rutinjával. A kiírt értékek:
   - medián élköz és baud: a valódi bitidő;
   - min és max: a legrövidebb bit (b7) és a stop bit a byte-ok közti szünettel.
3. **Magno bemenet, T lista:** a TVCnet tesztjelet ad (T, T, 2T, 2T, ...) T = 250 ... 40 µs-mal, mindegyiket négyszer. Soronként egy T:
   - a rövid és a hosszú félperiódusok legkisebb és legnagyobb mért hossza µs-ban;
   - `asz`: a magas és az alacsony rövid félperiódusok átlagának különbsége;
   - a hibák száma (elveszett vagy rossz hosszú élköz, sorrendhiba).
   
   Egy T akkor használható, ha a hiba 0, és a rövidek legnagyobbja, valamint a hosszúak legkisebbje is messze esik az 1,5T határtól.
4. **Magno bemenet, egy T:** egy választott T nyolc méréssel, részletesen:
   - a mintavétel mért ideje (névlegesen kb. 5,14 µs);
   - a futások és a hibák száma;
   - a rövid és a hosszú félperiódusok darabszáma, tartománya, és a magas és alacsony szint átlaga külön.
5. **Sebessegek (ECHO):** mindhárom sebességmódban 10 `ECHO` 254 byte-tal. Módonként kiírja a sikertelen kéréseket (8 próba után sem jött jó válasz) és az ismétléseket. Az a mód megy biztosan, ahol mindkettő 0. Kb. 30 s.
6. **Elotorzitas (us):** a TVCnet ettől kezdve a magas félperiódusokat ennyivel hosszabbra, az alacsonyakat rövidebbre adja (a saját kimenetén; -40 és 40 között; a TVCnet újraindításáig). Utána a 4-es pont `asz` értékéből és az 5-ös pont ismétléseiből látszik, melyik irány jó.

- A mintavétel felbontása egy minta, kb. 5 µs, ezért a tartományok ennyivel szélesebbek a valóságosnál.
- A program a 3100h (12544) címre teszi a BASIC programot, alatta van a gépi kód és a 4 KB-os mintapuffer.
- A mintavétel a tesztjel első éle után 10 ms-mal indul: a magnó bemenet 100 nF-os csatolókondenzátorának szünet után kb. 8 ms kell, amíg beáll, addig az élek ±30-40 µs-ot csúsznak. (A korábbi változat 16 él után kezdett, ezért a lenti mérésekhez egy `6 POKE 6782,100` sor kellett.)
- A motor vonal sebessége az 1-es menüponttal mérhető: a 210-es sorban a `G` adja az élek távolságát (13·G + 49 órajelciklus).

### Valódi TVC-n mért értékek (2026-12-03)

Egy géppel, 2.2-es ROM-mal:

- **Órajel:** 3,1250 MHz (997,43 µs 3117 órajelciklusra, ±0,25 µs).
- **Bitidő 2400 baudon:** medián 418,46 µs, 2390 baud (a `tn_byte` 1308 órajelciklusa); a b7 bit 410,9 µs, a stop bit 438 µs.
- **Motor vonal gyorsabban:** 120 µs-os és 57 µs-os élközzel (kb. 8300 és 17 500 baud) tiszta, ±0,25 µs. 32 µs-nál (kb. 31 000 baud) az átlag pontos, de ±7,6 µs a szórás; ez valószínűleg a TVCnet mérőhurkának késése, nem a vonalé.
- **Magnó bemenet** (T, T, 2T, 2T minta, 100 kihagyott éllel): T = 250-től 40 µs-ig 0 hiba. Rövid és hosszú tartományok µs-ban:

  | T | rövid | hosszú | 1,5T határ |
  |---|---|---|---|
  | 100 | 87-113 | 185-211 | 150 |
  | 80 | 67-92 | 144-175 | 120 |
  | 50 | 31-62 | 87-113 | 75 |
  | 40 | 21-51 | 67-98 | 60 |

  T = 30-nál kb. 3000-ből 176 hiba, T = 20-nál a rövid félperiódusok elvesznek (a bemenet kb. 29 µs-os szűrője és a µA741 lassú élei miatt, valószínűleg).
- **Aszimmetria:** a magas szintű félperiódus kb. 7,8 µs-mal hosszabb, az alacsony ugyanennyivel rövidebb, minden T-nél. Kis T-nél ehhez jön kb. 5 µs előzményfüggés: T = 40-nél a hosszú utáni félperiódus rövidebb, a rövid utáni hosszú hosszabb.
- **Kondenzátor beállása:** 16 kihagyott éllel T = 80-nál a rövidek 41-118 µs között szórtak, 100 éllel 67-92 µs között. Beállás után a szórás kb. ±1 minta (5 µs).

## Újragenerálás

```sh
python3 make_bas.py <sjasmplus>
```

A `src/*.bas` a programok saját sorai; a `make_bas.py` hozzáteszi a közös alprogramokat és a gépi kódot DATA sorokként, az eredmény a `*.bas`. A `BENCH` gépi kódja a `bench.asm`, a többié a `helper.asm`. A `.CAS` fájlok freeTVC-ben készültek: a listát begépelve, `SAVE`-vel egy `--cas-dir` mappába. Gépeléskor az első sor elé kell két üres RETURN, a gépelés a 400. képkocka után kezdődjön, és lassú legyen (`--type-timing 4:4:100`), különben sorok vesznek el (legtöbbször az első, a `LOMEM`, és akkor a program a gépi kódra kerül).
