<p align="center"><img src="assets/logo-mark.png" width="120" alt="OmniPlay"></p>

# OmniPlay

**Sürükle, bırak, oyna.** Türkçe arayüzlü, ücretsiz ve açık kaynaklı retro oyun oynatıcısı: libretro emülatör
çekirdeklerini kendi penceresinde çalıştırır. 1.0'dan itibaren **C++20** ile yazıldı (önceki 0.x sürümleri Python'du);
aynı kod **Windows, Linux, macOS, Android ve Android TV**'de çalışır.

**Drag, drop, play.** A free, open-source retro game player with a Turkish-first interface, running libretro cores.
Since 1.0 it is written in C++20 (SDL3, OpenGL / OpenGL ES, Dear ImGui) and the same code runs on Windows, Linux, macOS, Android and Android TV.

**Konsollar:** NES · SNES · Game Boy / Color / Advance · **Nintendo DS** · **Nintendo 3DS** · Mega Drive · Master System ·
Game Gear · PC Engine · PS1 · PS2 · **PSP** · **PS3** · **Nintendo 64** · **GameCube** · **Wii** · **Dreamcast** · **Saturn** · Sega CD · 32X · Atari 2600 / 7800 / Lynx / Jaguar · Neo Geo · Neo Geo Pocket · WonderSwan · Virtual Boy · 3DO · MSX · ColecoVision · Vectrex · MS-DOS (PS3, Wii U, Xbox ve Xbox 360 kendi emülatörlerinde açılır: RPCS3, Cemu, xemu, Xenia; diğerleri OmniPlay'in içinde).
PSP, 3DS ve PS2 ekran kartıyla çizilir (libretro donanım çizimi); DS'nin alt ekranına fareyle ya da parmakla dokunulur.

**İndir:** [Releases](https://github.com/tarikfnaf13/omniplay/releases/latest) → `OmniPlay-Setup-<sürüm>.exe` ya da
taşınabilir `.zip`. Android: [OmniPlay Mobil](https://github.com/tarikfnaf13/omniplay-mobile/releases/latest).

![Ana ekran](docs/1-menu.png)

| | |
|---|---|
| ![SNES](docs/2-snes.png) | ![CRT](docs/3b-oyun-crt.png) |
| ![Duraklat](docs/4-duraklat.png) | ![Ayarlar](docs/5-ayarlar.png) |

## Teknoloji
| Görev | Kütüphane |
|---|---|
| Pencere, ses, kol, dokunmatik | SDL 3.2.30 |
| Görüntü | OpenGL 3.3 core (Android'de OpenGL ES 2.0), GLSL shader'lar: `assets/shaders/` |
| Ayarlar, duraklatma menüsü | Dear ImGui 1.91.9b |
| Ayar / kütüphane / istatistik dosyaları | nlohmann/json 3.12.0 |
| PNG | stb_image, stb_image_write |
| Emülasyon | libretro çekirdekleri (`libretro.h`, RetroArch v1.22.2) |
| Derleme | CMake 3.24+ ve Ninja; bağımlılıklar FetchContent ile sabit sürümden iner |

## Derleme (Windows)
Visual Studio 2022+ (C++ masaüstü), CMake ve Ninja gerekir.
```
build.cmd
```
Çıktı: `build\release\bin\OmniPlayNative.exe` (+ `SDL3.dll`, `assets\`). Aynı komut testleri de çalıştırır.

## Çekirdekler
OmniPlay Native çekirdekleri sırayla şu yerlerde arar: Ayarlar'daki çekirdek klasörü, `OMNIPLAY_CORES`
ortam değişkeni, exe'nin yanındaki `cores\`, kullanıcı veri klasöründeki `cores\`, OmniPlay (Python)
kurulumunun `cores\` klasörü. Ayarlar > ÇEKİRDEKLER hangi sistemin hazır olduğunu gösterir.

## Kullanım
| | Klavye | Kol |
|---|---|---|
| Sistem değiştir | ← → | LB / RB, D-pad ← → |
| Oyun seç | ↑ ↓, PgUp / PgDn | D-pad ↑ ↓, sol çubuk |
| Oyna | Enter (fareyle: seçili oyuna tekrar tıkla) | A |
| Favori | F2 | Y |
| Ayarlar | F3 | Start |
| Ara | yazmaya başla, Esc temizler | B temizler |
| Oyunda duraklat | Esc | Home ya da Back + Start |
| Hileler | F6 | duraklatma menüsü |
| Güncelle | F10 (yeni sürüm varsa) | — |
| Hızlı kaydet / yükle | F2 / F4 | duraklatma menüsü |
| Hızlı ileri | Tab basılı | — |

Oyun içi tuşlar: oklar, Z = B, X = A, A = Y, S = X, Q / W = L / R, Enter = Start, Sağ Shift = Select.
Klasörü pencereye bırakmak kütüphaneye ekler, oyun dosyasını bırakmak oyunu açar.

## Testler
`build\release\bin\omniplay_tests.exe`: sistem tablosu, başlık temizleme, Türkçe arama, piksel biçimleri,
kütüphane taraması, ayar dosyaları (bozuk dosyalar dahil), ana ekran modeli ve gerçek FCEUmm çekirdeğinin
kendi yaptığımız NES test ROM'u ile ekransız açılması (görüntü, ses, kol, kayıt/yükleme).

Ekran görüntüsü modu (görerek doğrulama):
`OmniPlay.exe --data <klasör> --shot out.png --frames 60 [--view SNES] [--open oyun.nes] [--screen settings|pause|controller|cheats|welcome] [--shader crt] [--query ej] [--touch]`

## Özellikler
Python 0.3'ün bütün özellikleri burada: ana ekran, kütüphane, arama, favoriler, son oynananlar, oynama süresi,
sürükle bırak, **çekirdek indirici** (libretro buildbot), iki oyuncu **tuş atama** ekranı (klavye + kol, ölü bölge,
çubuk = D-pad, titreşim), **hileler** (kod girme, RetroArch .cht ve Mesen 2 içe aktarma), **IPS Türkçe yaması**
(ROM'un yanındaki aynı adlı .ips ya da önce bırakılan .ips; dosya değişmez), pil kaydı, hızlı kayıt, oyunu sıfırlama,
üç shader, en-boy oranı, ses çıkış aygıtı, **PS2** (OmniPlay içinde ekran kartıyla, **otomatik performans**: oyun yavaşlarsa ayarları kendisi hafifletir;
ya da harici PCSX2 ile), **PSP / DS / 3DS** (çekirdekler ve PSP sistem dosyaları ilk açılışta iner), **PS3** (RPCS3 ile),
**otomatik güncelleme** (F10) ve **kurulum dosyası**.

Kurulum: `ISCC /DAppVersion=1.0.0 installer\OmniPlayNative.iss` → `installer\Output\OmniPlay-Setup-<sürüm>.exe` (~7 MB).
OmniPlay 0.x ile aynı kurulum kimliğini ve klasörü kullanır: üstüne kurulunca ayarlar, kütüphane, favoriler,
oynama süreleri, kayıtlar, hileler, BIOS ve indirilmiş çekirdekler aynen kalır.

| | |
|---|---|
| ![Kontroller](docs/7-kontroller.png) | ![Hileler](docs/8-hileler.png) |

## Linux, macOS, Android TV
- **Linux (x86_64):** `OmniPlay-<sürüm>-linux-x86_64.tar.gz` → aç, `./omniplay`. Çekirdekler ilk açılışta iner; dağıtımın
  `libretro-*` paketleri ya da RetroArch'ın çekirdekleri de bulunur. Derleme: `bash tools/linux-build.sh package`.
- **macOS (Apple Silicon / Intel):** `OmniPlay-<sürüm>-macos-<mimari>.zip` → `OmniPlay.app`. Apple imzası yok: ilk açılışta
  sağ tık → Aç. GitHub Actions'ta derlenip test edilir (`.github/workflows/build.yml`, `tools/macos-package.sh`).
- **Android TV:** aynı APK; TV başlatıcısında görünür, kumandayla gezilir (← → sistem, ↑ ↓ oyun, OK oyna, GERİ menü).
- **Telefondan oyun gönder:** Ayarlar'da (TV'de GERİ). Ekranda bir QR kod ve ev ağı adresi çıkar; telefonda ya da bilgisayarda
  açıp oyunları seçince doğrudan OmniPlay'in kütüphanesine gelir. Yalnızca bu pencere açıkken ve yalnızca ev ağında çalışır;
  adresteki rastgele kod tahmin edilemez.

| | |
|---|---|
| ![Telefondan gönder](docs/11-gonder.png) | ![Linux](docs/linux-2-oyun.png) |

## Android
Aynı C++ kodu Android'de de çalışır: SDL3 + **OpenGL ES 2.0** (shader'lar açılışta GLSL ES 1.00'a çevrilir; 32 bit Mali-450 TV çubuklarında da çalışır),
**Kotlin** `MainActivity` (SDL'nin Java katmanının üstünde) ve NDK. Çekirdekler APK'nın içindedir (internet gerekmez):
FCEUmm, Snes9x, Gambatte, mGBA, Genesis Plus GX, Beetle PCE Fast, PCSX ReARMed (PS1), melonDS DS, PPSSPP, Citra; 1.2.5 ile
PicoDrive (32X), Stella, ProSystem, Handy, Beetle NGP / WonderSwan / VB, Opera (3DO), Gearcoleco, vecx; ARM'da Mupen64Plus-Next (N64),
Virtual Jaguar, FBNeo, DOSBox Pure; 64 bit ARM'da Dolphin, Flycast ve Beetle Saturn. BIOS isteyen konsolların dosyası oyun gibi eklenir.

| | |
|---|---|
| ![Android menü](docs/android-1-menu.png) | ![Android oyun](docs/android-2-oyun.png) |

- **Oyun ekle:** sağ üstteki düğme sistemin dosya seçicisini açar (Kotlin); seçilen oyunlar uygulamanın
  klasörüne kopyalanır ve kütüphanede görünür.
- **Dokunmatik kol:** D-pad (8 yön), A/B/X/Y, L/R, Select/Start ve duraklatma; Bluetooth/USB kol kullanılınca
  gizlenir, ekrana dokununca geri gelir. Geri tuşu oyunu duraklatır, pencereleri kapatır.
- Yatay ekran, ayarlar/hileler/tuş atama telefonda da aynı.

Derleme (Windows'ta WSL Ubuntu ile; Google sunucularına oradan erişiliyor):
```
python androidetch-cores.py                      # çekirdekleri indirir (arm64-v8a + x86_64)
wsl -u root -- bash android/wsl-build.sh release     # → android\OmniPlay-Native-release.apk
bash android/win-build.sh release                    # aynısı, WSL olmadan (Git Bash, NDK r28c + JDK 17)
```
İmza: `android\keystore.properties` (git'e girmez) OmniPlay Mobil'in anahtarını gösterir.
Uygulama kimliği şimdilik `com.tarikfnaf13.omniplaynative`: OmniPlay Mobil'in (web) yanına ayrı kurulur.

OmniPlay oyun, ROM veya BIOS içermez. Yalnızca sahip olduğun oyunların yedeklerini kullan.
Lisans: GPL-3.0-or-later. Yazı tipleri: Russo One, Chakra Petch (SIL OFL, `assets/fonts/`).
