# TVCnet: összeszerelés

A TVCnet egy kis ESP32-S3 modul. A TVC magnó aljzatába dugva WiFi-t ad a gépnek. A TVC a magnó vonalain beszélget vele: a motorvezérlő lábon küldi a kérést, és a magnó bemenetén kapja a választ. Hogy mi megy a vonalakon, azt a [PROTOKOLL.md](PROTOKOLL.md) írja le.

A gépet nem kell megbontani. Elég egy DIN dugó, egy ESP modul és két ellenállás.

## Alkatrészek

| Alkatrész | Mire kell |
|---|---|
| [ESP32-S3-Zero](https://www.waveshare.com/esp32-s3-zero.htm) (Waveshare vagy klón; ESP32-S3FH4R2, 4 MB flash) | a modul maga; a firmware erre a lapra készült |
| 5 pólusú, 180°-os DIN dugó (apa) | a TVC magnó aljzata ilyen; a 240°-os 5 pólusú dugó nem illik bele |
| 4,7 kΩ ellenállás | felhúzó ellenállás a motor vonalon |
| 1 kΩ ellenállás | védő ellenállás a magnó bemenet felé |
| Schottky dióda (1N5819 vagy SS14), opcionális | csak akkor kell, ha a modul egyszerre lesz a TVC-ben és USB-n (lásd: Táp) |
| vezeték, kis doboz | a modul nem fér el a dugóházban: dugó, 5-10 cm kábel, a modul egy kis dobozban |

## Bekötés

![Kapcsolási rajz: TVC, magnó DIN aljzat, ESP32-S3-Zero](kepek/kapcsolasi-rajz.png)

![A magnó DIN csatlakozó lábkiosztása: az aljzatba nézve és a dugó tüskéi felől](kepek/din-labkiosztas.png)

| DIN láb | Jel a TVC-n | ESP32-S3-Zero | Közte |
|---|---|---|---|
| 5 | motorvezérlés (a TVC küld) | GPIO1 | 4,7 kΩ a GPIO1 és a 3V3 tüske közé |
| 3 | magnó bemenet (a TVC fogad) | GPIO2 | 1 kΩ sorosan |
| 4 | +5 V | 5V | opcionális dióda, anód a DIN felé |
| 2 | föld | GND | |
| 1 | magnó kimenet | - | nincs bekötve |

#### Mit miért:

- **Motor vonal (5-ös láb):** a TVC egy tranzisztorral kapcsolja a magnó motorját (75451, nyitott kollektor). Ez a tranzisztor a vonalat csak a földre tudja húzni, magas szintet nem ad. A 4,7 kΩ húzza fel a vonalat, így a GPIO1 tiszta 0 / 3,3 V-os jelet kap.
- **A felhúzás a 3V3 tüskére menjen, ne az 5V-ra!** Az ESP32-S3 lábai nem bírják az 5 V-ot.
- **Magnó bemenet (3-as láb):** a GPIO2 közvetlenül hajtja a TVC bemenetét. Az 1 kΩ csak védelem: áramot korlátoz, ha valami rossz helyre kerül (rövidzár, bekötési hiba, a másik aljzatba dugott magnó).
- **1-es láb:** ezen a TVC a magnónak küldene hangot. A TVCnet nem használja.

### Miért a motor láb, és nem a magnó kimenet?

- **A magnó kimenet (1-es láb) hangjelnek készült.** Minden `OUT (50h)` egyet billent egy flip-flopon, a jel osztón (12 kΩ / 1 kΩ) és szűrőn (47 nF, kb. 3,7 kHz) át jut a lábra. A lábon kb. 0,4 V-os, lekerekített jel van.
- **Ezt az ESP közvetlenül nem tudja olvasni:** erősítő vagy komparátor kellene elé (tranzisztor vagy műveleti erősítő, plusz alkatrészek). A szűrő a sebességet is korlátozza, és mivel a kimenetet csak billenteni lehet, élekkel kódolt jel kellene.
- **A motor láb ezzel szemben egy kapcsoló** (75451, nyitott kollektor), közte és a láb között nincs alkatrész. Egy felhúzó ellenállással tiszta 0 / 3,3 V-os logikai jel lesz belőle, gyorsan.
- **A motor bit szintet tart**, ezért a TVC sima soros (UART) jelet küldhet rajta, amit az ESP hardveres UART-ja magától vesz.
- Lényeges szempont volt, hogy minél kevesebb alkatrészből álljon a dolog, tekintve a nagyon limitált elektronikai és forrasztási ismereteimet ;) 

## Táp

- A TVCnet a TVC-ről kapja a tápot a 4-es lábon. WiFi forgalom közben kb. 350 mA-t vesz fel, üresjáratban kb. 40-100 mA-t.
- **Ne legyen egyszerre a TVC-ben és USB-n!** A modul 5V tüskéje a lapon közvetlenül az USB-C aljzat tápjára megy, dióda nélkül. Ha a modul a TVC-ben van, és közben a PC-hez is csatlakozik, a két gép 5 V-os tápja összekötődik.
- Firmware feltöltéshez ([FIRMWARE.md](FIRMWARE.md)) húzd ki a TVC-ből, és csak utána dugd a PC-be.
- Ha mégis kell mindkettő (pl. a soros naplót akarod nézni, miközben a TVC használja), tegyél Schottky diódát a 4-es láb és az 5V tüske közé. Az anódja legyen a DIN felé, a csíkos vége az ESP felé. Így a PC nem táplál vissza a TVC-be. A diódán kb. 0,3-0,4 V esik, ez nem gond.

## Első próba

1. **Húzd ki a TVC-ből!!**
2. Töltsd fel a firmware-t USB-n (lásd [FIRMWARE.md](FIRMWARE.md)), aztán **húzd ki a PC-ből**.
3. Kapcsold ki a TVC-t, és dugd a TVCnet-et a **jobb oldali magnó aljzatba, a TVC hátulját nézve**.
   A `tvc/` mappa példái mind a jobb oldali aljzatot használják (05h b6). A ROM `LOAD` parancsa is ennek az aljzatnak a motorját kapcsolja.
4. A másik aljzatban ne legyen magnó: a két aljzat bemenete közös, egy lejátszó magnó jele összekeveredne a TVCnet válaszával.
5. Kapcsold be a TVC-t, és töltsd be a `tvc/basic/` mappából a `PING` programot. Ha kiírja a protokoll verzióját, a bekötés jó.
6. Utána a `WIFI` programmal add meg a WiFi hálózat nevét és jelszavát. A TVCnet elmenti ezeket, és bekapcsoláskor magától csatlakozik. A hálózat nevében nem lehet vessző, mert a `WIFI` parancs az első vesszőnél választja el a nevet a jelszótól. A jelszóban lehet vessző.

Az USB soros naplóban (115200 baud) minden kérés és válasz látszik. Ezt csak diódával szerelt modulon nézheted a TVC-n. Dióda nélkül ne dugd egyszerre a TVC-be és USB-re!
