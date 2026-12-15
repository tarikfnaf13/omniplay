"""OmniPlay desktop test suite. Run:  python tests/run_tests.py   (needs the cores/ folder for the boot tests)

Every check is counted; the run ends with "N passed, M failed" and exit code 1 on any failure.
The app runs headless (SDL dummy drivers) and all files it writes go to a temporary folder.
"""
import os
import random
import sys
import tempfile
import time

sys.stdout.reconfigure(encoding="utf-8", errors="replace")
import traceback
from pathlib import Path

os.environ["SDL_VIDEODRIVER"] = "dummy"
os.environ["SDL_AUDIODRIVER"] = "dummy"
ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT))

import pygame  # noqa: E402
import omniplay as op  # noqa: E402

TMP = Path(tempfile.mkdtemp(prefix="omniplay-test-"))
for name in ("SETTINGS_PATH", "RECENT_PATH", "STATS_PATH", "ERROR_LOG"):
    setattr(op, name, TMP / getattr(op, name).name)
for name in ("SAVES", "STATES", "CHEATS"):
    setattr(op, name, TMP / name.lower())
op.DEFAULT_SETTINGS["check_updates"] = False
op.DEFAULT_SETTINGS["welcome_seen"] = True

passed = failed = 0


def check(cond, name):
    global passed, failed
    if cond:
        passed += 1
    else:
        failed += 1
        print("  FAIL " + name)


_mark = [0]


def section(title):
    if _mark[0] != passed + failed:
        print(f"    {passed + failed - _mark[0]} checks")
    _mark[0] = passed + failed
    print(f"- {title}")


# NES test ROM (same as the mobile e2e): waits for the PPU, paints the backdrop blue, loops.
def test_rom() -> bytes:
    code = [0x78, 0xD8, 0xA2, 0x40, 0x8E, 0x17, 0x40, 0xA2, 0xFF, 0x9A,
            0x2C, 0x02, 0x20, 0x10, 0xFB, 0x2C, 0x02, 0x20, 0x10, 0xFB,
            0xA9, 0x3F, 0x8D, 0x06, 0x20, 0xA9, 0x00, 0x8D, 0x06, 0x20, 0xA9, 0x12, 0x8D, 0x07, 0x20,
            0xA9, 0x00, 0x8D, 0x06, 0x20, 0x8D, 0x06, 0x20, 0xA9, 0x08, 0x8D, 0x01, 0x20]
    loop = 0xC000 + len(code)
    code += [0x4C, loop & 0xFF, loop >> 8, 0x40]
    rti = loop + 3
    prg = bytearray(16384)
    prg[:len(code)] = bytes(code)
    prg[0x3FFA:0x4000] = bytes([rti & 0xFF, rti >> 8, 0x00, 0xC0, rti & 0xFF, rti >> 8])
    return bytes([0x4E, 0x45, 0x53, 0x1A, 1, 1] + [0] * 10) + bytes(prg) + bytes(8192)


# ───────────── pure functions ─────────────

def t_systems():
    section("extension → system/core table")
    for ext, (system, core) in op.SYSTEMS.items():
        check(ext.startswith(".") and ext == ext.lower(), f"{ext} is a lower-case extension")
        check(system in op.SYSTEM_COLORS, f"{ext}: system {system} has a badge colour")
        check(core.endswith("_libretro.dll"), f"{ext}: core name {core}")
    cs = op.core_systems()
    check(len(cs) == len({c for _, c in op.SYSTEMS.values()}), "core_systems lists every core once")
    for core, systems in cs.items():
        check(len(systems) == len(set(systems)), f"{core}: systems not repeated")


def t_clean_title():
    section("clean_title")
    cases = {
        "Super Mario Bros. (World) [!]": "Super Mario Bros. (World)",
        "Sonic [a1][!]": "Sonic",
        "Tetris": "Tetris",
        "SLUS_012.34 Crash Bandicoot": "Crash Bandicoot",
        "SLES-123.45 Tekken 3": "Tekken 3",
        "SCUS_944.26": "SCUS_944.26",
        "[!]": "[!]",
        "Zelda [T+Tur]": "Zelda",
        "Kirby's Adventure (USA)": "Kirby's Adventure (USA)",
        "Captain Tsubasa III [b]": "Captain Tsubasa III",
        "  Spaces  ": "Spaces",
        "Game [x] (Rev 1) [y]": "Game (Rev 1)",
        "Çılgın Türk Oyunu [TR]": "Çılgın Türk Oyunu",
        "a": "a",
        "SLPS_000.01 Japanese Title": "Japanese Title",
        "Mega Man 2 [o1]": "Mega Man 2",
        "Pokemon Red [S][!]": "Pokemon Red",
        "Street Fighter II' (Japan)": "Street Fighter II' (Japan)",
        "R-Type [h1C]": "R-Type",
        "ABCD_123.45": "ABCD_123.45",
    }
    for raw, want in cases.items():
        check(op.clean_title(raw) == want, f"clean_title({raw!r}) == {want!r}, got {op.clean_title(raw)!r}")


def t_versions():
    section("version_tuple / pick_update")
    cases = [("0.1.0", (0, 1, 0)), ("v0.2.0", (0, 2, 0)), ("V1.2", (1, 2, 0)), ("2", (2, 0, 0)),
             ("1.10.3", (1, 10, 3)), ("0.2.0-beta", (0, 2, 0)), ("v3.0.0rc1", (3, 0, 1)), (" 1.0.0 ", (1, 0, 0))]
    for v, want in cases:
        check(op.version_tuple(v) == want, f"version_tuple({v!r})")
    order = ["0.0.9", "0.1.0", "0.1.1", "0.2.0", "0.10.0", "1.0.0", "1.0.1", "2.0.0"]
    for a, b in zip(order, order[1:]):
        check(op.version_tuple(a) < op.version_tuple(b), f"{a} < {b}")
    asset = {"name": "OmniPlay-Setup-9.9.9.exe", "browser_download_url": "https://x/setup.exe"}
    newer = op.pick_update({"tag_name": "v9.9.9", "assets": [asset], "html_url": "https://x/rel"})
    check(newer.get("version") == "9.9.9" and newer["url"].endswith("setup.exe"), "newer release is offered")
    check(op.pick_update({"tag_name": f"v{op.APP_VERSION}", "assets": [asset]}) == {}, "same version is not offered")
    check(op.pick_update({"tag_name": "v0.0.1", "assets": [asset]}) == {}, "older version is not offered")
    check(op.pick_update({}) == {}, "empty release data is ignored")
    no_setup = op.pick_update({"tag_name": "v9.9.9", "assets": [{"name": "OmniPlay-portable.zip"}]})
    check(no_setup.get("url") == "", "release without a setup exe gives no download url")
    zipped = op.pick_update({"tag_name": "v9.9.9", "assets": [{"name": "source.zip"}, asset]})
    check(zipped.get("url") == "https://x/setup.exe", "setup exe is picked among other assets")


def make_ips(records, rle=()):
    out = bytearray(b"PATCH")
    for off, data in records:
        out += off.to_bytes(3, "big") + len(data).to_bytes(2, "big") + data
    for off, run, val in rle:
        out += off.to_bytes(3, "big") + b"\0\0" + run.to_bytes(2, "big") + bytes([val])
    return bytes(out + b"EOF")


def t_ips():
    section("IPS patches (random, deterministic)")
    rng = random.Random(1234)
    for n in range(40):
        size = rng.randint(16, 4096)
        data = bytearray(rng.getrandbits(8) for _ in range(size))
        want = bytearray(data)
        recs, rles = [], []
        for _ in range(rng.randint(1, 6)):
            off = rng.randint(0, size + 64)
            chunk = bytes(rng.getrandbits(8) for _ in range(rng.randint(1, 40)))
            recs.append((off, chunk))
        if n % 3 == 0:
            rles.append((rng.randint(0, size), rng.randint(1, 50), rng.getrandbits(8)))
        for off, chunk in recs:
            if off + len(chunk) > len(want):
                want.extend(b"\0" * (off + len(chunk) - len(want)))
            want[off:off + len(chunk)] = chunk
        for off, run, val in rles:
            if off + run > len(want):
                want.extend(b"\0" * (off + run - len(want)))
            want[off:off + run] = bytes([val]) * run
        count = op.apply_ips(data, make_ips(recs, rles))
        check(data == want and count == len(recs) + len(rles), f"random IPS #{n}")
    try:
        op.apply_ips(bytearray(10), b"NOPE")
        check(False, "invalid IPS header is rejected")
    except ValueError:
        check(True, "invalid IPS header is rejected")
    check(op.apply_ips(bytearray(4), b"PATCHEOF") == 0, "empty IPS applies nothing")


def t_cheats():
    section("RetroArch .cht parsing")
    text = 'cheats = 3\ncheat0_desc = "Sonsuz can"\ncheat0_code = "AAAA-BBBB"\ncheat0_enable = true\n' \
           'cheat1_desc = "Boş"\ncheat1_code = ""\ncheat2_code = "1234"\ncheat2_enable = false\n'
    c = op.parse_cht(text)
    check(len(c) == 2, "empty code is skipped")
    check(c[0] == {"desc": "Sonsuz can", "code": "AAAA-BBBB", "enabled": True}, "first cheat parsed")
    check(c[1]["desc"] == "Hile 3" and not c[1]["enabled"], "missing desc gets a default name")
    check(op.parse_cht("") == [], "empty file")
    check(op.parse_cht("cheats = \n") == [], "blank count")
    for n in range(1, 21):
        body = f"cheats = {n}\n" + "".join(f'cheat{i}_desc = "C{i}"\ncheat{i}_code = "{i:04X}"\ncheat{i}_enable = {"true" if i % 2 else "false"}\n'
                                         for i in range(n))
        got = op.parse_cht(body)
        check(len(got) == n and all(g["enabled"] == bool(i % 2) for i, g in enumerate(got)), f"{n} cheats round trip")


def t_bindings():
    section("controller labels")
    pygame.init()
    for style in ("xbox", "ps", "nintendo"):
        for name in ("a", "b", "x", "y", "lb", "rb", "start", "back"):
            check(op.binding_label(f"cbtn:{name}", style) not in ("", None), f"{style} button {name}")
        for d in ("up", "down", "left", "right"):
            check(op.binding_label(f"cbtn:{d}", style).startswith("D-pad"), f"{style} d-pad {d}")
        for trig in ("lt", "rt"):
            check(op.binding_label(f"caxis:{trig}:+", style) != "", f"{style} trigger {trig}")
    for axis in range(6):
        for sign in "+-":
            check(op.binding_label(f"axis:{axis}:{sign}") != "", f"raw axis {axis}{sign}")
    check(op.binding_label("axis:4:+") == "LT" and op.binding_label("axis:5:+") == "RT", "raw triggers")
    for b in range(12):
        check(op.binding_label(f"btn:{b}") == f"Buton {b}", f"raw button {b}")
    for h in ("up", "down", "left", "right"):
        check(op.binding_label(f"hat:{h}") == f"D-pad {op.HAT_ARROWS[h]}", f"hat {h}")
    check(op.binding_label(None) == "—", "unbound")
    for key in (pygame.K_UP, pygame.K_RETURN, pygame.K_RSHIFT, pygame.K_z, pygame.K_x, pygame.K_SPACE):
        check(len(op.short_label(key)) <= 6, f"short key label {pygame.key.name(key)}")
    for name, want in [("Xbox Wireless Controller", "ps"), ("DualSense Wireless Controller", "ps"),
                       ("PS4 Controller", "ps"), ("Nintendo Switch Pro Controller", "nintendo"),
                       ("Joy-Con (L/R)", "nintendo"), ("Xbox 360 Controller", "xbox"), ("8BitDo SN30", "xbox"),
                       ("Generic USB Joystick", "xbox"), ("Sony PLAYSTATION(R)3 Controller", "ps")]:
        check(op.pad_style(name) == want, f"pad_style({name})")
    # Every default binding has a readable label in every style.
    for style in ("xbox", "ps", "nintendo"):
        for bid, binding in op.DEFAULT_PAD.items():
            check(op.binding_label(binding, style) not in ("", "None"), f"{style} default pad {bid}")


def t_playtime():
    section("fmt_playtime")
    cases = [(0, ""), (1, "<1 dk"), (59, "<1 dk"), (60, "1 dk"), (119, "1 dk"), (600, "10 dk"), (3599, "59 dk"),
             (3600, "1 sa 00 dk"), (3660, "1 sa 01 dk"), (7322, "2 sa 02 dk"), (36000, "10 sa 00 dk"), (90061, "25 sa 01 dk")]
    for secs, want in cases:
        check(op.fmt_playtime(secs) == want, f"fmt_playtime({secs}) == {want!r}")


def t_settings():
    section("settings load/save")
    op.SETTINGS_PATH.unlink(missing_ok=True)
    s = op.load_settings()
    check(s["volume"] == 80 and s["favorites"] == [], "defaults without a file")
    op.SETTINGS_PATH.write_text("{not json", encoding="utf-8")
    check(op.load_settings()["scale"] == 3, "corrupt file falls back to defaults")
    op.write_json(op.SETTINGS_PATH, {"volume": 35, "unknown_key": 1, "keys": {"0": 120}})
    s = op.load_settings()
    check(s["volume"] == 35, "saved value is read")
    check("unknown_key" not in s, "unknown keys are dropped")
    check(s["keys"]["0"] == 120 and len(s["keys"]) == len(op.DEFAULT_SETTINGS["keys"]), "key map merges")
    op.write_json(op.SETTINGS_PATH, {"pad": {"0": 3}})
    check(op.load_settings()["pad"]["0"] == "btn:3", "old numeric pad binding is upgraded")
    op.SETTINGS_PATH.write_bytes(b"\xef\xbb\xbf" + b'{"volume": 12}')
    check(op.load_settings()["volume"] == 12, "UTF-8 BOM is accepted")
    op.SETTINGS_PATH.unlink()
    check(not Path(str(op.SETTINGS_PATH) + ".tmp").exists(), "write_json leaves no temp file")


def t_library():
    section("library scan")
    lib = TMP / "lib"
    (lib / "sub" / "deeper").mkdir(parents=True, exist_ok=True)
    made = []
    for i, ext in enumerate(op.SYSTEMS):
        folder = lib if i % 3 == 0 else lib / "sub" if i % 3 == 1 else lib / "sub" / "deeper"
        p = folder / f"Game {i:02d} [!]{ext.upper() if i % 2 else ext}"
        p.write_bytes(b"x")
        made.append(p)
    for junk in ("readme.txt", "cover.png", "save.srm", "game.zip7"):
        (lib / junk).write_bytes(b"x")
    games = op.scan_library([str(lib), str(lib), str(TMP / "missing")])
    check(len(games) == len(made), f"finds every supported file once ({len(games)}/{len(made)})")
    check([g["title"] for g in games] == sorted(g["title"] for g in games), "sorted by title")
    for p in made:
        g = next((g for g in games if Path(g["path"]) == p), None)
        check(g is not None and g["system"] == op.SYSTEMS[p.suffix.lower()][0] and "[" not in g["title"], f"scan {p.name}")


def t_profile():
    section("device profile (auto optimisation)")
    machines = [  # (cores, ram GB, cpu test ms, screen) -> expected tier
        ((16, 32, 10, (2560, 1440)), "guclu"), ((12, 16, 14, (1920, 1080)), "guclu"), ((8, 16, 20, (3840, 2160)), "guclu"),
        ((8, 8, 30, (1920, 1080)), "orta"), ((6, 8, 40, (1920, 1080)), "orta"), ((4, 8, 50, (1366, 768)), "orta"),
        ((4, 16, 20, (1920, 1080)), "guclu"), ((4, 4, 70, (1366, 768)), "zayif"), ((2, 4, 90, (1366, 768)), "zayif"),
        ((2, 2, 150, (1280, 720)), "zayif"), ((2, 0, 40, (1366, 768)), "zayif"), ((8, 0, 15, (1920, 1080)), "guclu"),
    ]
    for (cores, ram, bench, desk), want in machines:
        info = {"cores": cores, "ram_gb": ram, "bench_ms": bench, "desktop": desk}
        tier = op.device_tier(info)
        check(tier == want, f"{cores} cores/{ram} GB/{bench} ms -> {want} (got {tier})")
        t = op.tuned_settings(info, tier)
        w, h = desk
        check(t["scale"] in (2, 3, 4) and (256 * t["scale"] <= w or t["scale"] == 2), f"{desk}: window scale {t['scale']} fits")
        check(t["ps2_threads"] in (2, 3, 4, 6, 8) and t["ps2_threads"] <= max(2, cores - 2), f"{cores} cores: {t['ps2_threads']} PS2 threads")
        check(t["latency"] in op.LATENCY and t["ff_speed"] in (2, 3, 4, 6), f"{tier}: latency/ff values are valid options")
        check(t["ui_effects"] == (tier != "zayif"), f"{tier}: menu effects {'on' if t['ui_effects'] else 'off'}")
        check(set(t) <= set(op.DEFAULT_SETTINGS), "tuned keys are real settings")
    check(op.tuned_settings({"desktop": (3840, 2160), "cores": 8}, "guclu")["scale"] == 4, "4K screen gets the biggest window")
    check(op.tuned_settings({"desktop": (1366, 768), "cores": 4}, "orta")["scale"] == 2, "small laptop gets 2x")
    check(op.tuned_settings({"desktop": (1920, 1080), "cores": 8}, "zayif")["smooth"] is False, "weak PC: no smoothing")
    info = op.measure_device()
    check(info["cores"] >= 1 and info["bench_ms"] > 0 and len(info["desktop"]) == 2, f"measure_device works: {op.device_summary(info)}")
    check(op.device_tier(info) in op.PROFILES, "this PC gets a tier")


# ───────────── the app ─────────────

SIZES = [(640, 480), (800, 600), (960, 720), (1280, 720), (1366, 768), (1920, 1080), (720, 1280), (2560, 1440)]


def nonblank(surface) -> bool:
    small = pygame.transform.smoothscale(surface, (16, 16))
    return len({small.get_at((x, y))[:3] for x in range(16) for y in range(16)}) > 4


def t_screens(app):
    section("every screen at every window size")
    for size in SIZES:
        app.screen = pygame.display.set_mode(size)
        for name, opener in [("menu", None), ("settings", app.open_settings), ("controller", app.open_controller),
                             ("cores", app.open_cores), ("help", None), ("about", None), ("welcome", None)]:
            try:
                app.settings_screen = app.controller_screen = app.cores_screen = app.cheat_screen = None
                app.help = app.about = False
                if opener:
                    opener()
                app.draw_menu(12.3)
                fonts = (app.f_big, app.f_mid, app.f_small)
                for scr in (app.cores_screen, app.controller_screen, app.settings_screen):
                    if scr:
                        scr.draw(app.screen, fonts)
                        break
                if name == "help":
                    app.draw_help()
                elif name == "about":
                    app.overlay("OMNIPLAY", ["satır 1", "satır 2"])
                elif name == "welcome":
                    app.overlay("HOŞ GELDİN", ["a"] * 7)
                app.toast("Test bildirimi")
                app.draw_toasts()
                check(nonblank(app.screen), f"{name} {size[0]}x{size[1]} draws")
            except Exception:
                check(False, f"{name} {size[0]}x{size[1]} raised:\n{traceback.format_exc()}")
    app.settings_screen = app.controller_screen = app.cores_screen = None


def t_menu_states(app):
    section("menu states")
    app.screen = pygame.display.set_mode((960, 720))
    lib = op.scan_library([str(TMP / "lib")])
    for tab in ("library", "recent", "favorites"):
        for query in ("", "game 0", "zzz-yok"):
            for n in (0, 1, len(lib)):
                app.library = lib[:n]
                app.tab, app.query, app.list_sel = tab, query, 0
                try:
                    app.draw_menu(1.0)
                    check(True, "")
                except Exception:
                    check(False, f"menu {tab}/{query!r}/{n}:\n{traceback.format_exc()}")
    app.library = lib
    app.tab, app.query = "library", ""
    for sel in (0, 5, len(lib) - 1, 999):
        app.list_sel = sel
        app.draw_menu(1.0)
        check(0 <= app.list_sel < max(1, len(app.visible_games())), f"selection {sel} is clamped")
    app.settings["favorites"] = [lib[0]["path"]]
    app.update_info = {"version": "9.9.9", "url": "", "page": ""}
    app.pending_ips = Path("x.ips")
    app.draw_menu(2.0)
    check(nonblank(app.screen), "menu with favourite, update banner and pending patch")
    app.update_info, app.pending_ips = {}, None
    for t in (0.0, 0.5, 1.0, 99.9, 9999.0):
        op.draw_backdrop(app.screen, t)
        check(nonblank(app.screen), f"backdrop at t={t}")


def t_carousel(app):
    section("system carousel, detail panel and mouse")
    app.screen = pygame.display.set_mode((960, 720))
    lib = op.scan_library([str(TMP / "lib")])
    app.library, app.query, app.tab, app.sys_filter = lib, "", "library", ""
    views = app.views()
    check(views[:3] == [("library", ""), ("recent", ""), ("favorites", "")], "carousel starts with all / recent / favourites")
    systems = {g["system"] for g in lib}
    check({v[1] for v in views[3:]} == systems, "one carousel card per system in the library")
    for k in range(len(views)):
        app.switch_tab(1)
    check((app.tab, app.sys_filter) == ("library", ""), "stepping right wraps round to all games")
    app.switch_tab(-1)
    check(app.view_index() == len(views) - 1, "stepping left from the first card goes to the last")
    for i, (tab, sysc) in enumerate(views):
        app.set_view(i)
        games = app.visible_games()
        if sysc:
            check(games and all(g["system"] == sysc for g in games), f"{sysc} card lists only {sysc} games")
        try:
            for t in (1.0, 1.1, 1.2):
                app.draw_menu(t)
            check(nonblank(app.screen), f"carousel card {tab}/{sysc or '-'} draws")
        except Exception:
            check(False, f"carousel {tab}/{sysc}:\n{traceback.format_exc()}")
    app.set_view(0)
    app.list_sel = 0
    app.draw_menu(2.0)
    rows = [r for r, (kind, _) in app.menu_hits if kind == "game"]
    check(len(rows) >= 2, "game rows are clickable")
    opened = []
    real_open = app.open_file
    app.open_file = lambda path: opened.append(path)
    try:
        click = lambda pos, b=1: app.handle_event(pygame.event.Event(pygame.MOUSEBUTTONDOWN, button=b, pos=pos))
        click(rows[1].center)
        check(app.list_sel == 1 and not opened, "first click selects a game")
        click(rows[1].center)
        check(len(opened) == 1, "second click on the selected game starts it")
        app.draw_menu(2.1)
        play = next(r for r, (kind, _) in app.menu_hits if kind == "play")
        click(play.center)
        check(len(opened) == 2, "OYNA button starts the highlighted game")
        fav = next(r for r, (kind, _) in app.menu_hits if kind == "fav")
        before = len(app.settings["favorites"])
        click(fav.center)
        check(len(app.settings["favorites"]) != before, "star button toggles the favourite")
        click(fav.center)
        cards = [(r, v) for r, (kind, v) in app.menu_hits if kind == "view"]
        r, v = next((r, v) for r, v in cards if v != app.view_index())
        click(r.center)
        check(app.view_index() == v, "clicking a carousel card switches the view")
        click((10, 10), b=5)
        check(True, "mouse wheel scrolls without errors")
        app.handle_event(pygame.event.Event(pygame.JOYBUTTONDOWN, button=5, instance_id=-1))
        check(app.view_index() == (v + 1) % len(views), "RB moves to the next system")
    finally:
        app.open_file = real_open
    for size in ((640, 480), (3840, 2160)):
        app.screen = pygame.display.set_mode(size)
        app.draw_menu(3.0)
        check(nonblank(app.screen), f"carousel menu at {size[0]}x{size[1]}")
    app.set_view(0)
    check(op.initials("Neon Runner") == "NR" and op.initials("Tetris") == "TE", "cover initials")
    check(op.fmt_ago(0) == "—" and op.fmt_ago(time.time()) == "bugün", "last played text")
    f = app.f_small
    check(f.size(op.fit_text(f, "x" * 300, 120))[0] <= 120, "long titles are cut to fit")


def t_boot(app):
    section("cores boot the NES test ROM")
    dll = op.find_core("fceumm_libretro.dll")
    check(dll is not None, "fceumm core is present")
    if not dll:
        return
    rom = TMP / "OmniPlay Test.nes"
    rom.write_bytes(test_rom())
    app.open_file(rom)
    check(app.core is not None, "open_file starts the core")
    if not app.core:
        return
    for _ in range(90):
        app.core.run()
    f = app.core.frame
    check(f is not None and f.get_width() >= 256, "core produced a frame")
    if f:
        r, g, b = f.get_at((f.get_width() // 2, f.get_height() // 3))[:3]
        check(b > 150 and r < 120, f"test picture is blue (got {r},{g},{b})")
    for size in SIZES[:4]:
        app.screen = pygame.display.set_mode(size)
        for aspect in ("orijinal", "4:3", "doldur"):
            for smooth in (False, True):
                app.settings["aspect"], app.settings["smooth"] = aspect, smooth
                try:
                    app.draw_game()
                    sw, sh = app.screen.get_size()
                    r, g, b = app.screen.get_at((sw // 2, sh // 3))[:3]
                    check(b > 150 and r < 120, f"game picture shown {size} {aspect} smooth={smooth}: {(r, g, b)} frame={app.core.frame.get_at((10, 10))}")
                except Exception:
                    check(False, f"draw_game {size} {aspect} {smooth}:\n{traceback.format_exc()}")
    app.paused = True
    app.draw_game()
    check(True, "pause overlay draws")
    app.paused = False
    check(str(rom) in [r.get("path", r) if isinstance(r, dict) else r for r in app.recent] or len(app.recent) > 0, "game is remembered as recent")
    app.close_game()
    check(app.core is None, "close_game returns to the menu")
    app.open_file(TMP / "nope.xyz")
    check(app.core is None, "unsupported file does not start a core")
    app.open_file(TMP / "missing.nes")
    check(app.core is None, "missing file does not start a core")


def t_profile_app(app):
    section("profile in the app")
    app.settings["device_profile"] = "zayif"
    app.apply_profile(quiet=True)
    check(app.settings["latency"] == "yuksek" and op.EFFECTS["on"] is False, "pinning Zayıf applies light settings")
    op.draw_backdrop(app.screen, 1.0)
    a = pygame.image.tostring(app.screen, "RGB")
    op.draw_backdrop(app.screen, 9.0)
    check(a == pygame.image.tostring(app.screen, "RGB"), "effects off: backdrop is static")
    app.settings["device_profile"] = "guclu"
    app.apply_profile(quiet=True)
    check(app.settings["latency"] == "dusuk" and op.EFFECTS["on"] is True, "pinning Güçlü applies fast settings")
    check(app.profile_text() == "Güçlü", "profile label")
    app.auto_tune()
    check(app.settings["device_profile"] == "otomatik" and app.profile_text().startswith("Otomatik ("), "re-tune returns to automatic")
    app.open_settings()
    labels = [r[1] for r in app.settings_screen.rows]
    check("Cihaz profili" in labels and "Bu bilgisayara göre yeniden ayarla" in labels, "PERFORMANS rows in settings")
    i = labels.index("Cihaz profili")
    app.settings_screen.sel = i
    app.settings_screen.change(1)
    check(app.settings["device_profile"] in op.PROFILES, "cycling the profile row changes it")
    app.settings_screen = None
    fresh = op.SETTINGS_PATH.exists()
    check(fresh, "settings were saved")


def main():
    started = time.time()
    t_systems()
    t_clean_title()
    t_versions()
    t_ips()
    t_cheats()
    t_bindings()
    t_playtime()
    t_settings()
    t_library()
    t_profile()
    app = op.App(["omniplay"])
    app.settings["library_dirs"] = [str(TMP / "lib")]
    t_screens(app)
    t_menu_states(app)
    t_carousel(app)
    t_boot(app)
    t_profile_app(app)
    pygame.quit()
    section("done")
    print(f"OmniPlay PC: {passed} passed, {failed} failed ({time.time() - started:.1f} s)")
    sys.exit(1 if failed else 0)


if __name__ == "__main__":
    main()
