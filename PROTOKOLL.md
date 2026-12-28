# TVCnet: protokoll

Ez a leírás azt mutatja be, hogyan beszélget a TVC a TVCnet-tel. A bekötés a [HARDVER.md](HARDVER.md)-ben van.

**Ha csak használni akarod**, nem kell minden részletet ismerned. A `tvc/tvcnet.inc` `tn_cmd` rutinja elintézi a vonalat, a keretet és az ismétlést, neked csak a parancsot és az adatot kell megadnod.

A BASIC példák is ezt használják, lásd [tvc/README.md](tvc/README.md).

## Áttekintés

- A beszélgetés **félduplex**: egyszerre csak az egyik fél beszél. Mindig a TVC kérdez, a TVCnet csak válaszol, magától soha nem küld semmit.
- A kérés soros byte-okként megy ki a magnó **motorvezérlő** vonalán.
- A válasz impulzuskódként jön vissza a **magnó bemeneten**, hasonlóan, mint egy kazetta jele.
- Mindkét irányban ugyanolyan szerkezetű **keret** megy: jelölő byte, hossz, parancs vagy állapot, adat, ellenőrzőösszeg.
- A lassú műveleteket (letöltés, TCP kapcsolat) egy parancs elindítja, az eredményt pedig a TVC darabonként kéri le a `NEXT` paranccsal. Így a TVC soha nem vár sokáig tiltott megszakítással.

Egy kérés menete:

1. A TVC letiltja a megszakításokat (`DI`), és kiküldi a kérést a motor vonalon.
2. Azonnal figyelni kezdi a magnó bemenetet (`IN (59h)` b5).
3. A TVCnet a kérés utolsó byte-ja után 2 ms-mal elkezdi a választ.
4. A TVC dekódolja a választ, ellenőrzi az összeget, és engedélyezi a megszakításokat (`EI`).

## TVC -> TVCnet: soros jel a motor vonalon

A TVC szoftverből billenti a motorbitet, mint egy UART adó:

| Beállítás | Érték |
|---|---|
| sebesség | 2400 baud: egy bit 417 µs, 3,125 MHz-en 1302 órajel (0-s mód; a gyorsabbak: [Sebességmódok](#sebességmódok)) |
| formátum | 8N1: start bit, 8 adatbit (LSB először), stop bit |
| bit | `OUT (05h)` b6 (jobb oldali aljzat, hátulról nézve; CH13); a példaprogramok ezt használják. A b7 a bal oldali aljzat (CH12). |

- **A logika fordított:** ha a bitbe 1-et írsz, a vonal 0 V lesz (bekapcsol a motor tranzisztora). Ezért:
  - nyugalomban és a stop bitnél 0-t írj (a RESET utáni állapot is ez);
  - a start bitnél 1-et írj;
  - adatbitnél a bit ellentettjét írd.
- A 05h többi bitje a hangé, ezeket őrizd meg. Frissítsd a RAM-ban lévő másolatot is (0B12h), különben az operációs rendszer visszaírja a régi értéket.
- Ha a b7-et és a b6-ot egyszerre billented, mindegy, melyik aljzatban van a TVCnet.
- A kérés két byte-ja között legfeljebb 20 ms telhet el. Ha több, a TVCnet eldobja a félig vett kérést, és újra a jelölő byte-ra vár. (A ROM kazettás műveletei is kapcsolgatják a motorbitet; ezt is így szűri ki.)

## TVCnet -> TVC: félperiódus-kód a magnó bemeneten

A magnó bemenet egy kondenzátoron át jut a TVC-be, ezért egy tartós szint (mint egy UART nyugalmi szintje) nem jut át rajta. A TVCnet ezért folyamatosan billegő jelet küld, és **a két él közötti idő hossza a bit**:

| Két él közötti idő | Bit |
|---|---|
| T = 250 µs (3,125 MHz-en 781 órajel; 0-s mód) | 1 |
| 2T = 500 µs | 0 |

- A határ 1,5T: ami ennél rövidebb, az 1, ami hosszabb, az 0.
- Csak az élek számítanak, a szint nem, így nem baj, ha a jel fordítva érkezik.
- A byte-on belül itt is LSB megy először.

Példa: a 6Ah byte bitjei b0-tól b7-ig 0, 1, 0, 1, 0, 1, 1, 0. A vonalon ez így megy: 2T, T, 2T, T, 2T, T, T, 2T.

Egy válasz a vonalon:

1. **Előtag:** 1-es bitek (rövid félperiódusok): 0-s módban 8 ms (32 darab), a gyors módokban 16 ms. Ebből a TVC megmérheti T-t. A `tvcnet.inc` ehelyett fix küszöbbel dolgozik, ami 3,125 MHz-re van kiszámolva.
2. **Szinkron:** a TVC a beérkező biteket egy regiszterbe lépteti, amíg ki nem jön a 6Ah jelölő byte.
3. **A keret többi byte-ja** ezután szünet nélkül jön, 8 bitenként egy byte.
4. **Lezárás:** egy záró él (hogy az utolsó bitnek is legyen vége), néhány 1-es bit, aztán a vonal megáll.

Az előtag (32 × 250 µs = 8 ms) alatt a bemenet csatolókondenzátora is beáll. Szünet után kb. ennyi kell neki, addig az élek ±30-40 µs-ot csúsznak (valódi TVC-n mérve, [tvc/basic/README.md](tvc/basic/README.md)).

- Átlagosan kb. 330 byte/s jön át (0-s mód); a ROM kazettás sebessége kb. 266 byte/s.
- Egy teljes, 255 adatbyte-os keret legrosszabb esetben kb. 1 s.
- Ha a kérés után rövid időn belül (pl. 50 ms) nem jön él, nem jön válasz: küldd újra a kérést.

## Sebességmódok

A TVC három sebesség közül választhat. A TVCnet a kérés első impulzusából ismeri fel, melyiket használja, és ugyanabban válaszol. Beállítást nem tárol, így a két fél nem csúszhat el egymástól.

| Mód | TVC -> TVCnet | TVCnet -> TVC | Előtag | 10 `ECHO` 255 byte-tal, oda-vissza (freeTVC) |
|---|---|---|---|---|
| 0 | 2400 baud | T = 250 µs | 32 félperiódus | 18,9 s |
| 1 | 9384 baud (333 órajel bitenként) | T = 100 µs | 160 félperiódus | 6,2 s |
| 2 | 18 064 baud (173 órajel bitenként) | T = 50 µs | 320 félperiódus | 3,3 s |

- Valódi TVC-n 10 `ECHO` 254 byte-tal: 19,4 s, 6,6 s és 3,7 s, mindhárom mód hibátlan, ismétlés nélkül.
- A 0-s mód az eredeti protokoll: a régi TVC programok változtatás nélkül működnek.
- Az előtag 0-s módban 8 ms, az 1-es és a 2-es módban 16 ms. A gyors félperiódusok egy része hosszú csend után nem billenti át a bemenetet, amíg a csatolókondenzátor be nem áll (valódi TVC-n így veszett el a válasz eleje). A `tvcnet.inc` vevője ezért a 6Ah jelölő előtt elvesztett él után nem adja fel, hanem újra élt keres (legfeljebb 256-szor).
- **A mód felismerése:** a TVCnet a motor vonal első lefutó élét legalább 5 ms csend után egy kérés kezdetének veszi. A kérés A5h-val kezdődik, ennek az első adatbitje 1-es, így az első alacsony impulzus pontosan a start bit: kb. 417, 105 vagy 53 µs. A határok: 78 és 250 µs.
- **Két A5h:** az 1-es és a 2-es módban a TVCnet az első impulzus végén állítja át az UART-ját, és ezt az A5h-t elveszíti. Ezért a TVC ilyenkor előbb egy külön A5h-t küld, utána legalább 4 bitnyi szünetet tart, és csak ezután jön a keret a saját A5h-jával.
- 5 ms csend után a TVCnet UART-ja visszaáll 2400 baudra.
- **Ismétlés előtt csend:** a `tn_cmd` egy sikertelen próba után megvárja, hogy a bemeneten 10 ms-ig ne legyen él, és csak utána küld újra. Így a TVCnet már befejezte a válaszát, és az ismétlést új kérésként ismeri fel. Ha mégis túl korán jön, az első A5h-t a TVCnet a gyors sebességen épen veszi, és a második A5h-t hossznak hinné; ezért egy új kérés kezdetén (első él 5 ms csend után) eldobja a félig vett keretet.
- A `tvcnet.inc`-ben a `tn_speed` byte (0, 1 vagy 2) adja meg a módot; a BASIC példákban a 4. sor.
- Hogy egy gépen melyik mód megy biztosan, a `BENCH` 5-ös pontja mutatja meg ([tvc/basic/README.md](tvc/basic/README.md)).

## Keret

| Mező | Méret | Tartalom |
|---|---|---|
| SYNC | 1 | jelölő byte: A5h (TVC -> TVCnet), 6Ah (TVCnet -> TVC) |
| LEN | 1 | a DATA hossza, 0-255 |
| CTRL | 1 | b7: váltakozó bit (lásd lent); b6-b0: kérésben a parancs, válaszban az állapot |
| DATA | LEN | adat |
| CHK | 1 | a LEN, a CTRL és a DATA byte-ok 8 bites összege |

- A vevő a byte-okat a helyük alapján értelmezi: a SYNC után a LEN jön, utána a CTRL, utána pontosan LEN darab adatbyte, végül a CHK.
- Ezért a DATA-ban bármilyen byte lehet, a SYNC értéke is; nincs escape.
- 255 byte-nál több adat egy keretbe nem fér: a nagyobb adat több `NEXT` válaszban jön.

Példa: egy `PING` és a válasza, a váltakozó bit 0:

```
TVC:     A5 00 01 01       SYNC, LEN = 0, CTRL = 01h (PING), CHK = 00 + 01
TVCnet:  6A 01 00 03 04    SYNC, LEN = 1, CTRL = 00h (OK), DATA = 03h (verzió), CHK = 01 + 00 + 03
```

Ugyanez 1-es váltakozó bittel: `A5 00 81 81`, a válasz `6A 01 80 03 84`.

## Váltakozó bit (CTRL b7)

Ha egy válasz elveszik, a TVC nem tudhatja, hogy a TVCnet végrehajtotta-e a kérést. Egy `SEND` ismétlése például kétszer küldené el ugyanazt az adatot. Ezt a CTRL b7 dönti el:

- A TVCnet megjegyzi a legutóbbi kérést és a rá adott választ.
- Ha a következő kérés byte-ra ugyanaz (a váltakozó bittel együtt), az ismétlés: a TVCnet nem hajtja végre újra, csak elküldi az eltárolt választ.
- Ha bármiben eltér, az új kérés.
- A válasz CTRL b7-e mindig ugyanaz, mint a kérésé.

A TVC teendője:

- **Minden jó válasz után billentsd át a bitet**, a `BUSY` után is. Különben a következő `NEXT` ismétlésnek számítana, és újra meg újra a régi `BUSY`-t kapnád.
- **Hibás összegű vagy elmaradt válasz után** küldd újra a kérést ugyanazzal a bittel. Néhány (a `tn_cmd`-ben 8) sikertelen próba után add fel.
- Hibás összegű kérésre a TVCnet nem válaszol; ezt a TVC időtúllépésként látja, és ismétel.
- **A program elején küldj egy `PING`-et.** Ha egy előző futásból épp egy ugyanilyen `PING` maradt a TVCnet-ben, a tárolt (ugyanolyan) választ kapod, és utána a bitek már rendben vannak.

## Parancsok

| Kód | Parancs | DATA | Válasz |
|---|---|---|---|
| 01h | `PING` | - | `OK` + 1 byte: protokoll verzió (05h; a 04h-s firmware-ben nincs `INFO`, a 03h-sban fájltároló, a 02h-sban `LISTEN` sem) |
| 02h | `ECHO` | bármi | `OK` + ugyanaz (teszteléshez) |
| 03h | `STATUS` | - | `OK` + 10 byte (lásd lent) |
| 04h | `WIFI` | `SSID,jelszó` | `OK` / hiba |
| 10h | `GET` | URL (`http://` vagy `https://`), vagy egy könyvjelző neve | `OK` (elindítva) / hiba |
| 11h | `NEXT` | - vagy 1 byte: legfeljebb ennyi adatot kér | `BUSY` / `DATA` / `END` / `NONE` / hiba |
| 12h | `CLOSE` | - | `OK` |
| 13h | `INFO` | - | `OK` + mit mondott a szerver az utolsó `GET`-re (lásd lent) / `BUSY` / `NONE` |
| 20h | `OPEN` | `host:port`, vagy egy könyvjelző neve | `OK` (elindítva) / hiba |
| 21h | `SEND` | adat | `OK` / `NONE` / `BUSY` / hiba |
| 22h | `LISTEN` | - vagy a port (2 byte, alsó byte először) | `OK` (vár egy kliensre) / hiba |
| 30h | `TERM` | a begépelt byte-ok (lehet üres) | `OK` / `BUSY` / `DATA` + a kiírandó byte-ok |
| 40h | `FLIST` | - vagy 1 byte: az első bejegyzés sorszáma | `OK` + a fájlok száma (1), a szabad hely (4), bejegyzések (lásd lent) |
| 41h | `FREAD` | hely (4), legfeljebb ennyi byte (1; 0: amennyi belefér), név | `OK` + a fájl mérete (4), a byte-ok / hiba |
| 42h | `FWRITE` | hely (4), a név hossza (1), név, a byte-ok | `OK` / hiba |
| 43h | `FDEL` | név | `OK` / hiba |
| 70h-74h | `CALIB`, `WAVE`, `RUNS`, `REPORT`, `SKEW` | mérés, lásd [Mérés](#mérés) | |

A szöveges paraméterek (URL, `host:port`, `SSID,jelszó`) sima ASCII byte-ok, lezáró byte nélkül: a hosszukat a LEN adja meg.

Egyszerre egy feladat fut: egy új `GET`, `OPEN`, `LISTEN` vagy Hayes tárcsázás (`ATD`) az előzőt lezárja.

A könyvjelzőket a TVCnet weboldalán lehet felvenni ([FIRMWARE.md](FIRMWARE.md#weboldal)). Egy `://` nélküli `GET` paramétert, és egy `:port` nélküli `OPEN` vagy `ATD` paramétert a TVCnet könyvjelző névként keres (kis- és nagybetű mindegy). Ha nincs ilyen, vagy más fajta (`GET` könyvjelző `OPEN`-hez), a válasz 41h (hibás paraméter).

### WiFi beállítása: `WIFI`, `STATUS`

- A `WIFI` paraméterében az első vessző választja el a hálózat nevét a jelszótól. A névben tehát nem lehet vessző, a jelszóban lehet.
- A TVCnet csak sikeres csatlakozás után menti el a hálózatot, és bekapcsoláskor magától csatlakozik. Legfeljebb 3 hálózatot jegyez meg.
- A csatlakozás eltart egy ideig. A `STATUS` megmondja, sikerült-e.
- WiFi nélkül a TVCnet saját beállító hálózatot is indít (`TVCnet`, `http://10.0.0.1`), ahol telefonról is beállítható. A TVC program ezt kiírhatja, ha a `STATUS` szerint nincs WiFi, vagy egy kérésre 42h (nincs WiFi) jön.

A `STATUS` válaszának 10 byte-ja:

| Byte | Tartalom |
|---|---|
| 0 | WiFi: 0 = nincs, 1 = csatlakozva |
| 1-4 | IPv4 cím, pl. C0 A8 00 0A = 192.168.0.10 |
| 5 | a futó feladat állapota: `NONE`, `BUSY`, `OK` (a TCP kapcsolat él, de nincs adat), `DATA`, `END` vagy hibakód |
| 6-9 | a letöltés teljes hossza, alsó byte először; FFFFFFFFh, ha nem ismert |

### Letöltés: `GET` és `NEXT`

A `GET` csak elindítja a letöltést, és azonnal `OK`-t (vagy hibát) ad. A tartalmat utána `NEXT`-ekkel kell lekérni:

| A `NEXT` válasza | Jelentés | Teendő |
|---|---|---|
| `BUSY` | még nincs adat (kapcsolódik, vár a szerverre) | várj egy kicsit, és kérd újra |
| `DATA` | egy darab a tartalomból, jön még | tárold el, kérd a következőt |
| `END` | az utolsó darab (lehet üres is) | kész |
| `NONE` | nincs futó feladat | |
| hiba | pl. 43h DNS, 45h HTTP hiba | a 45h DATA-jában a HTTP státuszkód van (2 byte, alsó byte először), pl. 94h 01h = 404 |

- Egy darab legfeljebb 255 byte. Ha kevesebb hely van a pufferben, a `NEXT` DATA-jában add meg, legfeljebb mennyit kérsz.
- A TVCnet a hálózatról csak annyit olvas, amennyit a TVC elvisz, így a tartalom akármilyen nagy lehet.
- HTTPS-nél a titkosítást a TVCnet intézi, a TVC a sima tartalmat kapja. A tanúsítványt egyelőre nem ellenőrzi.
- A `CLOSE` félbeszakítja a letöltést.
- Az átirányításokat (301, 302, 303, 307, 308) a TVCnet követi, legfeljebb 5-öt egymás után, `http://` és `https://` között is. Ha több van, vagy a cél nem `http(s)://` cím, a `NEXT` válasza 45h, a státuszkód az utolsó átirányításé.

Az `INFO` (05h protokoll verziótól) megmondja, honnan és milyen típusú tartalom jött. A letöltés közben és utána is kérdezhető, a következő `GET`, `OPEN` vagy `LISTEN`-ig. `BUSY`, amíg a szerver nem válaszolt; `NONE`, ha nem volt `GET`, vagy nem jött rá HTTP válasz. Az `OK` adata:

| Byte | Tartalom |
|---|---|
| 0-1 | a HTTP státuszkód, alsó byte először |
| 2 | a típus hossza (n), 0: a szerver nem adott |
| 3 ... 2+n | a `Content-Type`, kisbetűvel, a `;` utáni rész nélkül (pl. `text/html`), legfeljebb 40 karakter |
| utána | a végső cím, átirányítások után; üres, ha nem fér el a 255 byte-ban |

Egy böngésző ebből tudja, hogy a relatív linkeket melyik címhez kell számolni, és hogy a tartalom megjeleníthető-e. Az első `DATA` válasz után érdemes kérdezni, így egy nem kellő oldal letöltése még az elején megszakítható.

### TCP kapcsolat: `OPEN`, `SEND`, `NEXT`, `CLOSE`

- Az `OPEN` elindítja a kapcsolódást, és azonnal `OK`-t ad. Ha a kapcsolódás nem sikerül (DNS, kapcsolódási hiba), azt a következő `NEXT` mondja meg.
- A `SEND` elküldi az adatot. Már kapcsolódás közben is mehet: a TVCnet sorba teszi (legfeljebb 4096 byte-ot), és a kapcsolat felépülése után küldi el.
  - `BUSY`: tele a sor, küldd újra később.
  - `NONE`: nincs TCP kapcsolat.
- A `NEXT` olvassa, ami a túloldalról jött:
  - `BUSY`: most nincs adat (vagy még kapcsolódik);
  - `DATA`: jött adat;
  - `END`: a túloldal bontott, és ez az utolsó darab.
- A `CLOSE` bontja a kapcsolatot.

### TCP szerver: `LISTEN`

A `LISTEN`-nel fordítva megy: nem a TVC kapcsolódik, hanem a TVCnet vár egy bejövő TCP kapcsolatra, például egy PC-s programtól. (A 03h protokoll verziótól.)

- DATA: üres, vagy a port 2 byte-on, alsó byte először. Üres DATA vagy 0 esetén az alapport: **6464**.
- A `LISTEN` lezárja az előző feladatot, és azonnal `OK`-t ad: a TVCnet ettől kezdve vár a kliensre.
- Amíg nem jön kliens, a `NEXT` `BUSY`-t ad, a `STATUS` feladat-állapota is `BUSY`.
- Ha egy kliens kapcsolódott, minden úgy megy, mint az `OPEN` után: `SEND` küld, `NEXT` olvas, `CLOSE` bont; a `STATUS` feladat-állapota `OK` (kapcsolódva, nincs adat) vagy `DATA`.
- Egyszerre egy kliens lehet: amíg ő kapcsolódva van, a többi kapcsolatot a TVCnet azonnal bontja.
- Ha a kliens bont, a `NEXT` `END`-et ad, és a feladat véget ér. A következő klienshez a TVC újra `LISTEN`-t küld.
- A PC-s program a TVCnet címét a weboldalán lévő `/api/id` végpontról és az mDNS hirdetésből ismerheti fel ([FIRMWARE.md](FIRMWARE.md#json-api)).

### Fájltároló: `FLIST`, `FREAD`, `FWRITE`, `FDEL`

A TVCnet flash-én egy kis fájltároló van (LittleFS a `spiffs` partíción: 512 KB; a v0.5.0 előtt USB-n feltöltött modulokon 128 KB, amíg USB-n nem frissülnek). A 04h protokoll verziótól. Egy mappa, könyvtárak nélkül, 8.3-as nevekkel (1-8 karakter, pont, 1-3 karakter; betű, szám és `! # $ % & ' ( ) - @ ^ _ ` { } ~`); a TVCnet a nevet nagybetűsen tárolja, a kérésben a kis- és nagybetű mindegy. A `.CAS` fájlokat a menü felsorolja és elindítja ([TVC programok](#tvc-programok)). A PC a weboldal Programok fülén és az API-n éri el ugyanezt ([FIRMWARE.md](FIRMWARE.md#json-api)).

- A számok (hely, méret) 4 byte-on, alsó byte először.
- `FLIST`: a válasz a fájlok száma (legfeljebb 255), a szabad hely byte-ban, aztán a megadott sorszámtól annyi bejegyzés, amennyi belefér (legfeljebb 14), név szerint rendezve. Egy bejegyzés 17 byte, mint a NanoSD-é: a név 12 byte-on szóközzel kiegészítve, a típus (1: fájl), a méret (4).
- `FREAD`: a megadott helytől legfeljebb a kért számú byte (egy válaszba legfeljebb 251 fér). A válasz elején mindig a fájl teljes mérete áll; a fájl végénél üres. Nincs nyitott fájl: minden kérés a nevet és a helyet is viszi.
- `FWRITE`: a 0. hely létrehozza a fájlt, vagy egy létezőt kiürít (felülírás); egy későbbi hely csak a fájl jelenlegi mérete lehet (hozzáfűzés). Egy kérésbe 255 - 5 - a név hossza byte fér (12 karakteres névvel 238).
- Hibák: 41h (hibás név, a hely nem a fájl vége), 47h (nincs ilyen fájl), 48h (betelt a tároló), 49h (nincs fájltároló, vagy írási hiba).
- A TVC oldali TRSE unit: a tvcnet-tools `unit/tvcflash.tru`.

## Hayes modem (`TERM`)

A `TERM` szöveges felület a TVCnet-hez: úgy viselkedik, mint egy régi Hayes modem AT parancsokkal. Terminálprogramhoz vagy BASIC-hez kényelmes, mert nem kell kereteket és állapotkódokat kezelni, csak szöveget küldeni és kiírni.

Mivel a TVCnet magától nem szól, a `TERM` lekérdezve működik:

- a DATA-ban az megy, amit a felhasználó begépelt;
- a válasz DATA-jában az jön, amit a képernyőre kell írni (visszhang, `OK`, a kapcsolat adata);
- ha nincs mit küldeni, üres `TERM`-mel kérdezz rá, van-e mit kiírni;
- a válasz állapota a modem módja:
  - `OK`: parancsmód;
  - `BUSY`: tárcsáz (bármelyik billentyű megszakítja);
  - `DATA`: online (TCP kapcsolat vagy `AT&G` letöltés).

Egy munkamenet például: `ATI` (kiírja a verziót és a WiFi állapotát), `ATD"bbs.example.com:23"` (`CONNECT`, ettől kezdve a begépelt szöveg a BBS-re megy), `+++` (vissza parancsmódba), `ATH` (bontás).

| Parancs | Hatás |
|---|---|
| `AT` | `OK` |
| `ATE0` / `ATE1` | visszhang ki / be (alapból be) |
| `ATV0` / `ATV1` | számkódos / szöveges válaszok (alapból szöveges) |
| `ATQ0` / `ATQ1` | válaszok be / ki |
| `ATZ`, `AT&F` | alapbeállítás; az `ATZ` a kapcsolatot is bontja |
| `ATI`, `ATI0` | protokoll verzió és WiFi állapot |
| `ATI2` | IP cím |
| `ATI4` | a protokoll verzió száma |
| `ATW"SSID,jelszó"` | WiFi, mint a `WIFI` parancs; a hálózat nevében nem lehet vessző, mert az első vessző választja el a jelszótól |
| `ATD"host:port"` (`ATDT`, `ATDP` is, idézőjel nélkül is) | TCP kapcsolat; `CONNECT` után online mód, a byte-ok változtatás nélkül mennek át. Port nélkül könyvjelző név: `ATDbbs` |
| `+++` | 1 s csend, `+++`, 1 s csend: vissza parancsmódba (`OK`), a kapcsolat megmarad |
| `ATO` | vissza online módba (`CONNECT`), vagy `NO CARRIER`, ha nincs kapcsolat |
| `ATH` | bontás |
| `AT&G"url"` | HTTP vagy HTTPS GET: kiírja a tartalmat, a végén `OK` (hibánál `ERROR`) |
| `A/` | az előző sor újra |

- Egy sorban több parancs is lehet (`ATE0V0`). A sor CR-rel (0Dh) zárul, legfeljebb 80 karakter; a backspace (08h, 7Fh) töröl.
- Válaszok: `OK` (0), `CONNECT` (1), `NO CARRIER` (3), `ERROR` (4). Szövegesen CR LF + szó + CR LF, számkóddal szám + CR.
- `NO CARRIER` jön, ha:
  - a kapcsolat nem jön létre (30 s után is);
  - a túloldal bont;
  - egy billentyű megszakítja a tárcsázást;
  - több mint 4096 elküldetlen byte gyűlt össze.
- Online módban a begépelt byte nem vész el, ha a TVCnet küldési sora tele van: vár, és sorrendben megy ki a következő `TERM`-ekkel.
- Az `ATD` csak `host:port` (vagy port nélkül könyvjelző név) alakot ért, URL-t nem: `ATDhttp://example.com` hiba (ERROR), `ATDhttp://example.com:80` pedig NO CARRIER, mert a host a kettőspontig tart (`http://example.com`), és azt a DNS nem találja. Weboldalhoz az `AT&G` való.
- Online módban a TVCnet semmit nem ír át: az ENTER csak CR-t (0Dh) küld, LF-et nem, és helyi visszhang sincs (a túloldal szokott visszhangozni). Egy telnet BBS így működik; egy webszerver (80-as port) `CONNECT` után nem küld semmit, és egy begépelt HTTP kérést sem fogad el CR+LF nélkül.
- A Telnet vezérlő byte-okat (FFh ...) a TVCnet nem dolgozza fel, azokat a TVC program kapja.
- A `+++` előtti és utáni csendet a TVCnet a TVC-ből jövő adaton méri; az üres `TERM` lekérdezések nem számítanak bele.

## Mérés

Öt tesztparancs a vonalak sebességének kimérésére. A `tvc/basic/` `BENCH` programja használja őket, és az eredményt a TVC képernyőjére írja ki, így az ESP soros naplója nem kell hozzá. Leírás: [tvc/basic/README.md](tvc/basic/README.md).

| Kód | Parancs | DATA | Mit csinál |
|---|---|---|---|
| 70h | `CALIB` | élek száma (2 byte), a TVC órajelciklusai két él között (2 byte, 0: nem ismert) | `OK` után a TVCnet a motor vonal éleit méri a CPU ciklusszámlálójával, amíg meg nem jön ennyi él, vagy 3 s-ig nem jön az első, vagy 200 ms-ig a következő. Közben a vonalon jövő byte-okat eldobja. |
| 71h | `WAVE` | T µs-ban (2 byte, 10-400), minta (1 byte: 0 = T, T, T, ...; 1 = T, T, 2T, 2T, ...), jelző (1 byte, b0: az előző mérésekhez adja) | `OK` után 10 ms-mal kb. 30 ms + 80T hosszú tesztjelet ad a magnó bemenetre |
| 72h | `RUNS` | a sorszám (2 byte), a 0. futás szintje (1 byte: 0 alacsony, más magas), futáshosszok mintában (1 byte-onként, 255 = legalább 255) | a TVC által mintavételezett tesztjel futáshosszai, darabokban |
| 73h | `REPORT` | - vagy 1 byte: 1 = részletes | `OK` + a legutóbbi mérés szövegként (CR LF sorvégekkel, legfeljebb 31 karakteres sorok) |
| 74h | `SKEW` | µs + 128 (1 byte, 88-168) | `OK`, és ettől kezdve a TVCnet a kimenetén magas félperiódusokat ennyivel hosszabbra, az alacsonyakat ennyivel rövidebbre adja, a következő `SKEW`-ig vagy újraindulásig. Az előtorzítás irányának és nagyságának kimérésére való. |

- A `CALIB` órajelet számol, ha a TVC megadta, hány órajelciklus telik el két él között. Különben a medián élközt és a belőle számolt baudot írja ki.
- A `WAVE` után a TVC az első éltől 10 ms-ot vár (közben beáll a bemenet), utána 4096-szor olvassa a 59h portot (`INI`, 16 T), és a futáshosszokat küldi el `RUNS`-szal. A TVCnet a futásokat T és 2T csoportba sorolja (határ: 1,5T), és megszámolja a hibákat:
  - 0,5T alatti vagy 2,5T feletti futás;
  - a T, T, 2T, 2T sorrend megsérülése.
- A mintavétel idejét a TVCnet magából a tesztjelből számolja: a futások összege mintában a lejátszott idő.
- A valódi TVC-n mért értékek: [tvc/basic/README.md](tvc/basic/README.md).

## Állapotkódok

| Kód | Állapot |
|---|---|
| 00h | `OK` |
| 01h | `NONE`: nincs futó feladat |
| 02h | `BUSY`: még nincs kész, kérd újra |
| 03h | `DATA`: adat jött, jön még |
| 04h | `END`: az utolsó adat |
| 40h | hiba: ismeretlen parancs |
| 41h | hiba: hibás paraméter |
| 42h | hiba: nincs WiFi |
| 43h | hiba: DNS (nem található a név) |
| 44h | hiba: nem sikerült kapcsolódni |
| 45h | hiba: HTTP; DATA: a státuszkód (2 byte, alsó byte először) |
| 46h | hiba: megszakadt a kapcsolat / időtúllépés |
| 47h | hiba: nincs ilyen fájl (fájltároló) |
| 48h | hiba: betelt a fájltároló |
| 49h | hiba: nincs fájltároló, vagy írási hiba |

40h-tól felfelé minden hiba: egy `CP 40h` után `NC` esetén hiba jött.

## TVC programok

A `tvc/` mappában sjasmplus-szal fordítható TVC oldali példák és tesztek vannak, a `tvcnet.inc` rutinjaival (`tn_cmd`: egy kérés és a válasza, ismétléssel): `ping`, `get`, `tcp`, `hayes`.

Leírás: [tvc/README.md](tvc/README.md)

TVC BASIC példák (`PING`, `WIFI`, `GET`, `TERM`, CAS fájlként is): [tvc/basic/README.md](tvc/basic/README.md).
