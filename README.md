<p align="center"><img src="docs/logo.png" width="220" alt="OmniPlay logo"></p>

# OmniPlay

**Sürükle, bırak, oyna.** Türkçe arayüzlü, ücretsiz ve açık kaynaklı bir retro oyun oynatıcısı.
OmniPlay, libretro emülatör çekirdeklerini kendi penceresinde doğrudan çalıştırır: bir oyun dosyasını
pencereye bırakırsın, oyun açılır.

**Drag, drop, play.** A free, open-source retro game player with a Turkish-first interface. It runs
libretro emulator cores directly inside its own window.

![OmniPlay](docs/menu.png)

![Sistem seçimi](docs/menu-snes.png)

## Desteklenen sistemler · Supported systems
| Sistem | Dosya türleri | Çekirdek (otomatik indirilir) |
|---|---|---|
| NES | `.nes` `.fds` | FCEUmm |
| SNES | `.sfc` `.smc` | Snes9x |
| PlayStation | `.cue` `.chd` `.pbp` `.m3u` | Beetle PSX ¹ |
| PlayStation 2 | `.iso` | LRPS2 (yazılım çizimi) ¹ |
| Mega Drive · Master System · Game Gear | `.md` `.gen` `.smd` `.sms` `.gg` | Genesis Plus GX |
| Game Boy · Game Boy Color | `.gb` `.gbc` | Gambatte |
| Game Boy Advance | `.gba` | mGBA |
| PC Engine | `.pce` | Beetle PCE Fast |

¹ PS1 ve PS2 için **kendi konsolundan aldığın BIOS** dosyası gerekir (`system/` ve `system/pcsx2/bios/`).
OmniPlay BIOS dosyası içermez ve sağlamaz.

## Özellikler · Features
- **Sürükle bırak:** oyun dosyasını pencereye ya da `.exe`'nin üstüne bırak.
- **Konsol tarzı kütüphane:** üstte sistem kartları şeridi (Tümü, Son oynananlar, Favoriler, her sistem), solda oyun listesi,
  sağda kapak ve detaylar. Klavye, kol (LB/RB sistem, A oyna, Y favori) ve fareyle gezilir; oyun klasörlerini seç, oyunlar otomatik listelensin.
- **Çekirdek indirici:** bir sistemi ilk kez açtığında gereken çekirdek libretro'nun resmi sunucusundan iner.
- **Kontrolcü:** Xbox, PlayStation ve Switch kolları tanınır; Mesen tarzı tuş atama ekranı, 2 oyuncu, titreşim.
- **Türkçe yama desteği:** ROM'un yanındaki aynı isimli `.ips` yaması, dosyaya dokunmadan açılışta uygulanır.
- **Hileler:** Pro Action Replay / Game Genie kodları; Mesen 2 hileleri ve RetroArch `.cht` dosyaları içe aktarılır.
- **Kayıt:** oyun içi kayıtlar otomatik saklanır; F2 hızlı kayıt, F4 hızlı yükleme.
- **Görüntü ve ses:** en-boy oranı, piksel yumuşatma, scanline, ses seviyesi, çıkış aygıtı, gecikme.
- **Otomatik güncelleme:** yeni sürüm çıkınca menüde haber verir, F10 ile kurar.
- **Otomatik optimizasyon:** bilgisayarına göre kendi ayarlarını yapar (Ayarlar → PERFORMANS).

![Kontrolcü ayarları](docs/controller.png)

## Kurulum · Install
1. [Releases](../../releases) sayfasından `OmniPlay-Setup-<sürüm>.exe` dosyasını indir ve çalıştır
   (yönetici izni gerekmez). Kurulum istemiyorsan `portable.zip` sürümünü çıkarıp çalıştır.
2. Program imzasız olduğu için Windows "Bilinmeyen yayıncı" uyarısı gösterebilir: **Ek bilgi → Yine de çalıştır**.
3. **F3 → KÜTÜPHANE → Oyun klasörü ekle** ile kendi oyun klasörünü seç ya da bir dosyayı pencereye bırak.

## Kontroller · Controls
| Menü | Oyun içi |
|---|---|
| ↑↓ seç · ←→ sekme · **Enter / A** oyna | **ESC** duraklat · **F2 / F4** hızlı kayıt / yükle |
| yazarak ara · **F2 / Y** favori · **F5** yenile | **F6** hileler · **TAB** hızlı ileri · **F11** tam ekran |
| **F3 / Start** ayarlar · **Ctrl+O** dosya seç | **F7 / F8 / F9** ses kıs / aç / kapat |

## Kaynaktan çalıştırma · Run from source
```
pip install pygame==2.6.1
python omniplay.py
```
Paketleme: `pip install pyinstaller` → `pyinstaller --onedir --windowed --name OmniPlay --icon assets/omniplay.ico --add-data "assets;assets" omniplay.py`.

Testler: `python tests/run_tests.py` (565 kontrol; arayüz ekranları, IPS yamaları, hileler, kütüphane, kendi yaptığımız NES test programıyla çekirdek açılışı).
Kurulum dosyası: [Inno Setup 6](https://jrsoftware.org/isinfo.php) ile `installer/OmniPlay.iss`.

## Yasal not · Legal
OmniPlay hiçbir oyun, ROM, ISO, BIOS ya da emülatör çekirdeği içermez ve bunlara bağlantı vermez.
Yalnızca yasal olarak sahip olduğun oyunların yedekleriyle kullan. Emülatör çekirdekleri kendi
lisanslarıyla libretro projesinden indirilir. OmniPlay; Nintendo, Sony, Sega, NEC ya da libretro/RetroArch
ile bağlantılı değildir.

This program does not include any ROMs, game files, BIOS files or emulator cores, and does not link to
them. Use only backups of games you legally own. Cores are downloaded from the libretro project under
their own licenses. OmniPlay is not affiliated with Nintendo, Sony, Sega, NEC or libretro/RetroArch.

## Lisans · License
[GPLv3](LICENSE) · © 2026 tarikfnaf13

## Sürüm notları · Changelog
**0.3.0**
- EmulationStation tarzı yeni ana ekran: kayan sistem kartları, oyun listesi + kapaklı detay paneli, büyük OYNA düğmesi.
- Ekran seçili sistemin rengine bürünür; altta kumanda tuşu ipuçları.
- Sistemler arası geçiş: ←→, kolda LB/RB; fareyle tıklama (bir tık seçer, ikincisi açar), tekerlekle kaydırma.
- Ayarlar ve hileler ekranının arkasında artık duvar kâğıdı var (yazılar daha okunaklı).
- Yeni yazı tipleri: Russo One ve Chakra Petch (SIL OFL, `assets/fonts/`).
- 607 kontrollük test paketi.

**0.2.0**
- Yeni logo ve tasarım: lacivert dalgalı arka plan, cam paneller, sistem renkleriyle rozetler.
- Düzeltme: NES (FCEUmm) ve 32 bit görüntü veren diğer çekirdeklerde oyun ekranının siyah kalabilmesi giderildi.
- Kurulum dosyası yeni simge ve görsellerle.
- **Otomatik optimizasyon:** ilk açılışta bilgisayarı ölçer (çekirdek, RAM, ekran, kısa hız testi), Güçlü / Orta / Zayıf
  profili seçer ve pencere boyutu, ses gecikmesi, PS2 iş parçacığı, hızlı ileri ve menü efektlerini ona göre ayarlar.
  Ayarlar → PERFORMANS'tan profil sabitlenebilir ya da yeniden ölçülebilir.
- 4K ekranlarda menü 2 kat daha hızlı çiziliyor.
- 565 kontrollük otomatik test paketi.

