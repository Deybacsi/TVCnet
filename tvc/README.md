# TVC oldali programok

Z80 programok a TVC-re, [sjasmplus](https://github.com/z00m128/sjasmplus)-szal fordíthatók. A TVCnet a jobb oldali magnó aljzatban van, a TVC hátulját nézve (CH13, 05h b6); alapból 2400 baud és T = 250 µs, gyorsabban a `tn_speed`-del; a protokoll: [PROTOKOLL.md](../PROTOKOLL.md).

| Fájl | Tartalom |
|---|---|
| `tvcnet.inc` | a kérés-válasz rutinok: `tn_cmd` (A = parancs, HL = adat, B = hossz; vissza: A = állapot, CY = 8 próba után sincs jó válasz, a válaszkeret a `tn_reply`-ban: LEN, CTRL, adat, CHK). A váltakozó bitet és az ismétlést is intézi. A sebességet a `tn_speed` byte adja meg (0, 1 vagy 2, alapból 0; [PROTOKOLL.md](../PROTOKOLL.md#sebességmódok)). |
| `boot.asm` | a betöltő, amit a TVCnet a `LOAD`-ra magnóként lejátszik: lekéri a LOAD célját (alapból a menüt), és úgy indítja el, mint a ROM LOAD-ja. Fordítás: `sjasmplus boot.asm`, utána `python3 make_cas.py boot.bin BOOT.CAS`; a helye a firmware-ben `esp32s3/programs/` ([leírás](../esp32s3/programs/README.md)). `-DTEST`: a freeTVC-s teszt helyi szervere (8085-ös port). |
| `make_cas.py` | egy 19EFh-ra töltődő programból AUTORUN-os CAS fájl |
| `common.inc` | a tesztek közös része: napló 7000h-tól, a napló vége 6FF0h-n, a sikertelen kérések száma 6FF2h-n |
| `ping.asm` | `PING` és `ECHO`; a napló: minden válasz állapota, hossza és adata |
| `get.asm` | `GET` egy URL-re, aztán `NEXT` a végéig; a napló a letöltött tartalom, az utolsó állapot 6FF4h-n |
| `tcp.asm` | `OPEN` egy echo szerverre, `SEND`, `NEXT`, amíg minden vissza nem jött, `CLOSE`; az állapotok 6FF8h-tól, a napló a visszakapott adat |
| `basic/` | TVC BASIC példák (`PING`, `WIFI`, `GET`, `TERM`) listaként és CAS fájlként, egy kis gépi kódú segédrutinnal; leírás: [basic/README.md](basic/README.md) |
| `hayes.asm` | egy Hayes munkamenet `TERM`-mel, egy forgatókönyv alapján (`ATE0`, `ATI4`, `ATDT`, `+++`, `ATO`, `ATH`, `AT&G`, egy elutasított kapcsolat, `ATV0`); a napló minden, amit a TVCnet kiírt |

- Fordítás: `sjasmplus --sym=ping.sym ping.asm`; a kimenet `ping.bin`, a betöltési cím 5000h.
- A programok DI-vel futnak, és a `done` címkén álló végtelen ciklusban állnak meg.
- A címek (`127.0.0.1:8765` HTTP, `127.0.0.1:8766` TCP echo) a tesztkörnyezethez valók; valódi géphez a programban kell átírni őket.
- A `tvcnet.inc` időzítése 3,125 MHz-re és a nem videó RAM-ban futó kódra van számolva. A `tn_cmd` minden hívásakor a `tn_speed` szerint beírja a kódba a bitidőt és a vevő ablakait (önmódosító kód).
- A vevő minden félperiódust külön figyelő ciklusban mér (35 órajel egy figyelés). Az él után az első ablak a rövid (1-es), a második a hosszú (0-s) félperiódus; ha egyikben sem jön él, vége a keretnek. Ezután ellenőrzi a hosszt (LEN + 3 byte) és az összeget. A 6Ah jelölő előtt elvesztett él után elölről kezdi az élkeresést (a bemenet az előtag alatt áll be), legfeljebb 256-szor.
- Sikertelen próba után a `tn_cmd` 10 ms csendet vár a bemeneten, és csak utána ismétel.
- freeTVC-ben a `tools/tvcnet/run_checks.sh` mind a négyet lefuttatja helyi HTTP és TCP echo szerver ellen, és ellenőrzi a naplókat. A szkript a TVCnet-et a bal oldali aljzatba teszi (`--tvcnet`); ezekhez a programokhoz `--tvcnet ch13` kell.
