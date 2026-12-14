"""Showcase screenshots for promo videos: the real UI with a library of made-up game titles.
Run: python tools/showcase.py [out_dir] [width] [height]   (headless; nothing is written next to the app)"""
import os
import sys
import tempfile
import time
from pathlib import Path

os.environ["SDL_VIDEODRIVER"] = "dummy"
os.environ["SDL_AUDIODRIVER"] = "dummy"
sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
import pygame  # noqa: E402
import omniplay as op  # noqa: E402

OUT = Path(sys.argv[1] if len(sys.argv) > 1 else "showcase")
W, H = (int(sys.argv[2]), int(sys.argv[3])) if len(sys.argv) > 3 else (1280, 720)
TMP = Path(tempfile.mkdtemp(prefix="omniplay-showcase-"))
for name in ("SETTINGS_PATH", "RECENT_PATH", "STATS_PATH", "ERROR_LOG"):
    setattr(op, name, TMP / getattr(op, name).name)
for name in ("SAVES", "STATES", "CHEATS"):
    setattr(op, name, TMP / name.lower())
op.DEFAULT_SETTINGS.update(check_updates=False, welcome_seen=True)

GAMES = ["Neon Runner.nes", "Pixel Kale.sfc", "Uzay Tavşanı.gba", "Kristal Mağarası.gb", "Retro Rally.md",
         "Gece Ninjası.pce", "Balon Avcısı.gbc", "Ejderha Adası.sfc", "Robot Fabrikası.sms", "Yıldız Pilotu.gg",
         "Gölge Şövalye.cue", "Turbo Kaykay.iso"]
lib = TMP / "Oyunlar"
lib.mkdir()
for g in GAMES:
    (lib / g).write_bytes(b"x")

OUT.mkdir(parents=True, exist_ok=True)
app = op.App(["omniplay"])
app.screen = pygame.display.set_mode((W, H))
app.settings["library_dirs"] = [str(lib)]
app.library = op.scan_library([str(lib)])
paths = {Path(g["path"]).stem: g["path"] for g in app.library}
app.stats = {paths["Neon Runner"]: {"secs": 4380, "last": int(time.time())},
             paths["Ejderha Adası"]: {"secs": 1500, "last": int(time.time()) - 86400},
             paths["Gölge Şövalye"]: {"secs": 9120, "last": int(time.time()) - 3600}}
app.settings["favorites"] = [paths["Neon Runner"], paths["Ejderha Adası"]]
for title in ("Ejderha Adası", "Gölge Şövalye", "Neon Runner"):  # oldest first: remember() puts the newest on top
    g = next(x for x in app.library if x["title"] == title)
    app.remember(Path(g["path"]), g["system"])
fonts = (app.f_big, app.f_mid, app.f_small)


def save(name, t=3.0):
    pygame.image.save(app.screen, str(OUT / name))


app.list_sel = 2
app.draw_menu(3.0)
save("1-kutuphane.png")
app.query = "ej"
app.draw_menu(3.5)
save("2-arama.png")
app.query = ""
app.tab = "favorites"
app.list_sel = 0
app.draw_menu(4.0)
save("3-favoriler.png")
app.tab = "library"
app.open_settings()
app.draw_menu(4.0)
app.settings_screen.draw(app.screen, fonts)
save("4-ayarlar.png")
app.settings_screen = None
app.open_controller()
app.controller_screen.draw(app.screen, fonts)
save("5-kol.png")
app.controller_screen = None
for i in range(48):  # backdrop loop for the video intro
    op.draw_backdrop(app.screen, i / 24)
    save(f"bg-{i:02d}.png")
pygame.quit()
print("showcase saved to", OUT.resolve())
