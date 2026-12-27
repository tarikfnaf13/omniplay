// OmniPlay Native unit + integration tests. Run: ctest --preset windows-release  (or build/release/bin/omniplay_tests)
// The integration part boots the real FCEUmm core headless with a self-made NES test ROM; it is skipped when the
// core is not found (set OMNIPLAY_CORES to a folder with fceumm_libretro.dll).
#include <SDL3/SDL.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <memory>
#include <fstream>
#include <string>
#include <vector>

#include "cheats.hpp"
#include "discord.hpp"
#include <nlohmann/json.hpp>
#include "input_map.hpp"
#include "library.hpp"
#include "patch.hpp"
#include "zip.hpp"
#include "menu_model.hpp"
#include "pixels.hpp"
#include "retro_core.hpp"
#include "sha256.hpp"
#include "store.hpp"
#include "systems.hpp"
#include "touch_pad.hpp"
#include "send_server.hpp"

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif
#include "utf8.hpp"

namespace fs = std::filesystem;
using namespace op;

static int g_pass = 0, g_fail = 0;
static void check(bool ok, const std::string& name) {
  if (ok) {
    ++g_pass;
  } else {
    ++g_fail;
    std::printf("  FAIL %s\n", name.c_str());
  }
}
static void section(const char* name) { std::printf("- %s\n", name); }

// Waits for the PPU, paints the backdrop blue and loops (same ROM as the Python and mobile tests).
static std::vector<uint8_t> test_rom() {
  std::vector<uint8_t> code = {0x78, 0xD8, 0xA2, 0x40, 0x8E, 0x17, 0x40, 0xA2, 0xFF, 0x9A, 0x2C, 0x02, 0x20, 0x10,
                               0xFB, 0x2C, 0x02, 0x20, 0x10, 0xFB, 0xA9, 0x3F, 0x8D, 0x06, 0x20, 0xA9, 0x00, 0x8D,
                               0x06, 0x20, 0xA9, 0x12, 0x8D, 0x07, 0x20, 0xA9, 0x00, 0x8D, 0x06, 0x20, 0x8D, 0x06,
                               0x20, 0xA9, 0x08, 0x8D, 0x01, 0x20};
  unsigned loop = 0xC000 + static_cast<unsigned>(code.size());
  code.insert(code.end(), {0x4C, static_cast<uint8_t>(loop & 0xFF), static_cast<uint8_t>(loop >> 8), 0x40});
  unsigned rti = loop + 3;
  std::vector<uint8_t> prg(16384);
  std::copy(code.begin(), code.end(), prg.begin());
  uint8_t vec[6] = {static_cast<uint8_t>(rti & 0xFF), static_cast<uint8_t>(rti >> 8), 0x00, 0xC0,
                    static_cast<uint8_t>(rti & 0xFF), static_cast<uint8_t>(rti >> 8)};
  std::copy(vec, vec + 6, prg.begin() + 0x3FFA);
  std::vector<uint8_t> rom = {0x4E, 0x45, 0x53, 0x1A, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
  rom.insert(rom.end(), prg.begin(), prg.end());
  rom.resize(rom.size() + 8192);
  return rom;
}

static void write(const fs::path& p, const std::vector<uint8_t>& data) {
  fs::create_directories(p.parent_path());
  std::ofstream(p, std::ios::binary).write(reinterpret_cast<const char*>(data.data()),
                                           static_cast<std::streamsize>(data.size()));
}

static void t_sha256() {
  section("sha256");
  auto h = [](const std::string& s) { return sha256_hex(reinterpret_cast<const uint8_t*>(s.data()), s.size()); };
  check(h("") == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855", "empty input");
  check(h("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", "'abc' (FIPS 180-4 example)");
  check(h("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq") ==
            "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1",
        "two-block message");
  check(h(std::string(1000, 'a')).starts_with("41edece42d63e8d9bf515a9ba6932e1c"), "1000 bytes");
}

static void t_systems() {
  section("systems");
  check(all_systems().size() == 38, "38 systems");
  for (const auto& s : all_systems()) {
    check(system_by_code(s.code) == &s, std::string(s.code) + " found by code");
    check(!s.full.empty() && !s.maker.empty() && !s.core.empty(), std::string(s.code) + " has names and a core");
    check(s.c1.r + s.c1.g + s.c1.b > s.c2.r + s.c2.g + s.c2.b, std::string(s.code) + " card goes light to dark");
  }
  const char* cases[][2] = {{".nes", "NES"}, {".SFC", "SNES"}, {".smc", "SNES"}, {".gb", "GB"},  {".gbc", "GBC"},
                            {".gba", "GBA"}, {".Md", "MD"},    {".gen", "MD"},   {".sms", "SMS"}, {".gg", "GG"},
                            {".pce", "PCE"}, {".cue", "PS1"},  {".chd", "PS1"},  {".iso", "PS2"}, {".fds", "NES"},
                            {".nds", "NDS"}, {".3DS", "3DS"},  {".cci", "3DS"},  {".cso", "PSP"},{".z64", "N64"}, {".RVZ", "GC"}, {".wbfs", "WII"}, {".wux", "WIIU"}, {".gdi", "DC"}, {".32x", "32X"}, {".a26", "A2600"}, {".a78", "A7800"}, {".lnx", "LYNX"}, {".j64", "JAG"}, {".neo", "NEO"}, {".ngp", "NGP"}, {".wsc", "WS"}, {".vb", "VB"}, {".mx1", "MSX"}, {".col", "COL"}, {".vec", "VEC"}, {".dosz", "DOS"}, {".xiso", "XBOX"}, {".xex", "X360"}};
  for (auto& c : cases) {
    auto* s = system_for_extension(c[0]);
    check(s && s->code == c[1], std::string(c[0]) + " → " + c[1]);
  }
  for (const char* bad : {".txt", ".zip", "", ".", ".nesx", "nes"}) check(!system_for_extension(bad), std::string("'") + bad + "' unsupported");
#if defined(_WIN32)
  check(core_file_name(*system_by_code("SNES")) == "snes9x_libretro.dll", "Windows core name");
#endif
  check(system_by_code("NOPE") == nullptr, "unknown code");
  check(is_external_system(*system_by_code("PS3")) && !is_external_system(*system_by_code("PSP")), "PS3 opens in RPCS3");
}

static void t_text() {
  section("titles and text");
  check(clean_title("Super Game (Europe) [!]") == "Super Game (Europe)", "dump tags dropped");
  check(clean_title("SLUS-012.34 Gran Yarış") == "Gran Yarış", "disc serial dropped");
  check(clean_title("[b]") == "[b]", "all-tag name kept");
  check(clean_title("  Neon Runner  ") == "Neon Runner", "trimmed");
  check(initials("Neon Runner") == "NR", "initials of two words");
  check(initials("Tetris") == "TE", "initials of one word");
  check(initials("ışık savaşçısı") == "IS", "Turkish initials upper-cased (ı → I)");
  check(initials("iyi oyun") == "İO", "dotted i → İ");
  check(initials("Çılgın Şehir") == "ÇŞ", "Ç and Ş kept");
  check(initials("") == "?", "empty title");
  check(initials("- -") == "?", "no letters");
  check(initials("3D Racer") == "3R", "digits count");
  check(fmt_playtime(0) == "", "never played");
  check(fmt_playtime(30) == "<1 dk", "under a minute");
  check(fmt_playtime(25 * 60) == "25 dk", "minutes");
  check(fmt_playtime(3600 + 5 * 60) == "1 sa 05 dk", "hours");
  int64_t now = std::time(nullptr);
  check(fmt_ago(0, now) == "—", "never");
  check(fmt_ago(now, now) == "bugün", "today");
  check(fmt_ago(now - 86400, now) == "dün", "yesterday");
  check(fmt_ago(now - 5 * 86400, now) == "5 gün önce", "days ago");
  check(fmt_ago(now - 90LL * 86400, now).size() == 10, "old date as dd.mm.yyyy");
  check(title_matches("Işık Savaşçısı", "isik"), "search folds Turkish letters");
  check(title_matches("Neon Runner", "RUN"), "search ignores case");
  check(title_matches("Neon Runner", "  "), "blank search matches all");
  check(!title_matches("Neon Runner", "zzz"), "no match");
  check(fold_tr("İSTANBUL") == "istanbul", "fold İ");
  check(version_number("0.3.0") > version_number("0.2.9"), "version order");
  check(version_number("v1.10.0") > version_number("1.9.9"), "numeric, not text, order");
  check(version_number("0.2.0-beta") == version_number("0.2.0"), "suffix ignored");
  check(utf8_encode(utf8_decode("ğüşıöç ĞÜŞİÖÇ")) == "ğüşıöç ĞÜŞİÖÇ", "UTF-8 round trip");
  check(!path_from_utf8("C:/Klasörler/cores").empty(), "non-UTF-8 path text does not throw");
  check(path_to_utf8(path_from_utf8("C:/Klasörler/ç.nes")) == "C:/Klasörler/ç.nes", "UTF-8 path round trip");
}

static void t_pixels() {
  section("pixel formats");
  std::vector<uint8_t> out;
  uint32_t xrgb[2] = {0xFF102030, 0x00FFFFFF};
  to_rgba(xrgb, 2, 1, 8, PixelFormat::XRGB8888, out);
  check(out == std::vector<uint8_t>{0x10, 0x20, 0x30, 255, 255, 255, 255, 255}, "XRGB8888 ignores the padding byte");
  uint16_t rgb565[3] = {0xF800, 0x07E0, 0x001F};
  to_rgba(rgb565, 3, 1, 6, PixelFormat::RGB565, out);
  check(out[0] == 255 && out[1] == 0 && out[5] == 255 && out[10] == 255 && out[3] == 255, "RGB565 full channels");
  uint16_t rgb1555[2] = {0x7C00, 0x0000};
  to_rgba(rgb1555, 2, 1, 4, PixelFormat::RGB1555, out);
  check(out[0] == 255 && out[1] == 0 && out[4] == 0 && out[7] == 255, "0RGB1555");
  uint16_t padded[4] = {0x001F, 0xDEAD, 0x07E0, 0xBEEF};  // 1 pixel per row, 4-byte pitch
  to_rgba(padded, 1, 2, 4, PixelFormat::RGB565, out);
  check(out.size() == 8 && out[2] == 255 && out[5] == 255, "pitch skips row padding");
}

static void t_library(const fs::path& tmp) {
  section("library and store");
  for (const char* f : {"a/Neon Runner.nes", "a/sub/Ejderha Adası.sfc", "a/notes.txt", "b/Zebra [!].gba", "b/Pixel.GBA"})
    write(tmp / "lib" / path_from_utf8(f), {1});
  auto games = scan_library({path_to_utf8(tmp / "lib" / "a"), path_to_utf8(tmp / "lib" / "b"), path_to_utf8(tmp / "lib" / "a"),
                             path_to_utf8(tmp / "missing")});
  check(games.size() == 4, "4 games found, text file and duplicate folder skipped");
  check(!games.empty() && games[0].title == "Ejderha Adası" && games[0].system == "SNES", "sorted by title, UTF-8 name");
  check(games.size() == 4 && games[3].title == "Zebra" && games[3].system == "GBA", "tags cleaned, upper-case extension");
  Game g;
  check(game_from_path(path_to_utf8(tmp / "x.pce"), g) && g.system == "PCE" && g.title == "x", "single file");
  check(!game_from_path("readme.md5", g), "unsupported single file");

  // Shared extensions are told apart by what is inside the file.
  auto iso = [&](const char* name, const char* system_id) {
    std::vector<uint8_t> d(0x8000 + 64, 0);
    d[0x8000] = 1;
    std::memcpy(&d[0x8001], "CD001", 5);
    std::memcpy(&d[0x8008], system_id, std::strlen(system_id));
    write(tmp / "disc" / name, d);
    return path_to_utf8(tmp / "disc" / name);
  };
  check(game_from_path(iso("god.iso", "PSP GAME"), g) && g.system == "PSP", "ISO with 'PSP GAME' is PSP");
  check(game_from_path(iso("ps2.iso", "PLAYSTATION"), g) && g.system == "PS2", "ISO with 'PLAYSTATION' stays PS2");
  check(game_from_path(iso("ps3.iso", "PS3VOLUME"), g) && g.system == "PS3", "ISO with 'PS3VOLUME' is PS3");
  write(tmp / "disc" / "shader.cso", {'D', 'X', 'B', 'C', 0, 0});
  check(!game_from_path(path_to_utf8(tmp / "disc" / "shader.cso"), g), "a compiled shader .cso is not a game");
  write(tmp / "disc" / "game.cso", {'C', 'I', 'S', 'O', 0, 0, 0, 0});
  check(game_from_path(path_to_utf8(tmp / "disc" / "game.cso"), g) && g.system == "PSP", "CISO .cso is PSP");
  // PARAM.SFO with CATEGORY and TITLE, inside a PBP (PSP game vs PS1 classic) and in a PS3 game folder.
  auto sfo = [](const std::string& category, const std::string& title) {
    std::string keys = std::string("CATEGORY\0TITLE\0", 15);
    std::string vals = category + std::string(4 - category.size(), '\0') + title + std::string(1, '\0');
    std::string h(20 + 32, '\0');
    auto put32 = [&](size_t at, uint32_t v) { for (int i = 0; i < 4; ++i) h[at + i] = static_cast<char>(v >> (8 * i)); };
    std::memcpy(h.data(), "\0PSF", 4);
    put32(8, 52);
    put32(12, 52 + static_cast<uint32_t>(keys.size()));
    put32(16, 2);
    h[20] = 0;  // CATEGORY key at 0, value at 0, 4 bytes
    put32(24, 4);
    put32(32, 0);
    h[36] = 9;  // TITLE key at 9, value at 4
    put32(40, static_cast<uint32_t>(title.size() + 1));
    put32(48, 4);
    return h + keys + vals;
  };
  check(sfo_value(sfo("UG", "Uzay Yarisi"), "TITLE") == "Uzay Yarisi" && sfo_value(sfo("UG", "x"), "CATEGORY") == "UG",
        "PARAM.SFO values read");
  auto pbp = [&](const char* name, const std::string& category, const std::string& title) {
    std::string s = sfo(category, title);
    std::string head(40, '\0');
    std::memcpy(head.data(), "\0PBP", 4);
    uint32_t at = 40, end = 40 + static_cast<uint32_t>(s.size());
    for (int i = 0; i < 4; ++i) head[8 + i] = static_cast<char>(at >> (8 * i)), head[12 + i] = static_cast<char>(end >> (8 * i));
    std::string all = head + s;
    write(tmp / "pbp" / name, std::vector<uint8_t>(all.begin(), all.end()));
    return path_to_utf8(tmp / "pbp" / name);
  };
  check(game_from_path(pbp("EBOOT.PBP", "UG", "Uzay Yarisi"), g) && g.system == "PSP" && g.title == "Uzay Yarisi",
        "PSP .pbp with its PARAM.SFO title");
  check(game_from_path(pbp("ps1.pbp", "ME", "Eski Oyun"), g) && g.system == "PS1", "PS1 classic .pbp stays PS1");
  {
    std::string s = sfo("DG", "Hizli Araba");
    write(tmp / "ps3" / "Hizli Araba [BLUS12345]" / "PS3_GAME" / "PARAM.SFO", std::vector<uint8_t>(s.begin(), s.end()));
    write(tmp / "ps3" / "Hizli Araba [BLUS12345]" / "PS3_GAME" / "USRDIR" / "EBOOT.BIN", {0x7f, 'E', 'L', 'F'});
    write(tmp / "ps3" / "other" / "EBOOT.BIN", {0x7f, 'E', 'L', 'F'});
    check(game_from_path(path_to_utf8(tmp / "ps3" / "Hizli Araba [BLUS12345]" / "PS3_GAME" / "USRDIR" / "EBOOT.BIN"), g) &&
              g.system == "PS3" && g.title == "Hizli Araba",
          "PS3 folder: EBOOT.BIN in PS3_GAME/USRDIR, title from PARAM.SFO");
    check(!game_from_path(path_to_utf8(tmp / "ps3" / "other" / "EBOOT.BIN"), g), "a loose EBOOT.BIN is not a game");
  }

  Store st(tmp / "data");
  st.load();
  check(st.settings.shader == "sharp" && st.settings.volume == 100, "defaults without files");
  st.settings.library_dirs = {"C:/Oyunlar"};
  st.toggle_favorite("x");
  st.toggle_favorite("y");
  st.toggle_favorite("x");
  for (int i = 0; i < 40; ++i) st.remember("game" + std::to_string(i));
  st.remember("game5");
  st.add_play_time("game5", 90, 1000);
  st.add_play_time("game5", 30, 2000);
  st.settings.shader = "crt";
  st.save();
  Store st2(tmp / "data");
  st2.load();
  check(st2.settings.library_dirs == std::vector<std::string>{"C:/Oyunlar"}, "library folders saved");
  check(st2.settings.favorites == std::vector<std::string>{"y"} && st2.is_favorite("y") && !st2.is_favorite("x"), "favourite toggled twice is removed");
  check(st2.settings.recent.size() == Store::kMaxRecent && st2.settings.recent[0] == "game5", "recent capped, newest first");
  check(st2.stats["game5"].secs == 120 && st2.stats["game5"].last == 2000, "play time adds up");
  check(st2.settings.shader == "crt", "shader saved");
  { std::ofstream(tmp / "data" / "settings.json") << "{ broken"; }
  { std::ofstream(tmp / "data" / "stats.json") << R"({"a": 5, "b": {"secs": "x", "last": 7}})"; }
  st2.load();
  check(st2.settings.recent.empty() && st2.settings.shader == "sharp", "broken settings fall back to defaults");
  check(st2.stats.size() == 1 && st2.stats["b"].secs == 0 && st2.stats["b"].last == 7, "bad stats entries skipped or defaulted");
  { std::ofstream(tmp / "data" / "settings.json") << R"({"volume": 900, "shader": "hacker", "recent": 5})"; }
  st2.load();
  check(st2.settings.volume == 100 && st2.settings.shader == "sharp" && st2.settings.recent.empty(), "out-of-range values corrected");
}

static fs::path find_core(const char* file) {
  std::vector<fs::path> dirs;
  if (const char* env = SDL_getenv("OMNIPLAY_CORES")) dirs.push_back(path_from_utf8(env));
  dirs.push_back(path_from_utf8(OMNIPLAY_SOURCE_DIR).parent_path() / "OmniPlay" / "cores");  // sibling OmniPlay (Python) checkout
  for (auto& d : dirs)
    if (fs::exists(d / file)) return d / file;
  return {};
}

static void t_core(const fs::path& tmp) {
  section("libretro host boots FCEUmm with the test ROM");
  fs::path core = find_core(core_file_name(*system_by_code("NES")).c_str());
  if (core.empty()) {
    std::printf("  (skipped: fceumm core not found; set OMNIPLAY_CORES)\n");
    return;
  }
  fs::path rom = tmp / "Test Oyunu.nes";
  write(rom, test_rom());
  {  // Phones and TV sticks keep RGB565 pictures as they are (rows packed, padding dropped).
    RetroCore px;
    unsigned f565 = 2;  // RETRO_PIXEL_FORMAT_RGB565
    px.env(10, &f565);  // RETRO_ENVIRONMENT_SET_PIXEL_FORMAT
    const uint16_t img[6] = {0xF800, 0x001F, 0xDEAD, 0x07E0, 0xFFFF, 0xBEEF};  // 2x2 picture, pitch 3 pixels
    px.set_keep_565(true);
    px.video(img, 2, 2, 6);
    const auto& k = px.frame();
    check(px.frame_is_565() && k.size() == 8 && (k[0] | k[1] << 8) == 0xF800 && (k[2] | k[3] << 8) == 0x001F &&
              (k[4] | k[5] << 8) == 0x07E0 && (k[6] | k[7] << 8) == 0xFFFF,
          "RGB565 picture kept unconverted, row padding dropped");
    px.set_keep_565(false);
    px.video(img, 2, 2, 6);
    check(!px.frame_is_565() && px.frame().size() == 16 && px.frame()[0] == 255 && px.frame()[2] == 0 && px.frame()[3] == 255,
          "without it the picture becomes RGBA8");
  }
  RetroCore rc;
  rc.set_dirs(tmp / "system", tmp / "saves");
  std::string err;
  check(!rc.load_game(path_to_utf8(rom), err) && !err.empty(), "game without a core is refused");
  check(rc.load_core(core, err), "core loads: " + err);
  check(rc.name().find("FCEUmm") != std::string::npos, "core reports its name (" + rc.name() + ")");
  check(rc.load_game(path_to_utf8(rom), err), "game loads: " + err);
  check(rc.fps() > 59 && rc.fps() < 61 && rc.sample_rate() > 1000, "NTSC timing and a sample rate");
  for (int i = 0; i < 90; ++i) rc.run();
  check(rc.frame_serial() > 0 && rc.width() == 256 && rc.height() >= 224, "frames arrive at 256 px wide");
  const auto& f = rc.frame();
  size_t mid = (static_cast<size_t>(rc.height() / 3) * rc.width() + rc.width() / 2) * 4;
  bool blue = f.size() > mid + 3 && f[mid + 2] > 150 && f[mid] < 120;
  check(blue, "test picture is blue (" + std::to_string(f.size() > mid ? f[mid] : 0) + "," +
                  std::to_string(f.size() > mid ? f[mid + 1] : 0) + "," + std::to_string(f.size() > mid ? f[mid + 2] : 0) + ")");
  // Keeping RGB565 changes nothing for a core that sends 32-bit pictures.
  rc.set_keep_565(true);
  rc.run();
  check(rc.frame_is_565() == (rc.frame().size() == static_cast<size_t>(rc.width()) * rc.height() * 2), "picture size matches its format");
  rc.set_keep_565(false);
  check(rc.audio().size() > 1000 && rc.audio().size() % 2 == 0, "stereo audio produced");
  rc.audio().clear();
  rc.set_buttons(0, 1u << 3);
  check(rc.input(0, 1, 0, 3) == 1 && rc.input(0, 1, 0, 0) == 0, "joypad bits reach the core");
  check(rc.input(0, 1, 0, 256) == static_cast<int16_t>(1u << 3), "bitmask query");
  check(rc.input(5, 1, 0, 3) == 0, "unknown port reads 0");
  rc.set_analog(0, 0, 1, -20000);
  check(rc.input(0, 5, 0, 1) == -20000, "analog stick value");
  check(rc.apply_cheats({{"test", "SXIOPO", true}}), "FCEUmm takes Game Genie cheats");
  check(rc.apply_cheats({}), "cheats cleared");
  rc.reset();
  rc.run();
  check(rc.frame_serial() > 0, "runs after reset");
  rc.set_rumble(0, 0, 1234);
  check(rc.rumble_strong(0) == 1234 && rc.rumble_weak(0) == 0 && rc.rumble_strong(7) == 0, "rumble state kept per port");
  fs::path state = tmp / "states" / "t.state";
  check(rc.save_state(state) && fs::file_size(state) > 1000, "save state written");
  for (int i = 0; i < 10; ++i) rc.run();
  check(rc.load_state(state), "save state loaded");
  check(!rc.load_state(tmp / "nope.state"), "missing state refused");
  rc.unload();
  check(!rc.loaded(), "unloaded");
  rc.unload();
  check(true, "second unload is harmless");
  check(!rc.load_core(tmp / "nope.dll", err) && !err.empty(), "missing core gives a message");
  // Reload: the same core twice in a row works (OmniPlay does this when switching games).
  check(rc.load_core(core, err) && rc.load_game(path_to_utf8(rom), err), "core reloads for the next game");
  rc.run();
  rc.unload();
  // An IPS-patched ROM in memory: patch the backdrop colour write (LDA #$12 -> LDA #$16, red).
  std::vector<uint8_t> patched = test_rom();
  std::vector<uint8_t> ips = {'P', 'A', 'T', 'C', 'H', 0, 0, 16 + 31, 0, 1, 0x16, 'E', 'O', 'F'};
  apply_ips(patched, ips);
  check(rc.load_core(core, err) && rc.load_game(path_to_utf8(rom), err, &patched), "patched ROM loads from memory");
  for (int i = 0; i < 90; ++i) rc.run();
  const auto& pf = rc.frame();
  size_t pm = (static_cast<size_t>(rc.height() / 3) * rc.width() + rc.width() / 2) * 4;
  check(pf.size() > pm + 2 && pf[pm] > 150 && pf[pm + 2] < 120, "patch changes the picture to red");
  rc.unload();
  // Keep-loaded cores (PCSX2) are reused instead of being reloaded.
  rc.set_keep_loaded(true);
  check(rc.load_core(core, err) && rc.load_game(path_to_utf8(rom), err), "keep-loaded core starts");
  rc.unload();
  check(rc.load_core(core, err) && rc.load_game(path_to_utf8(rom), err), "kept core reused for the next game");
  rc.run();
  rc.set_keep_loaded(false);
  rc.unload();
}

static void t_menu(const fs::path& tmp) {
  section("menu model: carousel cards and lists");
  std::vector<Game> lib = {{"/g/a.sfc", "Ejderha Adası", "SNES"}, {"/g/b.nes", "Neon Runner", "NES"},
                           {"/g/c.sfc", "Pixel Kale", "SNES"}, {"/g/d.gba", "Uzay Tavşanı", "GBA"}};
  auto views = carousel_views(lib);
  check(views.size() == 6, "all + recent + favourites + 3 systems");
  check(views[3].sys == "NES" && views[4].sys == "SNES" && views[5].sys == "GBA", "systems in table order");
  check(carousel_views({}).size() == 3, "empty library: only the three fixed cards");
  check(view_index(views, {Tab::All, "SNES"}) == 4, "index of a system card");
  check(view_index(views, {Tab::All, "PS1"}) == 0, "missing card falls back to the first");
  Store st(tmp / "menu");
  st.load();
  check(visible_games(lib, st, {Tab::All, ""}, "").size() == 4, "all games");
  check(visible_games(lib, st, {Tab::All, "SNES"}, "").size() == 2, "system card filters");
  check(visible_games(lib, st, {Tab::All, ""}, "uzay").size() == 1, "search");
  check(visible_games(lib, st, {Tab::All, "SNES"}, "neon").empty(), "search inside a system");
  st.remember("/g/b.nes");
  st.remember("/g/a.sfc");
  st.remember("/elsewhere/Dropped Game.gb");
  auto recent = visible_games(lib, st, {Tab::Recent, ""}, "");
  check(recent.size() == 3 && recent[0].title == "Dropped Game" && recent[1].title == "Ejderha Adası", "recent keeps play order, includes dropped files");
  st.toggle_favorite("/g/d.gba");
  st.toggle_favorite("/g/a.sfc");
  st.toggle_favorite("/gone/readme.txt");
  auto favs = visible_games(lib, st, {Tab::Favorites, ""}, "");
  check(favs.size() == 2 && favs[0].system == "GBA", "favourites keep their order, unsupported paths skipped");
  check(view_count(lib, st, {Tab::Favorites, ""}) == 2 && view_count(lib, st, {Tab::All, "NES"}) == 1, "card counts");
}

static uint32_t crc32(const std::vector<uint8_t>& d) {
  uint32_t c = 0xFFFFFFFFu;
  for (uint8_t b : d) {
    c ^= b;
    for (int k = 0; k < 8; ++k) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1)));
  }
  return ~c;
}

// A one-file zip with the "stored" method, written by hand (same layout as the buildbot zips).
static std::vector<uint8_t> stored_zip(const std::string& name, const std::vector<uint8_t>& data) {
  std::vector<uint8_t> z;
  auto u16 = [&](unsigned v) { z.push_back(static_cast<uint8_t>(v & 0xFF)), z.push_back(static_cast<uint8_t>((v >> 8) & 0xFF)); };
  auto u32 = [&](uint32_t v) { u16(v & 0xFFFF), u16(v >> 16); };
  uint32_t crc = crc32(data), size = static_cast<uint32_t>(data.size());
  unsigned n = static_cast<unsigned>(name.size());
  u32(0x04034b50), u16(10), u16(0), u16(0), u16(0), u16(0), u32(crc), u32(size), u32(size), u16(n), u16(0);
  z.insert(z.end(), name.begin(), name.end());
  z.insert(z.end(), data.begin(), data.end());
  uint32_t cd = static_cast<uint32_t>(z.size());
  u32(0x02014b50), u16(20), u16(10), u16(0), u16(0), u16(0), u16(0), u32(crc), u32(size), u32(size);
  u16(n), u16(0), u16(0), u16(0), u16(0), u32(0), u32(0);
  z.insert(z.end(), name.begin(), name.end());
  uint32_t cd_size = static_cast<uint32_t>(z.size()) - cd;
  u32(0x06054b50), u16(0), u16(0), u16(1), u16(1), u32(cd_size), u32(cd), u16(0);
  return z;
}

static void t_patch_zip() {
  section("IPS patches and zip");
  std::vector<uint8_t> rom(8, 0);
  // record: offset 2, 3 bytes; RLE: offset 6, 4 x 0xAA (grows the ROM); end marker
  std::vector<uint8_t> ips = {'P', 'A', 'T', 'C', 'H', 0, 0, 2, 0, 3, 1, 2, 3, 0, 0, 6, 0, 0, 0, 4, 0xAA, 'E', 'O', 'F'};
  check(apply_ips(rom, ips) == 2, "two records applied");
  check(rom == std::vector<uint8_t>({0, 0, 1, 2, 3, 0, 0xAA, 0xAA, 0xAA, 0xAA}), "bytes written and ROM grown");
  bool threw = false;
  try {
    apply_ips(rom, {'N', 'O', 'P', 'E', '!'});
  } catch (const std::invalid_argument&) {
    threw = true;
  }
  check(threw, "non-IPS file refused");
  threw = false;
  try {
    apply_ips(rom, {'P', 'A', 'T', 'C', 'H', 0, 0, 1, 0, 9, 1});
  } catch (const std::invalid_argument&) {
    threw = true;
  }
  check(threw, "truncated IPS refused");
  std::vector<uint8_t> payload(5000);
  for (size_t i = 0; i < payload.size(); ++i) payload[i] = static_cast<uint8_t>(i * 7);
  auto z = stored_zip("fceumm_libretro.dll", payload);
  std::vector<uint8_t> out;
  check(unzip_file(z, "fceumm_libretro.dll", out) && out == payload, "file extracted from a zip");
  check(!unzip_file(z, "other.dll", out), "missing file in zip");
  check(!unzip_file({1, 2, 3}, "x", out), "broken zip");
}

static void t_cheats(const fs::path& tmp) {
  section("cheats");
  auto c = parse_cht("cheats = 3\ncheat0_desc = \"Sonsuz can\"\ncheat0_code = \"7E0DBE:09\"\ncheat0_enable = true\r\n"
                     "cheat1_code = \"AAAA-BBBB\"\ncheat2_desc = \"bos\"\n");
  check(c.size() == 2 && c[0].desc == "Sonsuz can" && c[0].code == "7E0DBE:09" && c[0].enabled, "RetroArch .cht read");
  check(c.size() == 2 && c[1].desc == "Hile 2" && !c[1].enabled, "missing description and enable get defaults");
  check(parse_cht("cheats = x\n").empty() && parse_cht("").empty(), "broken .cht gives nothing");
  auto m = parse_mesen(R"({"Cheats":[{"Description":"Para","Codes":"7E00F0:99 7E00F1:99","Enabled":true},{"Codes":""}]})");
  check(m.size() == 1 && m[0].code == "7E00F0:99+7E00F1:99" && m[0].enabled, "Mesen 2 cheats joined with +");
  check(parse_mesen("not json").empty(), "broken Mesen file");
  fs::path dir = tmp / "cheats", mesen = tmp / "mesen";
  fs::create_directories(dir);
  fs::create_directories(mesen);
  std::ofstream(dir / "Ejderha Adasi (TR).cht") << "cheats = 1\ncheat0_code = \"1234\"\n";
  std::ofstream(mesen / "Ejderha Adasi.json") << R"({"Cheats":[{"Description":"M","Codes":"9999","Enabled":false}]})";
  std::string src;
  auto all = load_cheats(dir, mesen, "Ejderha Adasi", src);
  check(all.size() == 2 && src.find("Mesen 2") != std::string::npos && src.find(".cht") != std::string::npos, "imported from Mesen and .cht");
  all[0].enabled = true;
  save_cheats(dir, "Ejderha Adasi", all);
  auto again = load_cheats(dir, mesen, "Ejderha Adasi", src);
  check(again == all && src == "kayıtlı", "own saved list wins after the first edit");
  check(load_cheats(dir, mesen, "Baska Oyun", src).empty(), "no cheats for another game");
}

static void t_input() {
  section("button mapping");
  InputConfig cfg = default_input();
  std::unique_ptr<bool[]> keys(new bool[SDL_SCANCODE_COUNT]());
  keys[SDL_SCANCODE_Z] = keys[SDL_SCANCODE_RETURN] = true;
  check(joypad_mask(cfg, 0, keys.get(), SDL_SCANCODE_COUNT, nullptr) == ((1u << kB) | (1u << kStart)), "keyboard Z = B, Enter = Start");
  check(joypad_mask(cfg, 1, keys.get(), SDL_SCANCODE_COUNT, nullptr) == 0, "player 2 has no keys by default");
  PadState pad;
  pad.buttons[SDL_GAMEPAD_BUTTON_SOUTH] = pad.buttons[SDL_GAMEPAD_BUTTON_EAST] = true;
  pad.axes[SDL_GAMEPAD_AXIS_RIGHT_TRIGGER] = 30000;
  pad.axes[SDL_GAMEPAD_AXIS_LEFTX] = -30000;
  uint16_t m = joypad_mask(cfg, 1, nullptr, 0, &pad);
  check(m == ((1u << kB) | (1u << kA) | (1u << kR2) | (1u << kLeft)), "pad: bottom = B, right = A, RT = R2, stick = d-pad");
  pad.axes[SDL_GAMEPAD_AXIS_LEFTX] = -10000;
  check(!(joypad_mask(cfg, 1, nullptr, 0, &pad) & (1u << kLeft)), "small stick move stays inside the dead zone");
  cfg.analog_dpad = false;
  pad.axes[SDL_GAMEPAD_AXIS_LEFTX] = -30000;
  check(!(joypad_mask(cfg, 1, nullptr, 0, &pad) & (1u << kLeft)), "stick-as-d-pad can be switched off");
  cfg.players[0].key[kA] = {Binding::Key, SDL_SCANCODE_SPACE, 0};
  keys[SDL_SCANCODE_SPACE] = true;
  check(joypad_mask(cfg, 0, keys.get(), SDL_SCANCODE_COUNT, nullptr) & (1u << kA), "remapped key");
  check(joypad_mask(cfg, 3, keys.get(), SDL_SCANCODE_COUNT, &pad) == 0, "unknown player");
  for (Binding b : {Binding{Binding::Key, 29, 0}, Binding{Binding::Button, 9, 0}, Binding{Binding::Axis, 4, 1},
                    Binding{Binding::Axis, 1, -1}, Binding{}})
    check(parse_binding(to_string(b)) == b, "binding round trip " + to_string(b));
  for (const char* bad : {"key:x", "btn:99", "axis:9:+", "axis:1:*", "pad:1", "key:", "key:-4"})
    check(parse_binding(bad).kind == Binding::None, std::string("bad binding '") + bad + "' ignored");
  check(binding_label({Binding::Button, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, 0}) == "LB", "pad label");
  check(binding_label({Binding::Axis, 1, -1}) == "Sol çubuk ↑", "stick label");
  check(binding_label({Binding::Key, SDL_SCANCODE_Z, 0}) == "Z", "key label");
  check(binding_label({}) == "—", "empty label");
  check(std::string(retro_button_name(kStart)) == "Start", "button name");
}

static void t_store_input(const fs::path& tmp) {
  section("settings keep the new options");
  Store st(tmp / "input");
  st.load();
  st.settings.input.players[1].key[kUp] = {Binding::Key, SDL_SCANCODE_I, 0};
  st.settings.input.deadzone = 0.3f;
  st.settings.input.rumble = false;
  st.settings.aspect = "4:3";
  st.settings.ps2_mode = "pcsx2";
  st.settings.ps2_threads = 4;
  st.settings.audio_device = "Hoparlör";
  st.save();
  Store st2(tmp / "input");
  st2.load();
  check(st2.settings.input.players[1].key[kUp] == Binding{Binding::Key, SDL_SCANCODE_I, 0}, "player 2 key saved");
  check(st2.settings.input.players[0].pad == default_input().players[0].pad, "untouched bindings stay default");
  check(std::abs(st2.settings.input.deadzone - 0.3f) < 1e-4 && !st2.settings.input.rumble, "dead zone and rumble saved");
  check(st2.settings.aspect == "4:3" && st2.settings.ps2_mode == "pcsx2" && st2.settings.ps2_threads == 4, "picture and PS2 options saved");
  check(st2.settings.audio_device == "Hoparlör", "audio device saved");
  std::ofstream(tmp / "input" / "settings.json")
      << R"({"aspect":"9:1","ps2_mode":"x","ps2_threads":99,"input":{"deadzone":5,"players":[{"key":["bad"]}]}})";
  st2.load();
  check(st2.settings.aspect == "orijinal" && st2.settings.ps2_mode == "icinde" && st2.settings.ps2_threads == 8, "bad values corrected");
  check(st2.settings.input.deadzone <= 0.8f && st2.settings.input.players[0].key == default_input().players[0].key,
        "bad input section falls back");
}

static void t_touch() {
  section("on-screen pad");
  for (auto [w, h] : {std::pair{2400.f, 1080.f}, std::pair{1280.f, 720.f}, std::pair{1080.f, 2400.f}}) {
    auto lay = touch_layout(w, h);
    std::string size = std::to_string(static_cast<int>(w)) + "x" + std::to_string(static_cast<int>(h));
    check(lay.size() == 10, "10 controls " + size);
    bool inside = true;
    for (const auto& b : lay) {
      float ry = b.pill ? b.r * 0.45f : b.r;  // pills are wide and low
      inside &= b.x - b.r >= 0 && b.x + b.r <= w && b.y - ry >= 0 && b.y + ry <= h;
    }
    check(inside, "every control fits on screen " + size);
    for (const auto& b : lay) {
      if (b.id == kTouchDpad) continue;
      bool pause = false;
      uint16_t m = touch_mask(lay, {{b.x, b.y}}, &pause);
      if (b.id == kTouchPause) check(pause && m == 0, "pause button " + size);
      else check(m == (1u << b.id), std::string("button ") + b.label + " " + size);
    }
    const TouchButton& d = lay[0];
    check(touch_mask(lay, {{d.x + d.r * 0.7f, d.y}}, nullptr) == (1u << kRight), "d-pad right " + size);
    check(touch_mask(lay, {{d.x, d.y - d.r * 0.7f}}, nullptr) == (1u << kUp), "d-pad up " + size);
    check(touch_mask(lay, {{d.x - d.r * 0.5f, d.y + d.r * 0.5f}}, nullptr) == ((1u << kDown) | (1u << kLeft)), "d-pad diagonal " + size);
    check(touch_mask(lay, {{d.x, d.y}}, nullptr) == 0, "d-pad centre presses nothing " + size);
    check(touch_mask(lay, {{w / 2, h / 2}}, nullptr) == 0, "middle of the picture is free " + size);
    uint16_t two = touch_mask(lay, {{d.x + d.r * 0.7f, d.y}, {lay[1].x, lay[1].y}}, nullptr);
    check(two == ((1u << kRight) | (1u << kA)), "two fingers: run right and jump " + size);
  }
}

// Minimal HTTP client for the send-server test (same sockets as the server).
static std::string http(int port, const std::string& request) {
#if defined(_WIN32)
  WSADATA wsa;
  WSAStartup(MAKEWORD(2, 2), &wsa);
#endif
  auto s = socket(AF_INET, SOCK_STREAM, 0);
  sockaddr_in a{};
  a.sin_family = AF_INET;
  a.sin_port = htons(static_cast<uint16_t>(port));
  inet_pton(AF_INET, "127.0.0.1", &a.sin_addr);
  std::string out;
  if (connect(s, reinterpret_cast<sockaddr*>(&a), sizeof a) == 0) {
    send(s, request.data(), static_cast<int>(request.size()), 0);
    char buf[4096];
    for (int n; (n = recv(s, buf, sizeof buf, 0)) > 0;) out.append(buf, static_cast<size_t>(n));
  }
#if defined(_WIN32)
  closesocket(s);
#else
  close(s);
#endif
  return out;
}

static void t_send(const fs::path& tmp) {
  section("send games from a phone (home network)");
  check(SendServer::safe_game_name("Neon Runner.nes") == "Neon Runner.nes", "plain game name kept");
  check(SendServer::safe_game_name("C:\\x\\..\\Ejderha Adası.SFC") == "Ejderha Adası.SFC", "folders stripped, UTF-8 kept");
  check(SendServer::safe_game_name("../../etc/passwd") == "", "not a game file refused");
  check(SendServer::safe_game_name("track 1.bin") == "track 1.bin" && SendServer::safe_game_name("yama.ips") == "yama.ips", "PS1 tracks and patches allowed");
  check(SendServer::safe_game_name("evil?.nes") == "evil_.nes", "reserved characters replaced");
  check(SendServer::safe_game_name("NeoGeo.zip") == "NeoGeo.zip" && SendServer::safe_game_name("oyunlar.zip") == "", "BIOS files allowed, other zips refused");
  check(system_file_name("BIOS_cd_u.BIN") == "bios_CD_U.bin" && system_file_name("oyun.bin").empty(), "BIOS names get the case the cores expect");
  check(SendServer::safe_game_name("...nes") == "" && SendServer::safe_game_name("") == "", "empty / dot names refused");
  check(SendServer::url_decode("Ejderha%20Adas%C4%B1.sfc") == "Ejderha Adası.sfc", "URL decoding (UTF-8)");
  check(SendServer::random_code().size() == 6 && SendServer::random_code() != SendServer::random_code(), "random 6-letter code");
  check(!SendServer::local_ip().empty(), "local address found (" + SendServer::local_ip() + ")");

  SendServer srv;
  fs::path dir = tmp / "sent";
  check(srv.start(dir, 18080) && srv.running(), "server starts");
  std::string url = srv.url();
  std::string code = url.substr(url.rfind('/', url.size() - 2) + 1);
  code.pop_back();
  check(url.starts_with("http://") && code.size() == 6, "address " + url);
  std::string page = http(srv.port(), "GET /" + code + "/ HTTP/1.1\r\nHost: x\r\n\r\n");
  check(page.starts_with("HTTP/1.1 200") && page.find("OmniPlay'e oyun gönder") != std::string::npos, "upload page served");
  check(http(srv.port(), "GET /wrong1/ HTTP/1.1\r\n\r\n").starts_with("HTTP/1.1 404"), "wrong code gets 404");
  std::string rom(5000, 'x');
  std::string put = "PUT /" + code + "/upload?name=Test%20Oyunu.nes HTTP/1.1\r\nHost: x\r\nContent-Length: " +
                    std::to_string(rom.size()) + "\r\n\r\n" + rom;
  check(http(srv.port(), put).starts_with("HTTP/1.1 200"), "upload accepted");
  check(fs::file_size(dir / "Test Oyunu.nes") == rom.size() && !fs::exists(dir / "Test Oyunu.nes.part"), "file saved whole");
  check(srv.received().size() == 1 && srv.received()[0] == "Test Oyunu.nes" && srv.take_new() == 1 && srv.take_new() == 0, "received list and new-file count");
  check(http(srv.port(), "PUT /" + code + "/upload?name=virus.exe HTTP/1.1\r\nContent-Length: 3\r\n\r\nabc").starts_with("HTTP/1.1 415"), "non-game file refused");
  check(!fs::exists(dir / "virus.exe"), "refused file not written");
  check(http(srv.port(), "PUT /" + code + "/upload?name=a.nes HTTP/1.1\r\n\r\n").starts_with("HTTP/1.1 411"), "upload without size refused");
  srv.stop();
  check(!srv.running() && http(srv.port(), "GET /" + code + "/ HTTP/1.1\r\n\r\n").empty(), "server stops listening");
}

void t_discord() {
  std::string f = discord::frame(1, "{}");
  check(f.size() == 10 && f[0] == 1 && f[1] == 0 && f[4] == 2 && f.substr(8) == "{}", "discord frame header: opcode, length, payload");
  auto hs = nlohmann::json::parse(discord::handshake_json("123"));
  check(hs["v"] == 1 && hs["client_id"] == "123", "discord handshake");
  discord::Activity a{"Captain Tsubasa", "PlayStation 2", 1700000000};
  auto j = nlohmann::json::parse(discord::activity_json(&a, 42, 7));
  check(j["cmd"] == "SET_ACTIVITY" && j["nonce"] == "7" && j["args"]["pid"] == 42, "discord activity command");
  check(j["args"]["activity"]["details"] == "Captain Tsubasa" && j["args"]["activity"]["state"] == "PlayStation 2" &&
            j["args"]["activity"]["timestamps"]["start"] == 1700000000 && j["args"]["activity"]["assets"]["large_image"] == "logo",
        "discord activity fields");
  auto c = nlohmann::json::parse(discord::activity_json(nullptr, 42, 8));
  check(c["args"]["activity"].is_null(), "discord clear sends a null activity");
  discord::Activity menu{"Oyun seçiyor", "", 0};
  auto m = nlohmann::json::parse(discord::activity_json(&menu, 1, 9));
  check(!m["args"]["activity"].contains("timestamps") && !m["args"]["activity"].contains("state"), "discord menu: no timer, no empty state");
  if (std::getenv("OMNIPLAY_DISCORD_LIVE")) {  // talks to the running Discord client: shows the presence for 8 s
    discord::Presence p;
    p.set({"Captain Tsubasa (test)", "PlayStation 2", static_cast<int64_t>(std::time(nullptr))});
    bool ok = false;
    for (int i = 0; i < 40 && !ok; ++i) {
      SDL_Delay(250);
      ok = p.connected();
    }
    check(ok, "discord live: connected and activity delivered");
    SDL_Delay(8000);
  }
}

int main(int, char**) {
  SDL_SetLogPriorities(SDL_LOG_PRIORITY_ERROR);
  fs::path tmp = fs::temp_directory_path() / ("omniplay-native-test-" + std::to_string(std::time(nullptr)));
  fs::create_directories(tmp);
  t_sha256();
  t_systems();
  t_text();
  t_pixels();
  t_library(tmp);
  t_menu(tmp);
  t_patch_zip();
  t_cheats(tmp);
  t_input();
  t_store_input(tmp);
  t_touch();
  t_send(tmp);
  t_core(tmp);
  t_discord();
  std::error_code ec;
  fs::remove_all(tmp, ec);
  std::printf("OmniPlay Native: %d passed, %d failed\n", g_pass, g_fail);
  return g_fail ? 1 : 0;
}
