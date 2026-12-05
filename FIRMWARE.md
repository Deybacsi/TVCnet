# A firmware feltöltése

A modult **húzd ki a TVC-ből (!)**, és dugd a PC-be USB-C kábellel. Utána két út van: a kész bin fájl feltöltése, vagy a fordítás PlatformIO-val.

**NE legyen egyszerre bedugva az USB-be és a TVC-be!**

## Kész bin fájl

A [Releases](https://github.com/Deybacsi/TVCnet/releases) oldalon minden kiadáshoz van egy `tvcnet-esp32s3zero-vX.Y.Z.bin` fájl. Ez egyetlen kép: a bootloader, a partíciós tábla és a firmware együtt, a `0x0` címre kell írni.

Böngészőből, telepítés nélkül (Chrome vagy Edge kell, a Firefox nem tud soros portot):

1. Nyisd meg az [esptool-js](https://espressif.github.io/esptool-js/) oldalt.
2. **Connect**, és válaszd ki a lap soros portját (Linuxon `ttyACM0`, Windowson egy `COM` port).
3. A **Flash Address** legyen `0x0`, a fájl a letöltött `.bin`.
4. **Program**, a végén húzd ki és dugd vissza a lapot.

Parancssorból, [esptool](https://docs.espressif.com/projects/esptool/)-lal (Python kell hozzá):

```sh
pip install esptool
esptool --chip esp32s3 write-flash 0x0 tvcnet-esp32s3zero-v0.1.0.bin
```

Tudnivalók:

- Ha a lap nem kapcsolódik, tartsd nyomva a BOOT gombot, miközben bedugod az USB-t, és próbáld újra.
- A kép a mentett WiFi-beállítást is törli, feltöltés után a `WIFI` programot újra le kell futtatni.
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
- A PlatformIO csak a firmware-t írja újra, a mentett WiFi-beállítás megmarad.
- Indulás után a soros naplóban (115200 baud) megjelenik a `TVCnet ready` sor.
- A napló utána minden kérést és választ mutat.

## Weboldal

Ha a modul csatlakozott a WiFi-hez, böngészőből is elérhető, akkor is, ha a TVC-be van dugva:

- `http://tvcnet.local` (mDNS; iPhone-on és a legtöbb asztali gépen megy, Androidon a rendszerverziótól függ),
- `http://tvcnet` (ha a router DNS-e ismeri a DHCP-neveket),
- vagy az IP-címén, amit a `PING` program kiír.

Oldalak:

- `/`: állapot (fordítás ideje, WiFi, az utolsó kérés sebességmódja, skew, számlálók), 2 másodpercenként frissül.
- `/log`: az utolsó 300 naplósor, másodpercenként frissül; a **Törlés** gomb kiüríti.
- `/log.txt`: ugyanez nyers szövegként, pl. `curl http://tvcnet.local/log.txt`.

A napló ugyanaz, ami az USB-n is megy, időbélyeggel (másodperc az indulás óta). A sorok:

- `TVC>` / `<TVC`: ép kérés és a rá adott válasz, a sebességmóddal; `bad frame`, `skipped XX`, `half frame dropped`: rossz keret, kereten kívüli byte, új kérés miatt eldobott félkész keret.
- `motor @t`: a motor vonal egy élcsomagja (kérés vagy zaj), miután elcsendesedett: élek száma, hossz, az első alacsony impulzus és a felismert mód (`-1`: nem váltott).
- `RX @t`: az UART-on kapott nyers byte-ok hexában, csomagonként legfeljebb 24.
- `TX @t`: egy kiküldött válasz a végén: félperiódusok száma, az első hossza, és meddig tartott.
- A WiFi csatlakozás és bontás.

Az `@t` mikroszekundum pontos; a sorok sorrendje nem mindig időrendi, ilyenkor az `@t` a mérvadó.
