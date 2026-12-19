<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 The RadioFoundry Authors -->
<!-- Copyright (c) 2026 Furkan Esmeyar TA1XF -->

# RadioFoundry-TR

[English](README.md) | **Türkçe**

**RadioFoundry-TR**, DMR telsizler için açık kaynak yazılım olan [RadioFoundry](https://github.com/RadioFoundry/RadioFoundry)
tabanlı bir sürümdür. Türkçe arayüz, OpenStreetMap görünümlü harita, haritada APRS istasyonları, bant tarayıcı
(spektrum + şelale), renkli SSTV alma ve menü ikonları ekler. Baofeng DM-1701 üzerinde geliştirildi ve denendi.

Bakımcı: **Furkan Esmeyar TA1XF**. RadioFoundry'nin resmi bir sürümü değildir; hatalar ve öneriler için bu
deponun **Issues** bölümünü kullanın. Eklenen özellikler ana projeye de katkı olarak önerilmektedir.

<table>
<tr>
<td align="center" width="33%"><img src="docs/fork/map-kesan-1km.png" width="256" alt="Harita (telsizde)"><br><sub>Harita (telsizde)</sub></td>
<td align="center" width="33%"><img src="docs/fork/sstv-radio.png" width="256" alt="SSTV resmi (telsizde)"><br><sub>SSTV resmi (telsizde)</sub></td>
<td align="center" width="33%"><img src="docs/fork/scope-1.png" width="256" alt="Bant tarayıcı (telsizde)"><br><sub>Bant tarayıcı (telsizde)</sub></td>
</tr>
</table>

Tüm ekran görüntüleri: [Ekran görüntüleri](#ekran-görüntüleri).

## Neler eklendi?

| Özellik | Açıklama | Belge |
|---|---|---|
| **Türkçe arayüz** | Telsizdeki 1.267 metnin tamamı Türkçe. Ğ, ğ, İ, ı, Ş, ş harfleri yazı tiplerinin kendi harflerinden üretilerek tüm boyutlarda çiziliyor (ISO 8859-9). Kanal adlarında da Türkçe harf kullanılabilir | [translating.md](docs/dev/translating.md) |
| **Harita** (Araçlar > Harita) | Kendi bölgenizin haritası; yollar, sokaklar, göller, parklar, kıyılar, il sınırları ve yer adları OpenStreetMap renkleriyle. Ölçek çubuğu, konum noktası, yakınlaştırma ve kaydırma | [map.md](docs/spec/map.md) |
| **Haritada konum takibi** | GPS'li telsizde harita açıkken konumunuz hareket ettikçe harita onu izler. Kaydırınca takip durur, 5 yeniden başlatır | [map.md](docs/spec/map.md) |
| **Haritada konum kaydetme** | Haritada **5'e uzun basın**: ekranın ortası sabit konum olur. GPS'siz telsizde konumu haritadan ayarlamanın en kolay yolu | [map.md](docs/spec/map.md) |
| **Haritada APRS** | Duyulan istasyonlar sembollerine göre ikonlarla (araba, kamyon, ev, röle kulesi, iGate, hava istasyonu...). `#` ile istasyonlar arasında gezinme, uzaklık ve yön, `OK` ile istasyon sayfası; istasyon sayfasında "Haritada göster" | [map.md](docs/spec/map.md) |
| **SSTV alma** (Araçlar > SSTV) | Herhangi bir FM kanalında Robot 36/72, Martin M1/M2, Scottie S1/S2/DX ve PD 50/90/120/180 resimlerini renkli gösterir. Uydu sayfasında 5'e basınca ISS gibi bir uydudan gelen SSTV Doppler düzeltmesiyle açılır. Son resim `tools/rfsstv.py save resim.png` ile bilgisayara alınır | [sstv.md](docs/spec/sstv.md) |
| **Bant tarayıcı** (Araçlar > Tarayıcı) | 100 kHz–10 MHz genişlikte spektrum ve aşağı akan şelale; en güçlü sinyali ortalama ve `OK` ile dinleme. Yalnızca ekran açıkken çalışır | [scope.md](docs/spec/scope.md) |
| **Saat** (Ayarlar > Konum > Saat) | Telsizin gerçek zaman saati UTC'yi tutar; DM-1701'de telsiz kapalıyken de çalışır. Bilgisayardan `tools/rfclock.py set` ile ya da elle ayarlanır; saat dilimi ve yerel saat. GPS'siz telsizde uydu geçişleri için gerekir (sabit konumun yeni **Yükseklik** satırını da doldurun) | [clock.md](docs/spec/clock.md) |
| **Kanal silme, APRS yorumu, simgesi ve DMR hedefi** | Telsizden kanal silme (bölge listesinde kanalda `#` → 7), APRS yorumunu yazma, ikonlu 14 simgeden APRS simgesini seçme ve DMR APRS hedef ID'sini girme (Ayarlar > APRS > Yorum, Simge, DMR hedefi; Türkiye BrandMeister için 286999) | [ui.md](docs/spec/ui.md), [aprs.md](docs/spec/aprs.md) |
| **Menü ikonları** | Ana menü, Araçlar ve Ayarlar'da 8x8 ikonlar | [ui.md](docs/spec/ui.md) |
| **Çift izlemede P25/NXDN** | Panellerde arayan ünite ve konuşma grubu | [radio-features.md](docs/spec/radio-features.md) |

Her özellik ayrı bir derleme anahtarıyla gelir (`CONFIG_LANG_TR`, `CONFIG_MAP`, `CONFIG_SCOPE`, `CONFIG_SSTV`); DM-1701 için
hepsi açıktır ve telsiz Türkçe başlar. Yer açmak için DM-1701 sürümünde DMR trunking (`CONFIG_DMR_TRUNK`) kapalıdır. Kod RadioFoundry'nin "tek kod, çok telsiz" kurallarına göre yazıldı: başka
telsizlerde de derlenebilir, ancak yalnızca DM-1701'de denendi.

## Ekran görüntüleri

<table>
<tr><th colspan="3" align="left">Harita</th></tr>
<tr>
<td align="center" width="33%"><img src="docs/fork/map-kesan-5km.png" width="256" alt="Keşan, 5 km ölçek"><br><sub>Keşan, 5 km ölçek</sub></td>
<td align="center" width="33%"><img src="docs/fork/map-kesan-1km.png" width="256" alt="Keşan, 1 km (telsizde)"><br><sub>Keşan, 1 km (telsizde)</sub></td>
<td align="center" width="33%"><img src="docs/fork/map-kesan-streets.png" width="256" alt="Sokaklar, 500 m (telsizde)"><br><sub>Sokaklar, 500 m (telsizde)</sub></td>
</tr>
<tr><th colspan="3" align="left">Haritada APRS</th></tr>
<tr>
<td align="center" width="33%"><img src="docs/fork/map-aprs.png" width="256" alt="Duyulan istasyonlar"><br><sub>Duyulan istasyonlar</sub></td>
<td align="center" width="33%"><img src="docs/fork/map-aprs-focus.png" width="256" alt="# ile istasyon seçme"><br><sub><code>#</code> ile istasyon seçme</sub></td>
<td align="center" width="33%"><img src="docs/fork/map-aprs-station.png" width="256" alt="İstasyon sayfası"><br><sub>İstasyon sayfası</sub></td>
</tr>
<tr>
<td align="center" width="33%"><img src="docs/fork/map-aprs-icons.png" width="256" alt="Sembole göre ikonlar"><br><sub>Sembole göre ikonlar</sub></td>
<td align="center" width="33%"><img src="docs/fork/map-set-position.png" width="256" alt="5'e uzun basma: sabit konum"><br><sub>5'e uzun basma: sabit konum</sub></td>
<td align="center" width="33%"><img src="docs/fork/fixed-altitude.png" width="256" alt="Yükseklikli sabit konum (telsizde)"><br><sub>Yükseklikli sabit konum (telsizde)</sub></td>
</tr>
<tr><th colspan="3" align="left">SSTV</th></tr>
<tr>
<td align="center" width="33%"><img src="docs/fork/sstv-waiting.png" width="256" alt="Resim bekleniyor"><br><sub>Resim bekleniyor</sub></td>
<td align="center" width="33%"><img src="docs/fork/sstv-radio.png" width="256" alt="Alınan resim (telsizde)"><br><sub>Alınan resim (telsizde)</sub></td>
<td align="center" width="33%"><img src="docs/fork/sstv-saved.png" width="256" alt="Bilgisayara aktarılan resim"><br><sub>Bilgisayara aktarılan resim</sub></td>
</tr>
<tr><th colspan="3" align="left">Bant tarayıcı ve saat</th></tr>
<tr>
<td align="center" width="33%"><img src="docs/fork/scope-1.png" width="256" alt="Spektrum ve şelale (telsizde)"><br><sub>Spektrum ve şelale (telsizde)</sub></td>
<td align="center" width="33%"><img src="docs/fork/scope-2.png" width="256" alt="En güçlü sinyal (telsizde)"><br><sub>En güçlü sinyal (telsizde)</sub></td>
<td align="center" width="33%"><img src="docs/fork/clock.png" width="256" alt="Saat (telsizde)"><br><sub>Saat (telsizde)</sub></td>
</tr>
<tr><th colspan="3" align="left">APRS ayarları</th></tr>
<tr>
<td align="center" width="33%"><img src="docs/fork/aprs-comment.png" width="256" alt="APRS yorumu (telsizde)"><br><sub>APRS yorumu (telsizde)</sub></td>
<td align="center" width="33%"><img src="docs/fork/aprs-symbol.png" width="256" alt="APRS simgesi (telsizde)"><br><sub>APRS simgesi (telsizde)</sub></td>
<td align="center" width="33%"><img src="docs/fork/aprs-dmr-destination.png" width="256" alt="DMR hedefi (telsizde)"><br><sub>DMR hedefi (telsizde)</sub></td>
</tr>
<tr><th colspan="3" align="left">Menüler</th></tr>
<tr>
<td align="center" width="33%"><img src="docs/fork/menu-main.png" width="256" alt="Ana menü"><br><sub>Ana menü</sub></td>
<td align="center" width="33%"><img src="docs/fork/menu-tools.png" width="256" alt="Araçlar"><br><sub>Araçlar</sub></td>
<td align="center" width="33%"><img src="docs/fork/menu-settings.png" width="256" alt="Ayarlar"><br><sub>Ayarlar</sub></td>
</tr>
<tr><th colspan="3" align="left">Diğer</th></tr>
<tr>
<td align="center" width="33%"><img src="docs/fork/channel-delete.png" width="256" alt="Kanal silme (telsizde)"><br><sub>Kanal silme (telsizde)</sub></td>
<td align="center" width="33%"><img src="docs/fork/dual-p25.png" width="256" alt="Çift izlemede P25"><br><sub>Çift izlemede P25</sub></td>
<td align="center" width="33%"><img src="docs/fork/dual-nxdn.png" width="256" alt="Çift izlemede NXDN"><br><sub>Çift izlemede NXDN</sub></td>
</tr>
</table>

## Kurulum

> **Önemli:** RadioFoundry'nin web sitesindeki yükleyici veya Codeplug Editor'ün **"Update Firmware"** düğmesi
> telsize resmi RadioFoundry sürümünü yükler; bu sürümdeki eklemeler silinir (codeplug'ınız kalır). Codeplug
> Editor'ü kanal düzenlemek için kullanmaya devam edebilirsiniz; yalnızca o düğmeye basmayın.

Gerekenler: telsizin orijinal yazılım dosyası (Baofeng `DM-1701(CSV)-V02.06.bin` gibi; bootloader anahtarı ve DMR
ses codec'i buradan alınır, dosya bu depoda yoktur) ve USB kablosu.

### 1. Yazılımı alın

**Hazır dosya:** **Releases** bölümündeki `rfoundry_dm1701.bin`.

**Ya da derleyin** (macOS/Linux, [Arm GNU Toolchain 13.3](https://developer.arm.com/downloads/-/arm-gnu-toolchain-downloads)):

```
git clone https://github.com/furkanesmeyar/RadioFoundry-TR.git
cd RadioFoundry-TR
git submodule update --init
make BOARD=dm1701          # build/dm1701/rfoundry_dm1701.bin
```

### 2. Telsize yükleyin

```
python3 -m venv .venv && .venv/bin/pip install pyusb libusb-package pyserial certifi
cd tools/rfoundry
../../.venv/bin/python -m rfoundry flash ../../build/dm1701/rfoundry_dm1701.bin --board dm1701 --stock "DM-1701(CSV)-V02.06.bin"
```

Araç sizden telsizi bootloader moduna almanızı ister: telsizi kapatın, kabloyu takın, **PTT ve SK1'e** (PTT'nin
üstündeki yan tuş) basılı tutarak ses düğmesiyle açın (ekran karanlık kalır) ve tuşları bırakın. Telsizde zaten
RadioFoundry çalışıyorsa araç codec'i telsizden okuyup yedekler ve ona dokunmaz. Ayrıntılar:
[installing](docs/user/02-installing.md).

## Kendi bölgenizin haritasını ekleyin

Harita, bilgisayarda hazırlanıp telsizin veri flash'ındaki 768 KB'lık harita alanına yüklenen bir **paket**tir
(`.rfmap`). Paket OpenStreetMap ve/veya Natural Earth verisinden `tools/mapbuild.py` ile üretilir, `tools/rfmap.py`
ile yüklenir. Codeplug'a, kişi listesine ve ayarlara dokunmaz.

### 1. Bölgenizin OpenStreetMap verisini indirin

Bölgenizin sınırlarını (güney, batı, kuzey, doğu) belirleyin. Örnek: Keşan ve çevresi için `40.55,26.30,41.05,27.05`.
Aşağıdaki sorguyu [overpass-turbo.eu](https://overpass-turbo.eu) sitesinde çalıştırıp **Dışa aktar > ham veri
(raw OSM data, JSON)** ile kaydedin ya da `curl` ile indirin:

```
[out:json][timeout:240];
(
  way["highway"~"^(motorway|motorway_link|trunk|trunk_link|primary|primary_link|secondary|secondary_link|tertiary|tertiary_link|residential|unclassified|living_street)$"](GUNEY,BATI,KUZEY,DOGU);
  way["natural"="water"](GUNEY,BATI,KUZEY,DOGU);
  way["natural"="coastline"](GUNEY,BATI,KUZEY,DOGU);
  way["waterway"~"^(river|canal)$"](GUNEY,BATI,KUZEY,DOGU);
  way["leisure"="park"](GUNEY,BATI,KUZEY,DOGU);
  way["landuse"~"^(forest|grass|recreation_ground|cemetery)$"](GUNEY,BATI,KUZEY,DOGU);
  way["natural"="wood"](GUNEY,BATI,KUZEY,DOGU);
  node["place"~"^(city|town|village|suburb|neighbourhood|quarter)$"](GUNEY,BATI,KUZEY,DOGU);
);
out geom;
```

```
curl -s --data-urlencode "data@sorgu.txt" https://overpass-api.de/api/interpreter -o osm/bolgem.json
```

İsterseniz ülke geneli için [Natural Earth](https://www.naturalearthdata.com) katmanlarını da ekleyebilirsiniz
(kara, göller, nehirler, il ve ülke sınırları, ana yollar, şehirler; GeoJSON:
[natural-earth-vector/geojson](https://github.com/nvkelso/natural-earth-vector/tree/master/geojson)).

### 2. Tarif dosyasını yazın

`bolgem.json` (yollar tarif dosyasına göredir). `bbox` boylam/enlem sırasıyla **batı, güney, doğu, kuzey**'dir:

```json
{
  "name": "Bölgem",
  "bbox": [26.30, 40.55, 27.05, 41.05],
  "center": [26.633, 40.856],
  "zoom": 12,
  "attribution": "osm",
  "levels": [
    { "zoom": 10, "tolerance": 1.0, "layers": [
      { "src": "osm/bolgem.json", "kind": "osm_land" },
      { "src": "osm/bolgem.json", "kind": "osm",
        "highways": ["motorway", "motorway_link", "trunk", "trunk_link", "primary", "primary_link",
                     "secondary", "secondary_link", "tertiary"] } ] },
    { "zoom": 13, "tolerance": 0.8, "layers": [
      { "src": "osm/bolgem.json", "kind": "osm_land" },
      { "src": "osm/bolgem.json", "kind": "osm" } ] }
  ]
}
```

- `osm_land`: kıyı şeridinden kara alanını üretir (denize kıyısı olmayan bölgede tüm kutu kara sayılır).
- `osm`: yolları, suları, parkları, ormanları ve yer adlarını OSM etiketlerine göre ayırır.
- Daha fazla seviye: ülke geneli için Natural Earth katmanlarıyla `zoom` 4, 6, 8 seviyeleri ekleyin. Tam örnek ve
  tüm alanlar: `tools/mapbuild.py` dosyasının başı ve [map.md](docs/spec/map.md).

### 3. Paketi üretin ve boyutunu kontrol edin

```
python3 tools/mapbuild.py bolgem.json bolgem.rfmap
python3 tools/mapbuild.py --info bolgem.rfmap
```

Paket **768 KB'tan küçük** olmalı. Büyükse alanı küçültün, sokak seviyesini (`zoom` 13) daha küçük bir `bbox` ile
sınırlayın ya da `tolerance` değerini artırın. Örnek: Keşan ve çevresi (60x55 km, sokaklar dahil) 380 KB.

### 4. Telsize yükleyin

Telsiz açık ve USB'ye bağlıyken:

```
.venv/bin/python tools/rfmap.py load bolgem.rfmap --port /dev/cu.usbmodemXXXX
.venv/bin/python tools/rfmap.py info --port /dev/cu.usbmodemXXXX
```

Yükleme birkaç on saniye sürer; yarıda kesilirse eski paket silinmiş, yenisi geçersiz olur (yeniden yükleyin).

### 5. Telsizde kullanın

**Araçlar > Harita**: Yukarı/Aşağı veya düğme yakınlaştırır, 2/4/6/8 kaydırır, 5 konumunuza döner, **5'e uzun
basmak ekranın ortasını sabit konum yapar**, 0 tüm haritayı gösterir. GPS konumu varsa harita siz hareket ettikçe
konumunuzu ortada tutar; kaydırınca takip durur, 5 yeniden başlatır. APRS istasyonları için `#`, `OK` ve `7`
(katmanı gizle/göster).

## Bant tarayıcı

**Araçlar > Tarayıcı**: Yukarı/Aşağı genişlik (100 kHz–10 MHz), 4/6 kaydırma, 5 en güçlü sinyali ortalar, `OK` o
frekansı VFO'da dinler, Geri kapatır. Tarayıcı açıkken telsiz normal dinleme yapmaz (tek alıcı); çıkınca kaldığı
yerden devam eder. PTT'ye basmak tarayıcıyı kapatır ve kanalda gönderim yapar. Gerçek bir SDR değildir: alıcı
frekanstan frekansa atlayıp sinyal gücünü ölçer (nokta başına 4 ms).

## SSTV alma

**Araçlar > SSTV**: Telsizi bir FM kanalına (ya da VFO'da bir FM frekansına) alın ve ekranı açık bırakın. Resim
geldiğinde mod adı ve ilerleme yüzdesiyle satır satır çizilir; son resim ekranda kalır, 0 siler. Resim telsizin
belleğinde tutulur ve kapatınca ya da yeni resim gelince silinir.

- **Uydu (ISS):** Araçlar > Uydu'da uyduyu seçip 5'e basın. SSTV ekranı takip açıkken açılır ve Doppler kaymasını
  ekranda gösterir.
- **Bilgisayara aktarma:** Telsiz USB'ye bağlıyken `python3 tools/rfsstv.py save resim.png --scale 4` son resmi PNG
  olarak kaydeder; `python3 tools/rfsstv.py watch klasor/` her yeni resmi kendiliğinden kaydeder.
- **Deneme:** `python3 tools/sstvgen.py --image resim.png --mode martin1 test.wav` bir resimden SSTV sesi üretir.

## GPS'siz uydu takibi

Uydu listesi (Araçlar > Uydu) için üç şey gerekir:

1. **TLE verisi:** `tools/satellite_tle.py sync` ya da RadioFoundry sitesindeki Satellite TLE Update sayfası.
2. **Konum ve yükseklik:** Ayarlar > Konum > Sabit konum: enlem, boylam ve **yükseklik** (metre).
3. **Saat:** telsiz USB'ye bağlıyken `python3 tools/rfclock.py set` saati bilgisayardan alır. Ya da Ayarlar > Konum >
   Saat'te tarih (`YYYYAAGG`) ve saati (`SSDD`) UTC olarak girin. Saat dilimi (Türkiye: UTC+3) yalnızca yerel saati
   değiştirir. DM-1701'in saati telsiz kapalıyken de çalışır, bir kez ayarlamak yeter.

## Lisanslar

- Kod: **MIT** ([LICENSE](LICENSE)). RadioFoundry'nin telif bildirimleri korunmuştur ([AUTHORS](AUTHORS),
  [CONTRIBUTORS](CONTRIBUTORS)); bu sürümdeki değişikliklerin telifi Furkan Esmeyar TA1XF'e aittir ve aynı MIT
  lisansıyla paylaşılır. Ayrıntılar: [FORKING.md](FORKING.md).
- Yazı tipleri: Spleen (BSD-2-Clause), JetBrains Mono (OFL-1.1); Türkçe harfler bunlardan türetilmiştir ve aynı
  lisansları taşır ([LICENSES/](LICENSES/)).
- Harita verisi: **© OpenStreetMap katkıcıları**, [ODbL](https://opendatacommons.org/licenses/odbl/) lisanslı.
  OSM verisi içeren bir `.rfmap` paketini paylaşırsanız bu atfı yapın ve paketi ODbL ile paylaşın. Natural Earth
  verisi kamu malıdır. Bu depoda harita paketi bulunmaz; herkes kendi paketini üretir.
- DMR ses codec'i (AMBE+2) bu depoda ve yazılım dosyalarında **yoktur**; telsizin kendi orijinal yazılımından alınır.
- Garanti yoktur. Ne yayınladığınız ve nerede yayınladığınız sizin ve lisansınızın sorumluluğundadır.

## Teşekkür

[RadioFoundry](https://github.com/RadioFoundry/RadioFoundry) ve katkıcılarına; OpenStreetMap ve Natural Earth
topluluklarına.
