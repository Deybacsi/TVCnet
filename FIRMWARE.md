# A firmware feltöltése

A modult **húzd ki a TVC-ből (!)**, és dugd a PC-be USB-C kábellel. Utána két út van: a kész bin fájl feltöltése, vagy a fordítás PlatformIO-val.

**NE legyen egyszerre bedugva az USB-be és a TVC-be!**

## Kész bin fájl

A [Releases](https://github.com/Deybacsi/TVCnet/releases) oldalon minden kiadáshoz van egy `tvcnet-esp32s3zero-vX.Y.Z.bin` fájl. Ez egyetlen kép: a bootloader, a partíciós tábla és a firmware együtt, a `0x0` címre kell írni. A v0.2.0-tól mellette van egy `-ota.bin` végű is: az csak a weboldalról indított frissítéshez kell (lásd [Frissítés a weboldalról](#frissítés-a-weboldalról)), USB-n nem ezt kell feltölteni.

Böngészőből, telepítés nélkül (Chrome vagy Edge kell, a Firefox nem tud soros portot):

1. Nyisd meg az [esptool-js](https://espressif.github.io/esptool-js/) oldalt.
2. **Connect**, és válaszd ki a lap soros portját (Linuxon `ttyACM0`, Windowson egy `COM` port).
3. A **Flash Address** legyen `0x0`, a fájl a letöltött `.bin`.
4. **Program**, a végén húzd ki és dugd vissza a lapot.

Parancssorból, [esptool](https://docs.espressif.com/projects/esptool/)-lal (Python kell hozzá):

```sh
pip install esptool
esptool --chip esp32s3 write-flash 0x0 tvcnet-esp32s3zero-v0.2.0.bin
```

Tudnivalók:

- Ha a lap nem kapcsolódik, tartsd nyomva a BOOT gombot, miközben bedugod az USB-t, és próbáld újra.
- A kép a mentett WiFi-beállítást is törli. Feltöltés után a TVCnet beállító módban indul: telefonról (lásd [Weboldal](#weboldal)) vagy a `WIFI` programmal kell újra megadni a hálózatot.
- A fájl ellenőrzőösszege (SHA-256) a kiadás leírásában van.

## Fordítás PlatformIO-val

1. Telepítsd a PlatformIO-t: a VS Code bővítményt, vagy a parancssori PlatformIO Core-t. **6.2.0 vagy újabb** változat kell (`pio upgrade`). A 6.1.x és a fejlesztői 6.2.0-post.1 `IncompatiblePlatform` hibával leáll.
2. Fordítás és feltöltés:

   ```sh
   cd esp32s3
   pio run -t upload
   pio device monitor
   ```

Tudnivalók:

- Az első fordítás letölti a platformot és az eszközöket, ez kb. 1-1,5 GB.
- Ha a feltöltés nem indul, tartsd nyomva a lapon a BOOT gombot, miközben bedugod az USB-t, és próbáld újra.
- A PlatformIO csak a bootloadert, a partíciós táblát és a firmware-t írja újra, a mentett WiFi-beállítás megmarad.
- **A v0.1.0 után egyszer USB-n kell feltölteni:** új a partíciós tábla (két 1,9 MB-os hely a weboldalról indított frissítéshez). A mentett hálózat a régi firmware-ből átjön.
- **A v0.5.0-val nagyobb lett a fájltároló (128 KB helyett 512 KB), ehhez is egyszer USB-n kell feltölteni.** Ekkor a tároló kiürül, a fájlokat előtte érdemes letölteni a Programok fülről; a WiFi és a könyvjelzők megmaradnak. Aki csak a weboldalról frissít, annál minden működik, de a tároló 128 KB marad.

A 4 MB flash felosztása (`esp32s3/partitions.csv`) végleges, a későbbi verziók nem változtatják:

| Terület | Méret |
|---|---|
| két firmware-hely (a weboldalról indított frissítéshez) | 2 x 1728 KB |
| fájltároló | 512 KB |
| összeomlási napló (az ESP32 rendszere írja, ha a firmware leáll) | 64 KB |

Ha a firmware nem fér el a helyén, a fordítás hibával megáll.

- Indulás után a soros naplóban (115200 baud) megjelenik a `TVCnet ready` sor.
- A napló utána minden kérést és választ mutat.

## Weboldal

A modul weboldalán látszik az állapot és a napló, és itt lehet beállítani a WiFi-t is. Akkor is működik, ha a modul a TVC-be van dugva.

Elérés az otthoni hálózaton:

- `http://tvcnet.local` (mDNS; iPhone-on és a legtöbb asztali gépen megy, Androidon a rendszerverziótól függ),
- `http://tvcnet` (ha a router DNS-e ismeri a DHCP-neveket),
- vagy az IP-címén, amit a `PING` program kiír.

### Beállító mód (saját WiFi hálózat)

Ha a TVCnet nem tud csatlakozni egyik mentett hálózathoz sem, saját, jelszó nélküli WiFi hálózatot indít `TVCnet` néven:

- mentett hálózat nélkül rögtön bekapcsoláskor;
- egyébként 30 másodpercnyi sikertelen próbálkozás után (például ha a router ki van kapcsolva);
- vagy ha a lapon a BOOT gombot 3 másodpercig nyomva tartod: ilyenkor 10 percig fut, akkor is, ha van kapcsolat.

Telefonnal erre csatlakozva magától megnyílik a beállító oldal (captive portal). Ha mégsem, a böngészőben a `http://10.0.0.1` címen érhető el. A WiFi fülön a **Hálózatok keresése** kilistázza a környező hálózatokat. Egyet kiválasztva, vagy a nevét beírva (rejtett hálózatnál), a jelszó után a **Mentés és csatlakozás** kipróbálja a csatlakozást. A hálózat csak akkor kerül a mentettek közé, ha a csatlakozás sikerült. Itt a névben és a jelszóban is lehet vessző.

Sikeres csatlakozás után a saját hálózat kb. 1 perc múlva leáll; az oldal kiírja az új IP-címet. Amíg a saját hálózat fut, a TVCnet percenként újra megpróbálja a mentett hálózatokat, de csak akkor, ha éppen egy telefon sincs rácsatlakozva (a keresés közbeni csatornaváltás megszakítaná a telefon kapcsolatát).

A TVC programok (`PING`, `GET`, `TERM`, és a `WIFI` sikertelen csatlakozás után) WiFi nélkül kiírják, hogyan lehet telefonról beállítani.

### Fülek

- **Állapot:** WiFi (név, jelerősség, IP, csatorna), a jelerősség az utolsó 10 percben, és a modem számlálói: az utolsó kérés óta eltelt idő, a sebességmód, skew, kérések, ismétlések, rossz keretek, kereten kívüli byte-ok, a futó hálózati feladat (`LISTEN`-nél a port, és hogy vár-e, vagy melyik kliens kapcsolódott).
- **WiFi:** legfeljebb 3 mentett hálózat (bekapcsoláskor a legerősebb elérhetőre csatlakozik; ha egyik sem látszik, sorban kipróbálja őket, a rejtett hálózatok miatt), keresés, új hálózat.
- **Könyvjelzők:** rövid nevek hosszú címekhez, legfeljebb 16. Egy `GET` könyvjelzőt a `GET` parancs URL helyett is elfogad (a `GET` programban elég a nevét beírni), egy `TERM` könyvjelzőt az `OPEN` és az `ATD` `host:port` helyett (`ATDbbs`).
- **Programok:** a TVCnet fájltárolója. A **Feltöltés** gombbal (vagy a fájlokat odahúzva) kerülnek be a `.CAS` programok; a hosszú neveket 8.3-asra rövidíti, a nem TVC programot tartalmazó `.CAS` fájlt visszautasítja. Letöltés, törlés, és hogy a `LOAD` a menüt vagy közvetlenül egy programot indítson (legfeljebb 23 KB-osat).
- **Napló:** az utolsó 300 sor, másodpercenként frissül; **Szünet**, **Letöltés .txt**, **Törlés**.
- **Rendszer:** firmware verzió, partíció, frissítés a GitHub kiadásokból, pontos idő NTP-ről időzónával, a visszajelző LED beállítása, újraindítás, a WiFi elfelejtése, gyári visszaállítás.

### Frissítés a weboldalról

A v0.2.0-tól a firmware a weboldalról frissíthető, USB nélkül, a modul maradhat a TVC-ben. Internet kell hozzá.

1. Rendszer fül, Frissítés: a **Keresés** lekéri a [GitHub kiadásokat](https://github.com/Deybacsi/TVCnet/releases).
2. A listában azok a verziók vannak, amelyekhez van `-ota.bin` fájl. Ha van újabb a futónál, az lesz kiválasztva. A „(teszt)” jelűek próbakiadások, ezeket a lista sosem választja ki magától.
3. **Frissítés:** a TVCnet letölti és beírja a firmware-t (kb. 1,2 MB), közben a LED lilán villog, az oldal százalékot mutat. A végén újraindul, a beállítások (WiFi, könyvjelzők, LED, időzóna) megmaradnak.

Régebbi verzióra is vissza lehet állni, de csak a v0.2.0-ig: a régebbiekhez nincs `-ota.bin`, és más a partíciós táblájuk. Ha a letöltés megszakad vagy a fájl hibás, a régi firmware fut tovább. Ha az új firmware elindul, de rosszul működik, USB-n kell visszatölteni egy kész bin fájlt.

Az új kiadás így készül: a `vX.Y.Z` tag a commitra, utána `pio run` (a verziót a `git describe` adja). A `.pio/build/esp32s3zero/` mappából a `firmware.factory.bin` `tvcnet-esp32s3zero-vX.Y.Z.bin`, a `firmware.bin` `tvcnet-esp32s3zero-vX.Y.Z-ota.bin` néven kerül a kiadásba. Próbához a lista címe fordításkor átírható, például egy helyi szerverre: `PLATFORMIO_BUILD_FLAGS='-DTVCNET_OTA_API=\"http://192.168.0.10:8000/releases.json\"' pio run`.

### Visszajelző LED

A lap RGB LED-je (WS2812B, GPIO21) az állapotot mutatja:

| LED | Jelentés |
|---|---|
| rövid fehér villanás | indulás |
| zöld | csatlakozva |
| erősebb zöld | kommunikáció a TVC-vel (az utolsó kérés vagy válasz után még 0,5 s); a Rendszer fülön kikapcsolható |
| sárga, villog | csatlakozni próbál, vagy hálózatot keres |
| piros | nincs WiFi |
| két rövid piros villanás | hiba: rossz keret, sikertelen letöltés vagy kapcsolat, elutasított `GET` / `OPEN` |
| kék, lassan lüktet | beállító mód (a BOOT gomb 3 s-os nyomva tartása után is) |
| lila, villog | firmware frissítés |

A fényerő a Rendszer fülön állítható: ki, halvány (alapból), közepes, erős (0-255-ös skálán 6, 24, 80; kommunikáció alatt a zöld ennek háromszorosa: 18, 72, 240). A színsorrend is itt választható, mert laponként eltér: a klónokon GRB (ez az alap), az eredeti Waveshare lapon RGB. Ha a LED csatlakozva piros a zöld helyett, a másikat kell választani. A beállítás a modulban marad, a frissítés nem írja felül.

### Napló

A napló ugyanaz, ami az USB-n is megy, időbélyeggel (másodperc az indulás óta). Nyers szövegként: `curl http://tvcnet.local/log.txt`. A sorok:

- `TVC>` / `<TVC`: ép kérés és a rá adott válasz, a sebességmóddal; `bad frame`, `skipped XX`, `half frame dropped`: rossz keret, kereten kívüli byte, új kérés miatt eldobott félkész keret.
- `motor @t`: a motor vonal egy élcsomagja (kérés vagy zaj), miután elcsendesedett: élek száma, hossz, az első alacsony impulzus és a felismert mód (`-1`: nem váltott).
- `RX @t`: az UART-on kapott nyers byte-ok hexában, csomagonként legfeljebb 24.
- `TX @t`: egy kiküldött válasz a végén: félperiódusok száma, az első hossza, és meddig tartott.
- `WiFi: ...`: csatlakozás, bontás, a saját hálózat indulása és leállása; `Web: ...`: a weboldalon kért műveletek; `OTA: ...`: a kiadások listája és a frissítés.

Az `@t` mikroszekundum pontos; a sorok sorrendje nem mindig időrendi, ilyenkor az `@t` a mérvadó.

### JSON API

Az oldal ezeket használja; `curl`-lel is hívhatók. A `POST` paraméterei űrlapként mennek (`application/x-www-form-urlencoded`), kivéve a fájl feltöltését. A fájltárolót a Programok fül, a PCnet PC kliense (`pcnet --drive flash`) és például a `curl` is ezeken éri el (`curl -T JATEK.CAS http://tvcnet.local/api/file/`).

| Kérés | Hatás |
|---|---|
| `GET /api/id` | azonosító, PC-s programoknak: `{"device":"TVCnet","protocol":5,"firmware":"vX.Y.Z","listen":6464}`; a `device` mindig `TVCnet` |
| `GET /api/files` | a flash fájltárolója: `{"ok":1,"total":N,"free":N,"files":[{"n":"NÉV.CAS","s":méret},...]}`; `ok` 0: nincs fájlrendszer |
| `GET /api/file?name=NÉV` | egy fájl letöltése (404: nincs ilyen) |
| `PUT /api/file/NÉV` | feltöltés (a v0.4.1-től): a törzs a fájl byte-jai (nem űrlap); egy létezőt felülír. Akkor is megy, ha a TVC közben a TVCnet-tel beszél: a firmware a válaszok közötti szünetekben ír. 400: a név nem 8.3-as; 409: a TVC éppen magnóként tölt be, később újra; 413: nem fér el |
| `POST /api/load` `f` | mit indítson a `LOAD`: egy fájl neve, vagy üres: a menü (400: nincs ilyen, vagy 23 KB-nál nagyobb) |
| `POST /api/file/delete` `name` | fájl törlése (404: nincs ilyen; 409: mint fent) |
| `GET /api/status` | minden állapot egy JSON-ban (WiFi, keresés eredménye, modem, idő, könyvjelzők) |
| `GET /api/log`, `GET /log.txt` | a napló (`/log.txt?dl=1`: letöltésként) |
| `POST /api/scan` | hálózatok keresése, az eredmény a `/api/status`-ban |
| `POST /api/join` `ssid`, `pass` | csatlakozás próbája, siker esetén mentés |
| `POST /api/forget` `ssid` | egy mentett hálózat törlése |
| `POST /api/bookmark` `name`, `kind` (`GET` / `TERM`), `target` | könyvjelző mentése (azonos névvel felülírja) |
| `POST /api/bookmark/delete` `name` | könyvjelző törlése |
| `POST /api/tz` `tz` | időzóna |
| `POST /api/led` `b` (0-3), `a` (0 / 1), `o` (0: GRB, 1: RGB; elhagyva nem változik) | LED fényerő, kommunikáció jelzése, színsorrend |
| `POST /api/log/clear`, `/api/reboot`, `/api/forget-all`, `/api/factory` | napló törlése, újraindítás, minden hálózat törlése, gyári visszaállítás |

A TVCnet mDNS-ben `_tvcnet._tcp` szolgáltatásként is hirdeti magát (a 80-as porton, TXT: `protocol`, `listen`), így a PC-s programok a hálózaton keresve is megtalálják.

A weboldal forrása az `esp32s3/web/index.html`; fordításkor a `tools/prebuild.py` gzip-eli és a firmware-be teszi, a verziót pedig a `git describe`-ból veszi.
