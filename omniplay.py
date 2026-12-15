"""
OmniPlay - drop a ROM, play the game (pygame + libretro cores).

A small libretro front-end: it loads emulator cores (cores/*.dll) directly and runs
them inside its own window, like a stand-alone emulator.

- NES  (.nes .fds .unf)          -> fceumm core
- SNES (.sfc .smc)               -> snes9x core
- PS1  (.cue .chd .pbp .m3u)     -> mednafen_psx core (needs your own PS1 BIOS in system/)
- PS2  (.iso)                    -> LRPS2 core in software rendering (your own PS2 BIOS in system/pcsx2/bios);
                                    optional: hand off to PCSX2 instead (Settings > PS2)
- Mega Drive / Master System / Game Gear (.md .gen .smd .sms .gg .sg) -> genesis_plus_gx core
- Game Boy / Color (.gb .gbc) -> gambatte core · GBA (.gba) -> mgba core · PC Engine (.pce) -> mednafen_pce_fast

Drop a ROM onto the window or onto the .exe. An .ips file with the same name next to
the ROM (or an .ips dropped just before the ROM) is applied in memory; the ROM file on
disk is never changed. Settings (F3): video, audio, controls (remappable), game.
Ships no ROMs, BIOS or game art. UI text is Turkish; code and comments are English.
"""

import ctypes as C
import json
import math
import os
import subprocess
import sys
import threading
import urllib.request
import zipfile
import io
import time
import warnings
from collections import deque
from pathlib import Path

import pygame

with warnings.catch_warnings():
    warnings.simplefilter("ignore", DeprecationWarning)
    try:
        import audioop  # fast volume scaling; deprecated but present in Python 3.12
    except ImportError:
        audioop = None

try:
    from pygame._sdl2 import audio as sdl_audio
except ImportError:
    sdl_audio = None

try:
    from pygame._sdl2 import controller as sdl_ctrl  # standard layout for Xbox / PlayStation / Switch pads
except ImportError:
    sdl_ctrl = None

# ───────────────────────── Paths ─────────────────────────

BASE = Path(sys.executable).parent if getattr(sys, "frozen", False) else Path(__file__).resolve().parent
CORES = BASE / "cores"
SYSTEM_DIR = BASE / "system"
SAVES = BASE / "saves"
STATES = BASE / "states"
CHEATS = BASE / "cheats"
MESEN_CHEATS = Path.home() / "Documents" / "Mesen2" / "Cheats"
RECENT_PATH = BASE / "recent.json"
SETTINGS_PATH = BASE / "settings.json"
STATS_PATH = BASE / "stats.json"
ERROR_LOG = BASE / "error.log"
APP_VERSION = "0.3.0"
UPDATE_REPO = "tarikfnaf13/omniplay"  # GitHub repo whose Releases carry OmniPlay-Setup-<version>.exe
CORE_URL = "https://buildbot.libretro.com/nightly/windows/x86_64/latest/{name}.zip"
PCSX2_BIOS_DIR = Path.home() / "Documents" / "PCSX2" / "bios"
RA_CORES = Path(r"C:\Program Files (x86)\Steam\steamapps\common\RetroArch\cores")

SYSTEMS = {
    ".nes": ("NES", "fceumm_libretro.dll"), ".fds": ("NES", "fceumm_libretro.dll"),
    ".unf": ("NES", "fceumm_libretro.dll"),
    ".sfc": ("SNES", "snes9x_libretro.dll"), ".smc": ("SNES", "snes9x_libretro.dll"),
    ".cue": ("PS1", "mednafen_psx_libretro.dll"), ".chd": ("PS1", "mednafen_psx_libretro.dll"),
    ".pbp": ("PS1", "mednafen_psx_libretro.dll"), ".m3u": ("PS1", "mednafen_psx_libretro.dll"),
    ".iso": ("PS2", "pcsx2_libretro.dll"),
    # Sega 8/16-bit
    ".md": ("MD", "genesis_plus_gx_libretro.dll"), ".gen": ("MD", "genesis_plus_gx_libretro.dll"),
    ".smd": ("MD", "genesis_plus_gx_libretro.dll"), ".sms": ("SMS", "genesis_plus_gx_libretro.dll"),
    ".gg": ("GG", "genesis_plus_gx_libretro.dll"), ".sg": ("SMS", "genesis_plus_gx_libretro.dll"),
    # Nintendo handhelds
    ".gb": ("GB", "gambatte_libretro.dll"), ".gbc": ("GBC", "gambatte_libretro.dll"),
    ".gba": ("GBA", "mgba_libretro.dll"),
    # NEC
    ".pce": ("PCE", "mednafen_pce_fast_libretro.dll"),
}

W0, H0 = 960, 720

# ───────────────────────── look ─────────────────────────
# Colour tokens: a new brand palette only has to change these.
THEME = {
    "sky_top": (8, 12, 48), "sky_mid": (14, 24, 96), "sky_low": (4, 6, 26),
    "accent": (79, 116, 255), "accent2": (143, 208, 255), "sun": (90, 130, 255),
    "text": (240, 244, 255), "muted": (169, 181, 227), "dim": (110, 120, 170),
    "panel": (8, 12, 46, 190), "panel_edge": (110, 140, 255, 110), "select": (40, 70, 200),
}
SYSTEM_COLORS = {
    "NES": (230, 70, 70), "SNES": (150, 110, 240), "PS1": (90, 140, 255), "PS2": (60, 110, 230),
    "MD": (60, 70, 90), "SMS": (220, 60, 90), "GG": (60, 170, 200), "GB": (130, 170, 60),
    "GBC": (200, 90, 200), "GBA": (110, 90, 230), "PCE": (240, 140, 50),
}
ASSETS = Path(getattr(sys, "_MEIPASS", BASE)) / "assets"
_look_cache: dict = {}
EFFECTS = {"on": True}  # menu animation; off on weak PCs (settings: ui_effects)


def brand_font(file: str, size: int, bold: bool = False) -> pygame.font.Font:
    """The brand typeface from assets/fonts (Russo One / Chakra Petch, SIL OFL); a system font if it is missing."""
    try:
        return pygame.font.Font(str(ASSETS / "fonts" / file), size)
    except (OSError, pygame.error):
        return pygame.font.SysFont("segoeui,arial", size, bold=bold)


def _vgradient(size, stops) -> pygame.Surface:
    """Vertical gradient through [(pos 0..1, rgb), ...]."""
    w, h = size
    surf = pygame.Surface((1, h))
    for y in range(h):
        k = y / max(1, h - 1)
        for (p0, c0), (p1, c1) in zip(stops, stops[1:]):
            if p0 <= k <= p1:
                f = (k - p0) / max(1e-6, p1 - p0)
                surf.set_at((0, y), [int(a + (b - a) * f) for a, b in zip(c0, c1)])
                break
    return pygame.transform.scale(surf, (w, h))


def _glow(radius: int, color) -> pygame.Surface:
    """Soft round light, cached per radius/colour."""
    key = ("glow", radius, color)
    if key not in _look_cache:
        surf = pygame.Surface((radius * 2, radius * 2), pygame.SRCALPHA)
        for r in range(radius, 0, -2):
            a = int(70 * (1 - r / radius) ** 2)
            pygame.draw.circle(surf, (*color, a), (radius, radius), r)
        _look_cache[key] = surf
    return _look_cache[key]


def draw_backdrop(s: pygame.Surface, t: float) -> None:
    """Brand backdrop: the wavy OmniPlay wallpaper scaled to cover the window, darkened for legibility,
    with a soft light drifting across it. Falls back to a navy gradient when the image is missing."""
    sw, sh = s.get_size()
    key = ("bg", sw, sh)
    if key not in _look_cache:
        _look_cache.clear()
        bg = None
        try:
            img = pygame.image.load(str(ASSETS / "wallpaper.png")).convert()
            k = max(sw / img.get_width(), sh / img.get_height())
            img = pygame.transform.smoothscale(img, (int(img.get_width() * k) + 1, int(img.get_height() * k) + 1))
            bg = pygame.Surface((sw, sh))
            bg.blit(img, ((sw - img.get_width()) // 2, (sh - img.get_height()) // 2))
        except (pygame.error, FileNotFoundError):
            bg = _vgradient((sw, sh), [(0, THEME["sky_top"]), (0.6, THEME["sky_mid"]), (1, THEME["sky_low"])])
        shade = _vgradient((sw, sh), [(0, (0, 0, 0)), (1, (0, 0, 0))])
        shade.set_alpha(110)
        bg.blit(shade, (0, 0))
        _look_cache[key] = bg
    s.blit(_look_cache[key], (0, 0))
    if not EFFECTS["on"]:  # weak PCs: static backdrop
        return
    glow = _glow(int(sh * 0.5), (40, 70, 200))
    x = int(sw * (0.5 + 0.35 * math.sin(t * 0.15)))
    y = int(sh * (0.45 + 0.15 * math.cos(t * 0.11)))
    s.blit(glow, glow.get_rect(center=(x, y)))


def panel(s: pygame.Surface, rect, radius: int = 12, fill=None, edge=None) -> None:
    """Translucent 'glass' panel with a thin bright edge."""
    rect = pygame.Rect(rect)
    key = ("panel", rect.size, radius, fill, edge)
    if key not in _look_cache:  # drawn once per size: big translucent panels are costly to redraw at 4K
        surf = pygame.Surface(rect.size, pygame.SRCALPHA)
        pygame.draw.rect(surf, fill or THEME["panel"], surf.get_rect(), border_radius=radius)
        pygame.draw.rect(surf, edge or THEME["panel_edge"], surf.get_rect(), 1, border_radius=radius)
        _look_cache[key] = surf
    s.blit(_look_cache[key], rect.topleft)


def shade(s: pygame.Surface, rgba) -> None:
    """Darken the whole screen with a flat colour (a surface-alpha layer, cached: much cheaper than per-pixel alpha)."""
    key = ("shade", s.get_size(), rgba)
    if key not in _look_cache:
        layer = pygame.Surface(s.get_size())
        layer.fill(rgba[:3])
        layer.set_alpha(rgba[3])
        _look_cache[key] = layer
    s.blit(_look_cache[key], (0, 0))


def gradient_rect(s: pygame.Surface, rect, c0, c1, radius: int = 8, alpha: int = 255) -> None:
    """Horizontal gradient pill (selected rows, active tabs)."""
    rect = pygame.Rect(rect)
    if rect.w <= 0 or rect.h <= 0:
        return
    key = ("grad", rect.size, c0, c1, radius, alpha)
    if key not in _look_cache:
        g = pygame.Surface((rect.w, 1), pygame.SRCALPHA)
        for x in range(rect.w):
            f = x / max(1, rect.w - 1)
            g.set_at((x, 0), (*[int(a + (b - a) * f) for a, b in zip(c0, c1)], alpha))
        g = pygame.transform.scale(g, rect.size)
        mask = pygame.Surface(rect.size, pygame.SRCALPHA)
        pygame.draw.rect(mask, (255, 255, 255, 255), mask.get_rect(), border_radius=radius)
        g.blit(mask, (0, 0), special_flags=pygame.BLEND_RGBA_MIN)
        _look_cache[key] = g
    s.blit(_look_cache[key], rect.topleft)


# Carousel/detail info per system: full name, maker · year, card colours (light, dark).
SYSTEM_INFO = {
    "NES": ("Nintendo (NES / Famicom)", "Nintendo · 1983", (232, 72, 79), (74, 13, 28)),
    "SNES": ("Super Nintendo", "Nintendo · 1990", (154, 108, 240), (36, 18, 79)),
    "GB": ("Game Boy", "Nintendo · 1989", (143, 184, 74), (29, 48, 11)),
    "GBC": ("Game Boy Color", "Nintendo · 1998", (60, 196, 176), (12, 50, 56)),
    "GBA": ("Game Boy Advance", "Nintendo · 2001", (106, 123, 255), (23, 21, 87)),
    "MD": ("Sega Mega Drive / Genesis", "Sega · 1988", (106, 116, 140), (13, 16, 25)),
    "SMS": ("Sega Master System", "Sega · 1985", (224, 80, 74), (51, 12, 14)),
    "GG": ("Sega Game Gear", "Sega · 1990", (79, 96, 220), (16, 19, 54)),
    "PCE": ("PC Engine / TurboGrafx-16", "NEC · 1987", (240, 154, 58), (64, 26, 5)),
    "PS1": ("PlayStation", "Sony · 1994", (135, 148, 178), (22, 27, 41)),
    "PS2": ("PlayStation 2", "Sony · 2000", (60, 110, 230), (10, 20, 60)),
    "*": ("Oyunlar", "OmniPlay", (48, 70, 216), (14, 20, 80)),
}
SYSTEM_ORDER = list(SYSTEM_INFO)[:-1]


def draw_star(s: pygame.Surface, center, r1: int, color=(255, 212, 90)) -> None:
    """Five-point star (the UI fonts have no ★ glyph)."""
    cx, cy = center
    r2 = r1 * 0.45
    pts = [(cx + (r1 if k % 2 == 0 else r2) * math.sin(k * math.pi / 5),
            cy - (r1 if k % 2 == 0 else r2) * math.cos(k * math.pi / 5)) for k in range(10)]
    pygame.draw.polygon(s, color, pts)


def fit_text(font, text: str, width: int) -> str:
    """Text cut with … so it fits a pixel width."""
    if font.size(text)[0] <= width:
        return text
    while text and font.size(text + "…")[0] > width:
        text = text[:-1]
    return text + "…"


def wrap_text(font, text: str, width: int) -> list:
    """Word-wrapped lines for a pixel width; the last line is cut with … if a word is too long."""
    lines, line = [], ""
    for word in text.split():
        trial = f"{line} {word}".strip()
        if font.size(trial)[0] <= width or not line:
            line = trial
        else:
            lines.append(line)
            line = word
    if line:
        lines.append(line)
    return [fit_text(font, ln, width) for ln in lines]


def initials(title: str) -> str:
    """Two letters for a generated cover: first letters of the first two words, or the first two letters."""
    words = [w for w in title.replace("-", " ").split() if w[:1].isalnum()]
    if len(words) >= 2:
        return (words[0][0] + words[1][0]).upper()
    return (words[0][:2] if words else "?").upper()


def fmt_ago(ts: float) -> str:
    """'bugün', 'dün', 'N gün önce' or a date for a unix time; '—' when never played."""
    if not ts:
        return "—"
    import datetime as _dt
    days = (_dt.date.today() - _dt.date.fromtimestamp(ts)).days
    if days <= 0:
        return "bugün"
    if days == 1:
        return "dün"
    return f"{days} gün önce" if days < 30 else _dt.date.fromtimestamp(ts).strftime("%d.%m.%Y")


def gradient_text(font, text: str, c0, c1) -> pygame.Surface:
    """Text filled with a left-to-right gradient."""
    base = font.render(text, True, (255, 255, 255))
    g = pygame.Surface(base.get_size(), pygame.SRCALPHA)
    gradient_rect(g, g.get_rect(), c0, c1, radius=0)
    base.blit(g, (0, 0), special_flags=pygame.BLEND_RGBA_MULT)
    return base


def load_logo(height: int):
    """Brand logo (white mark + OMNIPLAY wordmark from assets/) at a height, or None without the files."""
    key = ("logo", height)
    if key not in _look_cache:
        img = None
        try:
            mark = pygame.image.load(str(ASSETS / "logo-mark.png")).convert_alpha()
            word = pygame.image.load(str(ASSETS / "logo-word.png")).convert_alpha()
            mark = pygame.transform.smoothscale(mark, (int(mark.get_width() * height / mark.get_height()), height))
            wh = int(height * 0.42)
            word = pygame.transform.smoothscale(word, (int(word.get_width() * wh / word.get_height()), wh))
            img = pygame.Surface((mark.get_width() + 14 + word.get_width(), height), pygame.SRCALPHA)
            img.blit(mark, (0, 0))
            img.blit(word, (mark.get_width() + 14, (height - wh) // 2 + 2))
        except (pygame.error, FileNotFoundError):
            img = None
        _look_cache[key] = img
    return _look_cache[key]


# ───────────────────────── libretro ABI ─────────────────────────

ENV_GET_CAN_DUPE = 3
ENV_SET_MESSAGE = 6
ENV_SHUTDOWN = 7
ENV_GET_SYSTEM_DIRECTORY = 9
ENV_SET_PIXEL_FORMAT = 10
ENV_SET_INPUT_DESCRIPTORS = 11
ENV_GET_VARIABLE = 15
ENV_SET_VARIABLES = 16
ENV_GET_VARIABLE_UPDATE = 17
ENV_SET_SUPPORT_NO_GAME = 18
ENV_GET_RUMBLE_INTERFACE = 23
ENV_GET_INPUT_DEVICE_CAPABILITIES = 24
ENV_GET_SAVE_DIRECTORY = 31
ENV_SET_SYSTEM_AV_INFO = 32
ENV_SET_GEOMETRY = 37
ENV_GET_AUDIO_VIDEO_ENABLE = 47
ENV_GET_INPUT_BITMASKS = 51
ENV_EXPERIMENTAL = 0x10000

PIXEL_0RGB1555, PIXEL_XRGB8888, PIXEL_RGB565 = 0, 1, 2
DEVICE_JOYPAD = 1
DEVICE_ANALOG = 5
JOYPAD_MASK = 256        # input_state id asking for all buttons as one bitmask
ANALOG_INDEX_BUTTON = 2  # input_state analog index for pressure-sensitive buttons (PS2)
MEMORY_SAVE_RAM = 0

# Joypad button ids
B, Y, SELECT, START, UP, DOWN, LEFT, RIGHT, A, X, L, R, L2, R2, L3, R3 = range(16)
BUTTON_NAMES = [
    (UP, "Yukarı"), (DOWN, "Aşağı"), (LEFT, "Sol"), (RIGHT, "Sağ"),
    (A, "A"), (B, "B"), (X, "X"), (Y, "Y"), (L, "L"), (R, "R"), (L2, "L2"), (R2, "R2"),
    (START, "Start"), (SELECT, "Select"),
]

environment_t = C.CFUNCTYPE(C.c_bool, C.c_uint, C.c_void_p)
video_refresh_t = C.CFUNCTYPE(None, C.c_void_p, C.c_uint, C.c_uint, C.c_size_t)
audio_sample_t = C.CFUNCTYPE(None, C.c_int16, C.c_int16)
audio_batch_t = C.CFUNCTYPE(C.c_size_t, C.POINTER(C.c_int16), C.c_size_t)
input_poll_t = C.CFUNCTYPE(None)
input_state_t = C.CFUNCTYPE(C.c_int16, C.c_uint, C.c_uint, C.c_uint, C.c_uint)
rumble_t = C.CFUNCTYPE(C.c_bool, C.c_uint, C.c_int, C.c_uint16)


class SystemInfo(C.Structure):
    _fields_ = [("library_name", C.c_char_p), ("library_version", C.c_char_p),
                ("valid_extensions", C.c_char_p), ("need_fullpath", C.c_bool),
                ("block_extract", C.c_bool)]


class GameGeometry(C.Structure):
    _fields_ = [("base_width", C.c_uint), ("base_height", C.c_uint), ("max_width", C.c_uint),
                ("max_height", C.c_uint), ("aspect_ratio", C.c_float)]


class SystemTiming(C.Structure):
    _fields_ = [("fps", C.c_double), ("sample_rate", C.c_double)]


class SystemAvInfo(C.Structure):
    _fields_ = [("geometry", GameGeometry), ("timing", SystemTiming)]


class GameInfo(C.Structure):
    _fields_ = [("path", C.c_char_p), ("data", C.c_void_p), ("size", C.c_size_t), ("meta", C.c_char_p)]


class Variable(C.Structure):
    _fields_ = [("key", C.c_char_p), ("value", C.c_char_p)]


class Message(C.Structure):
    _fields_ = [("msg", C.c_char_p), ("frames", C.c_uint)]


# ───────────────────────── Settings ─────────────────────────

DEFAULT_KEYS = {
    UP: pygame.K_UP, DOWN: pygame.K_DOWN, LEFT: pygame.K_LEFT, RIGHT: pygame.K_RIGHT,
    A: pygame.K_x, B: pygame.K_z, X: pygame.K_s, Y: pygame.K_a,
    L: pygame.K_q, R: pygame.K_w, L2: pygame.K_e, R2: pygame.K_r,
    START: pygame.K_RETURN, SELECT: pygame.K_RSHIFT,
}
# Gamepad bindings are strings. Recognised pads use SDL's standard layout:
#   "cbtn:<name>", "caxis:<name>:+|-"  (names below, by position: a = bottom face button)
# Unknown pads fall back to raw joystick input: "btn:N", "hat:up|down|left|right", "axis:N:+|-".
CBTN = {0: "a", 1: "b", 2: "x", 3: "y", 4: "back", 5: "guide", 6: "start", 7: "ls", 8: "rs",
        9: "lb", 10: "rb", 11: "up", 12: "down", 13: "left", 14: "right"}
CAXIS = {0: "lx", 1: "ly", 2: "rx", 3: "ry", 4: "lt", 5: "rt"}
DEFAULT_PAD = {
    UP: "cbtn:up", DOWN: "cbtn:down", LEFT: "cbtn:left", RIGHT: "cbtn:right",
    B: "cbtn:a", A: "cbtn:b", Y: "cbtn:x", X: "cbtn:y", L: "cbtn:lb", R: "cbtn:rb",
    L2: "caxis:lt:+", R2: "caxis:rt:+", SELECT: "cbtn:back", START: "cbtn:start",
    L3: "cbtn:ls", R3: "cbtn:rs",
}
OLD_DEFAULT_PAD = {
    UP: "hat:up", DOWN: "hat:down", LEFT: "hat:left", RIGHT: "hat:right",
    B: "btn:0", A: "btn:1", Y: "btn:2", X: "btn:3", L: "btn:4", R: "btn:5",
    L2: "axis:4:+", R2: "axis:5:+", SELECT: "btn:6", START: "btn:7",
}
# What each standard button is called on each family of pads.
PAD_LABELS = {
    "xbox": {"a": "A", "b": "B", "x": "X", "y": "Y", "back": "Back", "start": "Start", "guide": "Xbox",
             "lb": "LB", "rb": "RB", "ls": "LS", "rs": "RS", "lt": "LT", "rt": "RT"},
    "ps": {"a": "Çarpı", "b": "Daire", "x": "Kare", "y": "Üçgen", "back": "Share", "start": "Options", "guide": "PS",
           "lb": "L1", "rb": "R1", "ls": "L3", "rs": "R3", "lt": "L2", "rt": "R2"},
    "nintendo": {"a": "B", "b": "A", "x": "Y", "y": "X", "back": "-", "start": "+", "guide": "Home",
                 "lb": "L", "rb": "R", "ls": "LS", "rs": "RS", "lt": "ZL", "rt": "ZR"},
}
STICK_ARROWS = {("lx", "-"): "Sol çubuk ←", ("lx", "+"): "Sol çubuk →", ("ly", "-"): "Sol çubuk ↑",
                ("ly", "+"): "Sol çubuk ↓", ("rx", "-"): "Sağ çubuk ←", ("rx", "+"): "Sağ çubuk →",
                ("ry", "-"): "Sağ çubuk ↑", ("ry", "+"): "Sağ çubuk ↓"}


def pad_style(name: str) -> str:
    n = name.lower()
    if any(w in n for w in ("ps4", "ps5", "ps3", "dualshock", "dualsense", "playstation", "sony", "wireless controller")):
        return "ps"
    if any(w in n for w in ("nintendo", "pro controller", "joy-con", "switch")):
        return "nintendo"
    return "xbox"
HAT_DIRS = {"up": (0, 1), "down": (0, -1), "left": (-1, 0), "right": (1, 0)}
HAT_ARROWS = {"up": "↑", "down": "↓", "left": "←", "right": "→"}

DEFAULT_SETTINGS = {
    "pcsx2": r"C:\Program Files\PCSX2\pcsx2-qt.exe",
    "scale": 3,
    "smooth": False,
    "aspect": "orijinal",       # orijinal | 4:3 | doldur
    "scanlines": False,
    "start_fullscreen": False,
    "show_fps": False,
    "volume": 80,
    "mute": False,
    "audio_device": "Varsayılan",  # Varsayılan = Windows default output
    "latency": "orta",          # dusuk | orta | yuksek
    "ff_speed": 3,
    "autosave_sec": 20,
    "deadzone": 0.5,
    "stick_as_dpad": True,
    "rumble": True,
    "ps2_mode": "icinde",       # icinde (inside OmniPlay) | pcsx2 (external)
    "ps2_bios": "otomatik",
    "ps2_threads": 4,
    "library_dirs": [],
    "check_updates": True,
    "device_profile": "otomatik",  # otomatik | guclu | orta | zayif
    "ui_effects": True,
    "favorites": [],
    "welcome_seen": False,
    "keys": {str(k): v for k, v in DEFAULT_KEYS.items()},
    "pad": {str(k): v for k, v in DEFAULT_PAD.items()},
    "pad2": {str(k): v for k, v in DEFAULT_PAD.items()},
}
LATENCY = {"dusuk": 0.06, "orta": 0.10, "yuksek": 0.18}  # seconds of buffered audio
LATENCY_LABEL = {"dusuk": "Düşük", "orta": "Orta", "yuksek": "Yüksek"}


# ───────────────────────── device profile ─────────────────────────
# OmniPlay measures the PC once (cores, memory, screen, a short CPU test), sorts it into a tier and
# picks settings to match. The user can pin a tier or re-run it under Settings > PERFORMANS.
PROFILES = ["guclu", "orta", "zayif"]
PROFILE_LABEL = {"otomatik": "Otomatik", "guclu": "Güçlü", "orta": "Orta", "zayif": "Zayıf"}


def total_ram_gb() -> float:
    """Installed memory in GB (Windows), 0 when unknown."""
    class MemoryStatus(C.Structure):
        _fields_ = [("length", C.c_uint32), ("load", C.c_uint32), ("total", C.c_uint64), ("avail", C.c_uint64),
                    ("total_page", C.c_uint64), ("avail_page", C.c_uint64), ("total_virtual", C.c_uint64),
                    ("avail_virtual", C.c_uint64), ("avail_ext", C.c_uint64)]
    try:
        m = MemoryStatus()
        m.length = C.sizeof(MemoryStatus)
        if C.windll.kernel32.GlobalMemoryStatusEx(C.byref(m)):
            return m.total / 1024 ** 3
    except (AttributeError, OSError):
        pass
    return 0.0


def cpu_bench_ms() -> float:
    """A fixed bit of Python work; ~15 ms on a recent desktop CPU, 60+ ms on a slow laptop."""
    t0 = time.perf_counter()
    x = 0
    for i in range(200_000):
        x = (x + i * i) % 1_000_003
    return (time.perf_counter() - t0) * 1000


def measure_device() -> dict:
    try:
        desktop = pygame.display.get_desktop_sizes()[0]
    except (pygame.error, IndexError):
        desktop = (1920, 1080)
    return {"cores": os.cpu_count() or 2, "ram_gb": round(total_ram_gb(), 1), "desktop": tuple(desktop),
            "bench_ms": round(min(cpu_bench_ms() for _ in range(3)), 1)}


def device_tier(info: dict) -> str:
    """guclu / orta / zayif from cores, memory and the CPU test (2 points each)."""
    cores, ram, bench = info.get("cores", 2), info.get("ram_gb", 0), info.get("bench_ms", 100)
    score = (2 if cores >= 8 else 1 if cores >= 4 else 0)
    score += (2 if ram >= 12 else 1 if ram >= 6 or ram == 0 else 0)
    score += (2 if bench < 25 else 1 if bench < 60 else 0)
    return "guclu" if score >= 5 else "orta" if score >= 3 else "zayif"


def tuned_settings(info: dict, tier: str) -> dict:
    """Settings that suit a PC: window as big as fits, audio latency and PS2 threads by power,
    smoothing on big screens, lighter menu on weak machines."""
    w, h = info.get("desktop", (1920, 1080))
    scale = max(2, min(4, int(min(0.85 * w / 256, 0.85 * h / 240))))
    spare = max(2, info.get("cores", 2) - 2)
    threads = max(t for t in (2, 3, 4, 6, 8) if t <= spare) if spare >= 2 else 2
    return {
        "scale": scale,
        "smooth": h >= 1080 and tier != "zayif",
        "latency": {"guclu": "dusuk", "orta": "orta", "zayif": "yuksek"}[tier],
        "ps2_threads": threads,
        "ff_speed": {"guclu": 4, "orta": 3, "zayif": 2}[tier],
        "ui_effects": tier != "zayif",
    }


def device_summary(info: dict) -> str:
    ram = f" · {info['ram_gb']:.0f} GB" if info.get("ram_gb") else ""
    w, h = info.get("desktop", (0, 0))
    return f"{info.get('cores', '?')} çekirdek{ram} · {w}x{h}"


def read_json(path: Path, default):
    try:
        return json.loads(path.read_text(encoding="utf-8-sig"))  # -sig: Mesen writes a BOM
    except (OSError, ValueError):
        return default


def log_error(where: str) -> None:
    """Append the current exception to error.log next to the program (the .exe has no console)."""
    import traceback
    try:
        with open(ERROR_LOG, "a", encoding="utf-8") as f:
            f.write(f"--- {time.strftime('%Y-%m-%d %H:%M:%S')} · OmniPlay {APP_VERSION} · {where}\n")
            f.write(traceback.format_exc())
    except OSError:
        pass


def write_json(path: Path, data) -> None:
    tmp = path.with_suffix(path.suffix + ".tmp")
    tmp.write_text(json.dumps(data, indent=2, ensure_ascii=False), encoding="utf-8")
    os.replace(tmp, path)


def load_settings() -> dict:
    s = json.loads(json.dumps(DEFAULT_SETTINGS))
    user = read_json(SETTINGS_PATH, {})
    for k, v in user.items():
        if k in ("keys", "pad", "pad2") and isinstance(v, dict):
            s[k].update(v)
        elif k in s:
            s[k] = v
    # Older settings stored gamepad buttons as plain numbers.
    s["pad"] = {k: (f"btn:{v}" if isinstance(v, int) else v) for k, v in s["pad"].items()}
    # Bindings still equal to the first release's raw defaults move to the standard layout.
    for bid, old in OLD_DEFAULT_PAD.items():
        if s["pad"].get(str(bid)) == old:
            s["pad"][str(bid)] = DEFAULT_PAD[bid]
    for bid in (L3, R3):
        s["pad"].setdefault(str(bid), DEFAULT_PAD[bid])
    return s


def binding_label(binding, style: str = "xbox") -> str:
    """Human-readable name of a keyboard key code or a gamepad binding string."""
    if binding is None:
        return "—"
    if isinstance(binding, int):
        return pygame.key.name(binding).upper() or f"Tuş {binding}"
    kind, _, rest = binding.partition(":")
    labels = PAD_LABELS.get(style, PAD_LABELS["xbox"])
    if kind == "cbtn":
        if rest in ("up", "down", "left", "right"):
            return f"D-pad {HAT_ARROWS[rest]}"
        return labels.get(rest, rest)
    if kind == "caxis":
        name, _, sign = rest.partition(":")
        if name in ("lt", "rt"):
            return labels[name]
        return STICK_ARROWS.get((name, sign), name)
    if kind == "btn":
        return f"Buton {int(rest)}"
    if kind == "hat":
        return f"D-pad {HAT_ARROWS.get(rest, rest)}"
    if kind == "axis":
        axis, _, sign = rest.partition(":")
        axis = int(axis)
        if axis == 4 and sign == "+":
            return "LT"
        if axis == 5 and sign == "+":
            return "RT"
        stick = "Sol çubuk" if axis in (0, 1) else "Sağ çubuk" if axis in (2, 3) else f"Eksen {axis}"
        arrow = {(0, "-"): "←", (0, "+"): "→", (1, "-"): "↑", (1, "+"): "↓",
                 (2, "-"): "←", (2, "+"): "→", (3, "-"): "↑", (3, "+"): "↓"}.get((axis, sign), sign)
        return f"{stick} {arrow}"
    return str(binding)


KEY_SHORT = {"UP": "↑", "DOWN": "↓", "LEFT": "←", "RIGHT": "→", "RIGHT SHIFT": "RShift", "LEFT SHIFT": "LShift",
             "RETURN": "Enter", "SPACE": "Space", "BACKSPACE": "Bksp", "RIGHT CTRL": "RCtrl", "LEFT CTRL": "LCtrl"}


def short_label(binding, style: str = "xbox") -> str:
    """Compact binding name for the small tags under the controller drawing."""
    text = binding_label(binding, style)
    if isinstance(binding, int):
        return KEY_SHORT.get(text, text)
    return text.replace("D-pad ", "D").replace("Sol çubuk ", "SÇ").replace("Sağ çubuk ", "SağÇ")


def apply_ips(data: bytearray, patch: bytes) -> int:
    """Apply an IPS patch in place. Returns the number of records applied."""
    if patch[:5] != b"PATCH":
        raise ValueError("Geçersiz IPS dosyası")
    i, n = 5, 0
    while i + 3 <= len(patch):
        if patch[i:i + 3] == b"EOF":
            break
        off = int.from_bytes(patch[i:i + 3], "big")
        size = int.from_bytes(patch[i + 3:i + 5], "big")
        i += 5
        if size == 0:  # RLE record
            run = int.from_bytes(patch[i:i + 2], "big")
            chunk = bytes([patch[i + 2]]) * run
            i += 3
        else:
            chunk = patch[i:i + size]
            i += size
        end = off + len(chunk)
        if end > len(data):
            data.extend(b"\0" * (end - len(data)))
        data[off:end] = chunk
        n += 1
    return n


def clean_title(stem: str) -> str:
    """Readable game title from a file name: drop [dump tags] and a leading disc serial."""
    import re
    t = re.sub(r"\s*\[[^\]]*\]", "", stem).strip()
    t = re.sub(r"^[A-Z]{4}[_-]\d{3}\.?\d{2}\.?\s*", "", t).strip()
    return t or stem


def scan_library(dirs) -> list:
    """Find games under the library folders by file extension only (contents are never read)."""
    games, seen = [], set()
    for d in dirs:
        root = Path(d)
        if not root.is_dir():
            continue
        for dirpath, _dirs, files in os.walk(root):
            for f in files:
                ext = os.path.splitext(f)[1].lower()
                if ext not in SYSTEMS:
                    continue
                p = str(Path(dirpath) / f)
                if p.lower() in seen:
                    continue
                seen.add(p.lower())
                games.append({"path": p, "title": clean_title(Path(f).stem), "system": SYSTEMS[ext][0]})
    games.sort(key=lambda g: g["title"].lower())
    return games


def fmt_playtime(secs: int) -> str:
    if secs < 60:
        return "" if not secs else "<1 dk"
    h, m = divmod(int(secs) // 60, 60)
    return f"{h} sa {m:02d} dk" if h else f"{m} dk"


def core_systems() -> dict:
    """core file -> the systems it runs, for the core manager."""
    out = {}
    for _ext, (system, core) in SYSTEMS.items():
        if core:
            out.setdefault(core, [])
            if system not in out[core]:
                out[core].append(system)
    return out


def download_core(name: str) -> str:
    """Download one libretro core from the official buildbot into cores/. Returns '' or an error."""
    try:
        with urllib.request.urlopen(CORE_URL.format(name=name), timeout=180) as r:
            blob = r.read()
        with zipfile.ZipFile(io.BytesIO(blob)) as z:
            data = z.read(name)
        CORES.mkdir(exist_ok=True)
        tmp = CORES / (name + ".part")
        tmp.write_bytes(data)
        os.replace(tmp, CORES / name)
        return ""
    except Exception as e:  # network, zip or disk problems all end up as a message
        return str(e)


def version_tuple(v: str) -> tuple:
    out = []
    for part in v.strip().lstrip("vV").split("."):
        num = "".join(ch for ch in part if ch.isdigit())
        out.append(int(num) if num else 0)
    return tuple(out + [0] * (3 - len(out)))


def check_update() -> dict:
    """Ask GitHub for the latest release. Returns {"version", "url", "page"} if newer, {} if not,
    or {"error": ...} when the check could not be made (offline, repo not published yet...)."""
    url = f"https://api.github.com/repos/{UPDATE_REPO}/releases/latest"
    req = urllib.request.Request(url, headers={"User-Agent": f"OmniPlay/{APP_VERSION}",
                                               "Accept": "application/vnd.github+json"})
    try:
        with urllib.request.urlopen(req, timeout=8) as r:
            data = json.load(r)
    except Exception as e:
        return {"error": str(e)}
    return pick_update(data)


def pick_update(data: dict) -> dict:
    tag = str(data.get("tag_name", ""))
    if not tag or version_tuple(tag) <= version_tuple(APP_VERSION):
        return {}
    asset = next((a for a in data.get("assets", [])
                  if a.get("name", "").lower().endswith(".exe") and "setup" in a.get("name", "").lower()), None)
    return {"version": tag.lstrip("vV"), "url": asset.get("browser_download_url") if asset else "",
            "page": data.get("html_url", "")}


def ps2_bios_dir() -> Path:
    return SYSTEM_DIR / "pcsx2" / "bios"


def ps2_bios_files() -> list:
    d = ps2_bios_dir()
    return sorted(p.name for p in d.glob("*") if p.suffix.lower() == ".bin") if d.is_dir() else []


def prepare_ps2_bios() -> int:
    """Copy the user's own PS2 BIOS dumps from PCSX2's folder the first time. Returns files available."""
    d = ps2_bios_dir()
    d.mkdir(parents=True, exist_ok=True)
    if not ps2_bios_files() and PCSX2_BIOS_DIR.is_dir():
        for f in PCSX2_BIOS_DIR.iterdir():
            if f.is_file() and f.suffix.lower() in (".bin", ".nvm", ".mec", ".rom1", ".rom2", ".erom"):
                try:
                    (d / f.name).write_bytes(f.read_bytes())
                except OSError:
                    pass
    return len(ps2_bios_files())


def pick_ps2_bios(choice: str) -> str | None:
    files = ps2_bios_files()
    if choice in files:
        return choice
    # Automatic: prefer a USA model (SCPH-xxxx1) since most of the library is NTSC-U.
    import re
    for f in files:
        if re.search(r"scph-?\d{4}1", f.lower()) or "usa" in f.lower():
            return f
    return files[0] if files else None


def find_core(name: str) -> Path | None:
    for d in (CORES, RA_CORES):
        p = d / name
        if p.is_file():
            return p
    return None


# ───────────────────────── Audio output ─────────────────────────

class AudioOut:
    """Continuous audio: the core pushes samples into a ring buffer, SDL pulls them in a callback."""

    def __init__(self, rate: int, settings: dict, device: str):
        self.rate = rate
        self.settings = settings
        self.buf = bytearray()
        self.lock = threading.Lock()
        self.dev = None
        self.target = int(rate * 4 * LATENCY.get(settings["latency"], 0.1))
        if sdl_audio:
            try:
                self.dev = sdl_audio.AudioDevice(
                    devicename=device, iscapture=False, frequency=rate,
                    audioformat=sdl_audio.AUDIO_S16, numchannels=2, chunksize=512,
                    allowed_changes=0, callback=self._callback)
                self.dev.pause(0)
            except Exception as e:
                print("audio device:", e)
                self.dev = None

    def _callback(self, _dev, mem):
        n = len(mem)
        with self.lock:
            take = bytes(self.buf[:n])
            del self.buf[:n]
        if len(take) < n:
            take += b"\0" * (n - len(take))
        vol = 0 if self.settings["mute"] else self.settings["volume"] / 100.0
        if vol < 0.999:
            if audioop:
                take = audioop.mul(take, 2, vol)
            else:
                take = b"\0" * n if vol == 0 else take
        mem[:] = take

    def push(self, chunk: bytes) -> None:
        if not self.dev or not chunk:
            return
        with self.lock:
            self.buf += chunk
            limit = self.target * 3
            if len(self.buf) > limit:
                del self.buf[:len(self.buf) - limit]

    def fill_ratio(self) -> float:
        """Buffered audio relative to the target; drives the frame-rate nudge."""
        with self.lock:
            return len(self.buf) / self.target if self.target else 1.0

    def retarget(self) -> None:
        self.target = int(self.rate * 4 * LATENCY.get(self.settings["latency"], 0.1))

    def clear(self) -> None:
        with self.lock:
            self.buf.clear()

    def pump(self) -> None:
        pass  # the SDL callback pulls on its own

    def close(self) -> None:
        if self.dev:
            try:
                self.dev.pause(1)
                self.dev.close()
            except Exception:
                pass
            self.dev = None


class MixerOut:
    """Audio on the Windows default output via pygame.mixer: keeps one chunk playing and one queued."""

    def __init__(self, rate: int, settings: dict):
        self.rate = rate
        self.settings = settings
        self.buf = bytearray()
        self.dev = None
        try:
            if pygame.mixer.get_init():
                pygame.mixer.quit()
            pygame.mixer.init(frequency=rate, size=-16, channels=2, buffer=512)
            self.channel = pygame.mixer.Channel(0)
            self.dev = True
        except pygame.error as e:
            print("mixer:", e)
        self.retarget()

    def retarget(self) -> None:
        lat = LATENCY.get(self.settings["latency"], 0.1)
        self.chunk = max(256, int(self.rate * lat / 2)) * 4  # bytes per queued chunk
        self.target = self.chunk * 2

    def push(self, chunk: bytes) -> None:
        if not self.dev or not chunk:
            return
        self.buf += chunk
        limit = self.target * 3
        if len(self.buf) > limit:
            del self.buf[:len(self.buf) - limit]

    def _next(self):
        data = bytes(self.buf[:self.chunk])
        del self.buf[:self.chunk]
        if len(data) < self.chunk:
            data += b"\0" * (self.chunk - len(data))
        return pygame.mixer.Sound(buffer=data)

    def pump(self) -> None:
        if not self.dev:
            return
        vol = 0.0 if self.settings["mute"] else self.settings["volume"] / 100.0
        self.channel.set_volume(vol)
        if not self.channel.get_busy():
            if len(self.buf) < self.chunk:
                return  # wait until a full chunk is ready, so start-up does not stutter
            self.channel.play(self._next())
        if self.channel.get_queue() is None and len(self.buf) >= self.chunk // 2:
            self.channel.queue(self._next())

    def fill_ratio(self) -> float:
        return len(self.buf) / self.target if self.target else 1.0

    def clear(self) -> None:
        self.buf.clear()

    def close(self) -> None:
        if self.dev:
            self.channel.stop()
        self.dev = None


def audio_devices() -> list:
    try:
        return list(sdl_audio.get_audio_device_names(False)) if sdl_audio else []
    except Exception:
        return []


def open_audio(rate: int, settings: dict):
    name = settings.get("audio_device", "Varsayılan")
    if name != "Varsayılan" and name in audio_devices():
        out = AudioOut(rate, settings, name)
        if out.dev:
            return out
    return MixerOut(rate, settings)


# ───────────────────────── Core host ─────────────────────────

class Core:
    """Loads one libretro core DLL and runs one game with it."""

    def __init__(self, dll: Path, app: "App"):
        self.app = app
        self.lib = C.CDLL(str(dll))
        self.pixel_format = PIXEL_0RGB1555
        self.variables: dict[str, bytes] = {}
        self.keep = []  # buffers the core points into; must stay alive
        self.sysdir = str(SYSTEM_DIR).encode("utf-8")
        self.savedir = str(SAVES).encode("utf-8")
        self.frame = None
        self.audio = bytearray()
        self.shutdown = False
        self.geometry = None
        self.timing = None
        self.name = "?"
        self.overrides: dict[str, bytes] = {}
        self.keep_loaded = False
        self._bind()

    def _fn(self, name, res, *args):
        f = getattr(self.lib, name)
        f.restype = res
        f.argtypes = list(args)
        return f

    def _bind(self):
        self.init = self._fn("retro_init", None)
        self.deinit = self._fn("retro_deinit", None)
        self.get_system_info = self._fn("retro_get_system_info", None, C.POINTER(SystemInfo))
        self.get_av_info = self._fn("retro_get_system_av_info", None, C.POINTER(SystemAvInfo))
        self.set_environment = self._fn("retro_set_environment", None, environment_t)
        self.set_video_refresh = self._fn("retro_set_video_refresh", None, video_refresh_t)
        self.set_audio_sample = self._fn("retro_set_audio_sample", None, audio_sample_t)
        self.set_audio_batch = self._fn("retro_set_audio_sample_batch", None, audio_batch_t)
        self.set_input_poll = self._fn("retro_set_input_poll", None, input_poll_t)
        self.set_input_state = self._fn("retro_set_input_state", None, input_state_t)
        self.set_port_device = self._fn("retro_set_controller_port_device", None, C.c_uint, C.c_uint)
        self.load_game = self._fn("retro_load_game", C.c_bool, C.POINTER(GameInfo))
        self.unload_game = self._fn("retro_unload_game", None)
        self.run = self._fn("retro_run", None)
        self.serialize_size = self._fn("retro_serialize_size", C.c_size_t)
        self.serialize = self._fn("retro_serialize", C.c_bool, C.c_void_p, C.c_size_t)
        self.unserialize = self._fn("retro_unserialize", C.c_bool, C.c_void_p, C.c_size_t)
        self.get_memory_data = self._fn("retro_get_memory_data", C.c_void_p, C.c_uint)
        self.get_memory_size = self._fn("retro_get_memory_size", C.c_size_t, C.c_uint)
        self.cheat_reset = self._fn("retro_cheat_reset", None)
        self.cheat_set = self._fn("retro_cheat_set", None, C.c_uint, C.c_bool, C.c_char_p)

        # Callback objects must outlive the core.
        self.cb_env = environment_t(self._environment)
        self.cb_video = video_refresh_t(self._video)
        self.cb_sample = audio_sample_t(self._sample)
        self.cb_batch = audio_batch_t(self._batch)
        self.cb_poll = input_poll_t(lambda: None)
        self.cb_input = input_state_t(self._input)
        self.cb_rumble = rumble_t(self._rumble)

    # ---- callbacks ----
    def _environment(self, cmd, data):
        try:
            cmd &= ~ENV_EXPERIMENTAL
            if cmd == ENV_GET_CAN_DUPE:
                C.cast(data, C.POINTER(C.c_bool))[0] = True
                return True
            if cmd == ENV_SET_PIXEL_FORMAT:
                fmt = C.cast(data, C.POINTER(C.c_int))[0]
                if fmt in (PIXEL_0RGB1555, PIXEL_XRGB8888, PIXEL_RGB565):
                    self.pixel_format = fmt
                    return True
                return False
            if cmd in (ENV_GET_SYSTEM_DIRECTORY, ENV_GET_SAVE_DIRECTORY):
                C.cast(data, C.POINTER(C.c_char_p))[0] = self.sysdir if cmd == ENV_GET_SYSTEM_DIRECTORY else self.savedir
                return True
            if cmd == ENV_SET_VARIABLES:
                arr = C.cast(data, C.POINTER(Variable))
                i = 0
                while arr[i].key:
                    key = arr[i].key.decode("utf-8", "replace")
                    desc = (arr[i].value or b"").decode("utf-8", "replace")
                    opts = desc.split(";", 1)[1].strip() if ";" in desc else ""
                    default = opts.split("|")[0] if opts else ""
                    self.variables.setdefault(key, default.encode("utf-8"))
                    i += 1
                return True
            if cmd == ENV_GET_VARIABLE:
                var = C.cast(data, C.POINTER(Variable)).contents
                key = var.key.decode("utf-8", "replace") if var.key else ""
                if key in self.overrides:
                    var.value = self.overrides[key]
                    return True
                if key in self.variables:
                    var.value = self.variables[key]
                    return True
                return False
            if cmd == ENV_GET_VARIABLE_UPDATE:
                C.cast(data, C.POINTER(C.c_bool))[0] = False
                return True
            if cmd == ENV_SET_MESSAGE:
                m = C.cast(data, C.POINTER(Message)).contents
                if m.msg:
                    self.app.toast(m.msg.decode("utf-8", "replace"))
                return True
            if cmd == ENV_SHUTDOWN:
                self.shutdown = True
                return True
            if cmd in (ENV_SET_INPUT_DESCRIPTORS, ENV_SET_SUPPORT_NO_GAME):
                return True
            if cmd == ENV_GET_RUMBLE_INTERFACE:
                C.cast(data, C.POINTER(C.c_void_p))[0] = C.cast(self.cb_rumble, C.c_void_p).value
                return True
            if cmd == ENV_GET_INPUT_DEVICE_CAPABILITIES:
                C.cast(data, C.POINTER(C.c_uint64))[0] = (1 << DEVICE_JOYPAD) | (1 << DEVICE_ANALOG)
                return True
            if cmd == ENV_GET_INPUT_BITMASKS:
                return True
            if cmd == ENV_GET_AUDIO_VIDEO_ENABLE:
                if data:
                    C.cast(data, C.POINTER(C.c_int))[0] = 3
                return True
            if cmd == ENV_SET_GEOMETRY:
                g = C.cast(data, C.POINTER(GameGeometry)).contents
                self.geometry = (g.base_width, g.base_height, g.aspect_ratio)
                return True
            if cmd == ENV_SET_SYSTEM_AV_INFO:
                av = C.cast(data, C.POINTER(SystemAvInfo)).contents
                self.geometry = (av.geometry.base_width, av.geometry.base_height, av.geometry.aspect_ratio)
                self.timing = (av.timing.fps, av.timing.sample_rate)
                return True
        except Exception as e:  # a callback must never raise into C
            print("environment error", cmd, e)
        return False

    def _video(self, data, width, height, pitch):
        if not data or not width or not height:
            return  # duplicate frame: keep the last one
        bpp = 4 if self.pixel_format == PIXEL_XRGB8888 else 2
        raw = C.string_at(data, pitch * height)
        row = width * bpp
        if pitch != row:
            raw = b"".join(raw[y * pitch:y * pitch + row] for y in range(height))
        # XRGB8888's top byte is padding, not alpha: a "BGRA" surface would treat it as fully transparent.
        if bpp == 4:
            surf = pygame.Surface((width, height), 0, 32, (0xFF0000, 0x00FF00, 0x0000FF, 0))
        else:
            masks = (0xF800, 0x07E0, 0x001F, 0) if self.pixel_format == PIXEL_RGB565 else (0x7C00, 0x03E0, 0x001F, 0)
            surf = pygame.Surface((width, height), 0, 16, masks)
        buf = surf.get_buffer()
        sp = surf.get_pitch()
        if sp == row:
            buf.write(raw, 0)
        else:
            for y in range(height):
                buf.write(raw[y * row:(y + 1) * row], y * sp)
        del buf
        self.frame = surf

    def _sample(self, left, right):
        self.audio += left.to_bytes(2, "little", signed=True) + right.to_bytes(2, "little", signed=True)

    def _batch(self, data, frames):
        self.audio += C.string_at(data, frames * 4)
        return frames

    def _input(self, port, device, index, id_):
        if port > 1:
            return 0
        pad = self.app.pads[port]
        if device == DEVICE_ANALOG:
            if index in (0, 1) and id_ in (0, 1):
                return int(self.app.stick_value(port, index, id_) * 32767)
            if index == ANALOG_INDEX_BUTTON and id_ < 16:
                return 0x7FFF if pad[id_] else 0  # full pressure while held
            return 0
        if device != DEVICE_JOYPAD:
            return 0
        if id_ == JOYPAD_MASK:
            mask = sum(1 << i for i in range(16) if pad[i])
            return mask - 0x10000 if mask & 0x8000 else mask  # the callback returns int16
        return 1 if id_ < 16 and pad[id_] else 0

    def _rumble(self, port, effect, strength):
        try:
            self.app.rumble(port, effect, strength)
        except Exception:
            pass
        return True

    # ---- lifecycle ----
    def start(self, rom: Path, data: bytes | None) -> None:
        self.set_environment(self.cb_env)
        self.set_video_refresh(self.cb_video)
        self.set_audio_sample(self.cb_sample)
        self.set_audio_batch(self.cb_batch)
        self.set_input_poll(self.cb_poll)
        self.set_input_state(self.cb_input)
        self.init()
        info = SystemInfo()
        self.get_system_info(C.byref(info))
        self.name = (info.library_name or b"?").decode("utf-8", "replace")
        game = GameInfo()
        path_b = str(rom).encode("utf-8")
        self.keep.append(path_b)
        game.path = path_b
        if not info.need_fullpath:
            if data is None:
                data = rom.read_bytes()
            buf = C.create_string_buffer(data, len(data))
            self.keep.append(buf)
            game.data = C.cast(buf, C.c_void_p)
            game.size = len(data)
        if not self.load_game(C.byref(game)):
            self.deinit()
            raise RuntimeError("Çekirdek oyunu yükleyemedi (BIOS eksik ya da dosya bozuk olabilir).")
        self.set_port_device(0, DEVICE_JOYPAD)
        self.set_port_device(1, DEVICE_JOYPAD)
        av = SystemAvInfo()
        self.get_av_info(C.byref(av))
        if self.geometry is None:
            self.geometry = (av.geometry.base_width, av.geometry.base_height, av.geometry.aspect_ratio)
        if self.timing is None:
            self.timing = (av.timing.fps or 60.0, av.timing.sample_rate or 44100.0)

    def sram(self) -> bytes | None:
        size = self.get_memory_size(MEMORY_SAVE_RAM)
        ptr = self.get_memory_data(MEMORY_SAVE_RAM)
        return C.string_at(ptr, size) if size and ptr else None

    def load_sram(self, blob: bytes) -> None:
        size = self.get_memory_size(MEMORY_SAVE_RAM)
        ptr = self.get_memory_data(MEMORY_SAVE_RAM)
        if size and ptr:
            C.memmove(ptr, blob, min(size, len(blob)))

    def save_state(self) -> bytes | None:
        size = self.serialize_size()
        if not size:
            return None
        buf = C.create_string_buffer(size)
        return buf.raw if self.serialize(buf, size) else None

    def load_state(self, blob: bytes) -> bool:
        buf = C.create_string_buffer(blob, len(blob))
        return bool(self.unserialize(buf, len(blob)))

    def apply_cheats(self, cheats) -> int:
        """Send every enabled code to the core. Returns how many codes were set."""
        self.cheat_reset()
        self.cheat_codes = []  # keep the strings alive while the core holds them
        n = 0
        for c in cheats:
            if not c.get("enabled"):
                continue
            for part in str(c.get("code", "")).replace(" ", "").split("+"):
                if part:
                    code = part.encode("ascii", "ignore")
                    self.cheat_codes.append(code)
                    self.cheat_set(n, True, code)
                    n += 1
        return n

    def stop(self) -> None:
        try:
            self.unload_game()
            self.deinit()
        finally:
            if self.keep_loaded:  # multi-threaded cores are not safe to unload mid-process
                return
            handle = self.lib._handle
            del self.lib
            C.windll.kernel32.FreeLibrary(C.c_void_p(handle))


# ───────────────────────── Settings screen ─────────────────────────

class SettingsScreen:
    """Scrolling list of options. Up/Down select, Left/Right change, Enter activate."""

    def __init__(self, app: "App"):
        self.app = app
        self.scroll = 0
        self.rows = self._rows()
        self.sel = next(i for i, r in enumerate(self.rows) if r[0] != "header")

    def _rows(self):
        s = self.app.settings
        devices = ["Varsayılan"] + audio_devices()
        rows = [("header", "GÖRÜNTÜ")]
        rows.append(("cycle", "Pencere boyutu", lambda: f"{s['scale']}x", "scale", [2, 3, 4]))
        rows.append(("toggle", "Piksel yumuşatma", "smooth"))
        rows.append(("cycle", "En-boy oranı", lambda: s["aspect"].capitalize(), "aspect", ["orijinal", "4:3", "doldur"]))
        rows.append(("toggle", "Scanline (tüplü TV)", "scanlines"))
        rows.append(("toggle", "Tam ekranla başla", "start_fullscreen"))
        rows.append(("toggle", "FPS göster", "show_fps"))
        rows.append(("header", "SES   (oyun içinde: F7 kıs · F8 aç · F9 sessiz)"))
        rows.append(("cycle", "Ses", lambda: "KAPALI" if s["mute"] else "AÇIK", "mute", [False, True]))
        rows.append(("cycle", "Ses seviyesi", lambda: f"%{s['volume']}", "volume", list(range(0, 101, 10))))
        rows.append(("cycle", "Ses çıkışı", lambda: s["audio_device"][:34], "audio_device", devices))
        rows.append(("cycle", "Ses gecikmesi", lambda: LATENCY_LABEL[s["latency"]], "latency", ["dusuk", "orta", "yuksek"]))
        rows.append(("header", "KONTROLCÜ"))
        rows.append(("action", "Kontrolcüyü ayarla…", self.app.open_controller))
        rows.append(("toggle", "Sol analog çubuk D-pad olarak çalışsın", "stick_as_dpad"))
        rows.append(("toggle", "Titreşim", "rumble"))
        rows.append(("cycle", "Analog ölü bölge", lambda: f"{s['deadzone']:.1f}", "deadzone", [0.2, 0.3, 0.4, 0.5, 0.6, 0.7]))
        rows.append(("header", "KÜTÜPHANE"))
        rows.append(("action", "Oyun klasörü ekle…", self.app.add_library_dir))
        rows.append(("action", "Oyun klasörlerini temizle", self.app.clear_library_dirs))
        rows.append(("action", "Çekirdekleri yönet…", self.app.open_cores))
        rows.append(("header", f"GÜNCELLEME   (OmniPlay {APP_VERSION})"))
        rows.append(("toggle", "Açılışta güncellemeleri denetle", "check_updates"))
        rows.append(("action", "Şimdi denetle", lambda: self.app.start_update_check()))
        rows.append(("action", "Güncellemeyi indir ve kur", self.app.install_update))
        rows.append(("header", "PS2"))
        rows.append(("cycle", "PS2 oyunları", lambda: "OmniPlay içinde" if s["ps2_mode"] == "icinde" else "PCSX2 ile",
                     "ps2_mode", ["icinde", "pcsx2"]))
        bioses = ["otomatik"] + ps2_bios_files()
        rows.append(("cycle", "PS2 BIOS", lambda: s["ps2_bios"][:34], "ps2_bios", bioses))
        rows.append(("cycle", "Çizim iş parçacığı (hız)", lambda: str(s["ps2_threads"]), "ps2_threads", [2, 3, 4, 6, 8]))
        rows.append(("header", f"PERFORMANS   ({device_summary(self.app.device)})"))
        rows.append(("cycle", "Cihaz profili", self.app.profile_text, "device_profile", ["otomatik"] + PROFILES))
        rows.append(("action", "Bu bilgisayara göre yeniden ayarla", self.app.auto_tune))
        rows.append(("toggle", "Menü efektleri", "ui_effects"))
        rows.append(("header", "OYUN"))
        rows.append(("cycle", "Hızlı ileri hızı (TAB)", lambda: f"{s['ff_speed']}x", "ff_speed", [2, 3, 4, 6]))
        rows.append(("cycle", "Otomatik kayıt", lambda: f"{s['autosave_sec']} sn", "autosave_sec", [10, 20, 30, 60]))
        rows.append(("header", ""))
        rows.append(("action", "Hakkında…", self.app.open_about))
        rows.append(("action", "Kapat (ESC)", self.app.close_settings))
        return rows

    def value_text(self, row) -> str:
        s = self.app.settings
        if row[0] == "toggle":
            return "AÇIK" if s[row[2]] else "KAPALI"
        if row[0] == "cycle":
            return row[2]()
        if row[0] == "action" and row[1] == "Oyun klasörü ekle…":
            n = len(self.app.settings["library_dirs"])
            return f"{n} klasör · ENTER ›" if n else "ENTER ›"
        if row[0] == "action" and row[1] == "Güncellemeyi indir ve kur":
            info = self.app.update_info
            return f"{info['version']} hazır · ENTER ›" if info else "Yeni sürüm yok"
        if row[0] == "action" and row[1] == "Şimdi denetle":
            return "Denetleniyor…" if self.app.update_state == "checking" else "ENTER ›"
        if row[0] == "action" and row[1] == "Bu bilgisayara göre yeniden ayarla":
            return "ENTER ›"
        if row[0] == "action" and row[1].endswith("…"):
            return "ENTER ›"
        return ""

    def move(self, d):
        n = len(self.rows)
        i = self.sel
        for _ in range(n):
            i = (i + d) % n
            if self.rows[i][0] != "header":
                self.sel = i
                return

    def change(self, d):
        row = self.rows[self.sel]
        s = self.app.settings
        if row[0] == "toggle":
            s[row[2]] = not s[row[2]]
        elif row[0] == "cycle":
            key, opts = row[3], row[4]
            cur = s[key]
            i = opts.index(cur) if cur in opts else 0
            s[key] = opts[(i + d) % len(opts)]
        else:
            return
        self.app.settings_changed(row)

    def activate(self):
        row = self.rows[self.sel]
        if row[0] in ("toggle", "cycle"):
            self.change(1)
        elif row[0] == "action":
            row[2]()

    def row_at(self, pos):
        x, y = pos
        top, row_h = 110, 30
        i = (y - top) // row_h + self.scroll
        if y >= top and 0 <= i < len(self.rows) and self.rows[i][0] != "header":
            return i
        return None

    def draw(self, screen, fonts):
        f_big, f_mid, f_small = fonts
        sw, sh = screen.get_size()
        draw_backdrop(screen, time.time() % 10000)  # wallpaper, not the library, behind the list
        shade(screen, (4, 6, 26, 215))
        screen.blit(f_big.render("AYARLAR", True, (225, 230, 245)), (40, 24))
        hint = f_small.render("↑↓ seç · ←→ değiştir · ENTER uygula · fare ile tıklanabilir · ESC kapat", True, (130, 145, 190))
        screen.blit(hint, (40, 76))
        row_h, top = 30, 110
        visible = max(4, (sh - top - 30) // row_h)
        if self.sel < self.scroll:
            self.scroll = self.sel
        if self.sel >= self.scroll + visible:
            self.scroll = self.sel - visible + 1
        for i, row in enumerate(self.rows[self.scroll:self.scroll + visible]):
            idx = self.scroll + i
            y = top + i * row_h
            if row[0] == "header":
                if row[1]:
                    screen.blit(f_small.render(row[1], True, (120, 170, 255)), (40, y + 8))
                    pygame.draw.line(screen, (50, 70, 130), (40, y + 26), (sw - 40, y + 26), 1)
                continue
            rect = pygame.Rect(40, y, sw - 80, row_h - 4)
            if idx == self.sel:
                pygame.draw.rect(screen, THEME["select"], rect, border_radius=4)
            screen.blit(f_small.render(row[1], True, (230, 235, 250)), (rect.x + 12, y + 5))
            v = f_small.render(self.value_text(row), True, (170, 200, 255))
            vx = rect.right - v.get_width() - 12
            screen.blit(v, (vx, y + 5))
            if row[0] == "cycle" and row[3] == "volume":
                bar = pygame.Rect(vx - 172, y + 8, 160, 10)
                pygame.draw.rect(screen, (30, 40, 80), bar, border_radius=3)
                fill = bar.copy()
                fill.w = int(bar.w * self.app.settings["volume"] / 100)
                col = (90, 90, 110) if self.app.settings["mute"] else (110, 200, 255)
                pygame.draw.rect(screen, col, fill, border_radius=3)


class ControllerScreen:
    """PCSX2-style input setup per player (port): pick a button, then press a key OR a pad input.

    Player 1 has a keyboard and a pad binding per button; player 2 has a pad binding.
    Automatic mapping fills the pad bindings with the standard layout in one go.
    """

    # Button layout on a 600x300 design canvas: (id, label, kind, cx, cy, w, h)
    LAYOUT = [
        (L2, "L2", "rect", 70, 10, 90, 24), (R2, "R2", "rect", 530, 10, 90, 24),
        (L, "L", "rect", 175, 10, 100, 24), (R, "R", "rect", 425, 10, 100, 24),
        (UP, "↑", "rect", 130, 128, 34, 38), (DOWN, "↓", "rect", 130, 204, 34, 38),
        (LEFT, "←", "rect", 92, 166, 38, 34), (RIGHT, "→", "rect", 168, 166, 38, 34),
        (SELECT, "Select", "pill", 255, 140, 70, 22), (START, "Start", "pill", 345, 140, 70, 22),
        (L3, "L3", "circle", 235, 222, 17, 17), (R3, "R3", "circle", 365, 222, 17, 17),
        (X, "X", "circle", 470, 124, 22, 22), (Y, "Y", "circle", 426, 166, 22, 22),
        (A, "A", "circle", 514, 166, 22, 22), (B, "B", "circle", 470, 208, 22, 22),
    ]
    ORDER = [UP, DOWN, LEFT, RIGHT, A, B, X, Y, L, R, L2, R2, L3, R3, START, SELECT]
    ACTIONS = [("auto", "Otomatik eşle"), ("swap", "Kolları değiştir"), ("rumble", "Titreşim testi"),
               ("clear", "Temizle"), ("default", "Varsayılan"), ("close", "Kapat")]

    def __init__(self, app: "App"):
        self.app = app
        self.port = 0      # 0 = player 1, 1 = player 2
        self.sel = 0       # index into ORDER + ACTIONS
        self.waiting = None
        self.axis_rest = {}
        self.button_rects = {}
        self.tab_rects = {}
        self.action_rects = {}

    # ---- helpers ----
    def pad_table(self) -> dict:
        return self.app.settings["pad" if self.port == 0 else "pad2"]

    def player(self):
        return self.app.players[self.port]

    def style(self) -> str:
        pl = self.player() or next((p for p in self.app.players if p), None)
        return pl.style if pl and pl.is_controller else "xbox"

    def items(self) -> int:
        return len(self.ORDER) + len(self.ACTIONS)

    def start_wait(self, bid):
        self.waiting = bid
        self.axis_rest = {(pl.iid, k): v for pl in self.app.players if pl for k, v in pl.axes.items()}

    def assign_pad(self, value):
        table = self.pad_table()
        for k, v in list(table.items()):  # one input, one button
            if v == value:
                del table[k]
        table[str(self.waiting)] = value
        self.finish_wait()

    def assign_key(self, key):
        if self.port != 0:
            self.app.toast("Klavye yalnızca Oyuncu 1 için. Oyuncu 2'ye koldan tuşa bas.", 3)
            return
        table = self.app.settings["keys"]
        for k, v in list(table.items()):
            if v == key:
                del table[k]
        table[str(self.waiting)] = key
        self.finish_wait()

    def finish_wait(self):
        self.waiting = None
        # Move on to the next button, like walking through a setup wizard.
        self.sel = (self.sel + 1) % len(self.ORDER)
        self.app.save_settings()

    # ---- input ----
    def handle(self, e) -> None:
        if self.waiting is not None:
            self.capture(e)
            return
        if e.type == pygame.KEYDOWN:
            if e.key in (pygame.K_ESCAPE, pygame.K_F3):
                self.app.close_controller()
            elif e.key in (pygame.K_RIGHT, pygame.K_DOWN):
                self.sel = (self.sel + 1) % self.items()
            elif e.key in (pygame.K_LEFT, pygame.K_UP):
                self.sel = (self.sel - 1) % self.items()
            elif e.key in (pygame.K_RETURN, pygame.K_SPACE):
                self.activate()
            elif e.key in (pygame.K_TAB, pygame.K_1, pygame.K_2):
                self.port = {pygame.K_1: 0, pygame.K_2: 1}.get(e.key, 1 - self.port)
            elif e.key == pygame.K_DELETE and self.sel < len(self.ORDER):
                bid = str(self.ORDER[self.sel])
                self.pad_table().pop(bid, None)
                if self.port == 0:
                    self.app.settings["keys"].pop(bid, None)
                self.app.save_settings()
        elif e.type == pygame.MOUSEBUTTONDOWN and e.button == 1:
            for bid, rect in self.button_rects.items():
                if rect.collidepoint(e.pos):
                    self.sel = self.ORDER.index(bid)
                    self.start_wait(bid)
                    return
            for port, rect in self.tab_rects.items():
                if rect.collidepoint(e.pos):
                    self.port = port
                    return
            for i, (name, _) in enumerate(self.ACTIONS):
                if name in self.action_rects and self.action_rects[name].collidepoint(e.pos):
                    self.sel = len(self.ORDER) + i
                    self.action(name)
                    return
        elif e.type == pygame.JOYHATMOTION and e.value != (0, 0):
            d = 1 if (e.value[0] > 0 or e.value[1] < 0) else -1
            self.sel = (self.sel + d) % self.items()
        elif e.type == pygame.JOYBUTTONDOWN:
            if e.button == 0:  # A / Cross
                self.activate()
            elif e.button == 3:  # Y / Triangle: other player
                self.port = 1 - self.port
            elif e.button in (1, 7):  # B / Circle or Start: leave
                self.app.close_controller()

    def capture(self, e):
        """While waiting, the first key OR pad input wins. ESC cancels."""
        if e.type == pygame.KEYDOWN:
            if e.key == pygame.K_ESCAPE:
                self.waiting = None
            else:
                self.assign_key(e.key)
        elif e.type == pygame.MOUSEBUTTONDOWN:
            self.waiting = None
        elif e.type == getattr(pygame, "CONTROLLERBUTTONDOWN", -1) and CBTN.get(e.button) not in (None, "guide"):
            self.assign_pad(f"cbtn:{CBTN[e.button]}")
        elif e.type == getattr(pygame, "CONTROLLERAXISMOTION", -1) and e.axis in CAXIS:
            v = e.value / 32767.0
            rest = self.axis_rest.get((e.instance_id, CAXIS[e.axis]), 0.0)
            if abs(v) > 0.6 and abs(v - rest) > 0.6:
                self.assign_pad(f"caxis:{CAXIS[e.axis]}:{'+' if v > 0 else '-'}")
        elif getattr(e, "synthetic", False):
            pass
        elif e.type == pygame.JOYBUTTONDOWN:
            self.assign_pad(f"btn:{e.button}")
        elif e.type == pygame.JOYHATMOTION and e.value != (0, 0):
            for name, vec in HAT_DIRS.items():
                if vec == tuple(e.value):
                    self.assign_pad(f"hat:{name}")
                    break
        elif e.type == pygame.JOYAXISMOTION:
            rest = self.axis_rest.get((e.instance_id, e.axis), 0.0)
            if abs(e.value) > 0.6 and abs(e.value - rest) > 0.6:
                self.assign_pad(f"axis:{e.axis}:{'+' if e.value > 0 else '-'}")

    def activate(self):
        if self.sel < len(self.ORDER):
            self.start_wait(self.ORDER[self.sel])
        else:
            self.action(self.ACTIONS[self.sel - len(self.ORDER)][0])

    def action(self, name):
        key = "pad" if self.port == 0 else "pad2"
        pl = self.player()
        if name == "auto":
            if pl and not pl.is_controller:
                self.app.settings[key] = {str(k): v for k, v in OLD_DEFAULT_PAD.items()}
                self.app.toast(f"Oyuncu {self.port + 1}: genel kol düzeni yüklendi. Tutmayan tuşları tek tek ata.", 4)
            else:
                self.app.settings[key] = {str(k): v for k, v in DEFAULT_PAD.items()}
                name_ = pl.name if pl else "standart kol"
                self.app.toast(f"Oyuncu {self.port + 1}: {name_} otomatik eşlendi", 3)
        elif name == "default":
            self.app.settings[key] = {str(k): v for k, v in DEFAULT_PAD.items()}
            if self.port == 0:
                self.app.settings["keys"] = {str(k): v for k, v in DEFAULT_KEYS.items()}
            self.app.toast("Varsayılan atamalar yüklendi")
        elif name == "clear":
            self.app.settings[key] = {}
            if self.port == 0:
                self.app.settings["keys"] = {}
            self.app.toast(f"Oyuncu {self.port + 1} atamaları temizlendi")
        elif name == "swap":
            self.app.players.reverse()
            self.app.toast("Kollar yer değiştirdi")
        elif name == "rumble":
            if pl:
                try:
                    pl.dev.rumble(1.0, 1.0, 600)
                    self.app.toast(f"Oyuncu {self.port + 1} kolu titreşiyor…", 2)
                except Exception:
                    self.app.toast("Bu kol titreşimi desteklemiyor")
            else:
                self.app.toast(f"Oyuncu {self.port + 1} için takılı kol yok")
            return
        elif name == "close":
            self.app.close_controller()
            return
        self.app.save_settings()

    # ---- drawing ----
    def draw(self, screen, fonts):
        f_big, f_mid, f_small = fonts
        sw, sh = screen.get_size()
        draw_backdrop(screen, time.time() % 10000)
        shade(screen, (4, 6, 26, 200))
        screen.blit(f_big.render("KONTROLCÜ AYARLARI", True, (225, 230, 245)), (40, 18))

        # Player tabs, with the pad assigned to each
        x = 40
        self.tab_rects = {}
        for port in (0, 1):
            pl = self.app.players[port]
            label = f"OYUNCU {port + 1}"
            surf = f_mid.render(label, True, (240, 245, 255) if self.port == port else (120, 130, 170))
            rect = pygame.Rect(x, 66, surf.get_width() + 28, 34)
            pygame.draw.rect(screen, THEME["select"] if self.port == port else (20, 26, 52), rect, border_radius=6)
            screen.blit(surf, (x + 14, 71))
            self.tab_rects[port] = rect
            x = rect.right + 10
        pl = self.player()
        if pl:
            kind = {"ps": "PlayStation", "nintendo": "Nintendo", "xbox": "Xbox"}[pl.style] if pl.is_controller else "genel kol"
            dev = f"Kol: {pl.name[:30]} ({kind})"
        else:
            dev = "Kol takılı değil" + (" · klavye kullanılabilir" if self.port == 0 else "")
        screen.blit(f_small.render(dev, True, (120, 170, 230)), (x + 12, 75))

        # Gamepad drawing, scaled to the window
        scale = min((sw - 80) / 600, (sh - 330) / 300, 1.6)
        ox = (sw - 600 * scale) / 2
        oy = 114
        sc = lambda v: v * scale
        body = pygame.Rect(ox + sc(40), oy + sc(70), sc(520), sc(200))
        pygame.draw.rect(screen, (34, 40, 70), body, border_radius=int(sc(90)))
        pygame.draw.rect(screen, (70, 84, 140), body, 3, border_radius=int(sc(90)))
        self.button_rects = {}
        pads = self.pad_table()
        keys = self.app.settings["keys"]
        style = self.style()
        tag_font = pygame.font.SysFont("consolas", max(11, int(12 * scale)))
        selected = self.ORDER[self.sel] if self.sel < len(self.ORDER) else None
        for bid, label, kind, cx, cy, w, h in self.LAYOUT:
            rect = pygame.Rect(0, 0, sc(w if kind != "circle" else w * 2), sc(h if kind != "circle" else h * 2))
            rect.center = (ox + sc(cx), oy + sc(cy))
            self.button_rects[bid] = rect
            pressed = self.app.pads[self.port][bid]
            waiting = self.waiting == bid
            fill = (255, 200, 90) if waiting else (110, 220, 140) if pressed else (60, 70, 110)
            border = (255, 255, 255) if bid == selected else (120, 135, 190)
            if kind == "circle":
                pygame.draw.circle(screen, fill, rect.center, rect.w // 2)
                pygame.draw.circle(screen, border, rect.center, rect.w // 2, 3 if bid == selected else 1)
            else:
                rad = rect.h // 2 if kind == "pill" else 6
                pygame.draw.rect(screen, fill, rect, border_radius=rad)
                pygame.draw.rect(screen, border, rect, 3 if bid == selected else 1, border_radius=rad)
            t = f_small.render(label, True, (15, 18, 30) if (pressed or waiting) else (230, 235, 250))
            screen.blit(t, t.get_rect(center=rect.center))
            # Bindings under each button, compact: keyboard line (player 1 only), then pad line
            lines = [(short_label(pads.get(str(bid)), style), (150, 220, 170))]
            if self.port == 0:
                lines.insert(0, (short_label(keys.get(str(bid))), (170, 200, 255)))
            ty = rect.bottom + 2
            for text, colour in lines:
                ts = tag_font.render(text, True, colour)
                screen.blit(ts, ts.get_rect(midtop=(rect.centerx, ty)))
                ty += ts.get_height()

        # Status line
        y = oy + sc(300) + 4
        names = dict(BUTTON_NAMES)
        names.update({L3: "L3", R3: "R3"})
        if self.waiting is not None:
            want = "klavyede bir tuşa YA DA kolda bir tuşa/çubuğa/tetiğe" if self.port == 0 else "kolda bir tuşa/çubuğa/tetiğe"
            msg = f"»  {names[self.waiting]} için {want} bas  (ESC iptal)"
            col = (255, 210, 110)
        elif selected is not None:
            kb = binding_label(keys.get(str(selected))) if self.port == 0 else "—"
            msg = f"{names[selected]}:  klavye {kb}  ·  kol {binding_label(pads.get(str(selected)), style)}"
            col = (200, 210, 240)
        else:
            msg = dict(self.ACTIONS)[self.ACTIONS[self.sel - len(self.ORDER)][0]] + " — ENTER / A ile uygula"
            col = (200, 210, 240)
        m = f_mid.render(msg, True, col)
        screen.blit(m, m.get_rect(center=(sw // 2, y + 12)))
        hint = "Mavi = klavye · yeşil yazı = kol · tıkla ya da D-pad ile seç, ENTER / A ata · TAB / Y oyuncu · B kapat"
        h1 = f_small.render(hint, True, (120, 135, 180))
        screen.blit(h1, h1.get_rect(center=(sw // 2, y + 40)))

        # Action buttons (also reachable with the D-pad after the last button)
        self.action_rects = {}
        widths = [f_small.size(lbl)[0] + 30 for _, lbl in self.ACTIONS]
        total = sum(widths) + 12 * (len(widths) - 1)
        x = max(10, (sw - total) // 2)
        for i, ((name, lbl), w) in enumerate(zip(self.ACTIONS, widths)):
            rect = pygame.Rect(x, sh - 56, w, 34)
            active = self.sel == len(self.ORDER) + i
            pygame.draw.rect(screen, THEME["select"] if active else (30, 40, 80), rect, border_radius=6)
            pygame.draw.rect(screen, (255, 255, 255) if active else (90, 110, 180), rect, 2 if active else 1, border_radius=6)
            s = f_small.render(lbl, True, (230, 235, 250))
            screen.blit(s, s.get_rect(center=rect.center))
            self.action_rects[name] = rect
            x = rect.right + 12


# ───────────────────────── Cheats ─────────────────────────

def parse_cht(text: str) -> list:
    """Read a RetroArch .cht file: cheatN_desc / cheatN_code / cheatN_enable lines."""
    vals = {}
    for line in text.splitlines():
        if "=" in line:
            k, _, v = line.partition("=")
            vals[k.strip()] = v.strip().strip('"')
    out = []
    for i in range(int(vals.get("cheats", "0") or 0)):
        code = vals.get(f"cheat{i}_code", "")
        if code:
            out.append({"desc": vals.get(f"cheat{i}_desc", f"Hile {i + 1}"), "code": code,
                        "enabled": vals.get(f"cheat{i}_enable", "false").lower() == "true"})
    return out


def load_cheats(rom: Path) -> tuple:
    """Return (cheats, source). Our own file wins; otherwise import Mesen 2 and .cht files once."""
    own = CHEATS / (rom.stem + ".json")
    data = read_json(own, None)
    if isinstance(data, list):
        return data, "kayıtlı"
    cheats, sources = [], []
    mesen = read_json(MESEN_CHEATS / (rom.stem + ".json"), None)
    if isinstance(mesen, dict):
        for c in mesen.get("Cheats", []):
            codes = "+".join(x.strip() for x in str(c.get("Codes", "")).split() if x.strip())
            if codes:
                cheats.append({"desc": c.get("Description", "Hile"), "code": codes, "enabled": bool(c.get("Enabled"))})
        sources.append("Mesen 2")
    if CHEATS.is_dir():
        for cht in CHEATS.glob("*.cht"):
            if cht.stem.lower().startswith(rom.stem.lower()[:20]):
                try:
                    cheats += parse_cht(cht.read_text(encoding="utf-8", errors="replace"))
                    sources.append(cht.name)
                except OSError:
                    pass
    return cheats, " + ".join(sources)


class CheatScreen:
    """List of cheats with on/off toggles; add (description + code) and delete."""

    def __init__(self, app: "App"):
        self.app = app
        self.sel = 0
        self.scroll = 0
        self.editing = None  # dict with desc/code/field while adding a cheat
        pygame.key.start_text_input()

    def rows(self):
        return len(self.app.cheats) + 2  # cheats, "add", "close"

    def activate(self):
        n = len(self.app.cheats)
        if self.sel < n:
            c = self.app.cheats[self.sel]
            c["enabled"] = not c["enabled"]
            self.app.cheats_changed()
        elif self.sel == n:
            self.editing = {"desc": "", "code": "", "field": "desc"}
        else:
            self.app.close_cheats()

    def handle(self, e):
        ed = self.editing
        if ed is not None:
            if e.type == pygame.TEXTINPUT:
                if ed["field"] == "code":
                    ed["code"] += "".join(ch for ch in e.text.upper() if ch.isalnum() or ch in "+-:")
                else:
                    ed["desc"] += e.text
            elif e.type == pygame.KEYDOWN:
                if e.key == pygame.K_ESCAPE:
                    self.editing = None
                elif e.key == pygame.K_BACKSPACE:
                    ed[ed["field"]] = ed[ed["field"]][:-1]
                elif e.key == pygame.K_TAB:
                    ed["field"] = "code" if ed["field"] == "desc" else "desc"
                elif e.key == pygame.K_RETURN:
                    if ed["field"] == "desc":
                        ed["field"] = "code"
                    elif ed["code"]:
                        self.app.cheats.append({"desc": ed["desc"] or f"Hile {len(self.app.cheats) + 1}",
                                                "code": ed["code"], "enabled": True})
                        self.editing = None
                        self.sel = len(self.app.cheats) - 1
                        self.app.cheats_changed()
            return
        if e.type == pygame.KEYDOWN:
            if e.key in (pygame.K_ESCAPE, pygame.K_F6):
                self.app.close_cheats()
            elif e.key == pygame.K_UP:
                self.sel = (self.sel - 1) % self.rows()
            elif e.key == pygame.K_DOWN:
                self.sel = (self.sel + 1) % self.rows()
            elif e.key in (pygame.K_RETURN, pygame.K_SPACE):
                self.activate()
            elif e.key == pygame.K_DELETE and self.sel < len(self.app.cheats):
                del self.app.cheats[self.sel]
                self.sel = min(self.sel, self.rows() - 1)
                self.app.cheats_changed()
        elif e.type == pygame.MOUSEBUTTONDOWN and e.button == 1:
            i = (e.pos[1] - 120) // 32 + self.scroll
            if e.pos[1] >= 120 and 0 <= i < self.rows():
                self.sel = i
                self.activate()
        elif e.type == pygame.JOYHATMOTION and e.value[1]:
            self.sel = (self.sel - e.value[1]) % self.rows()
        elif e.type == pygame.JOYBUTTONDOWN:
            if e.button == 0:
                self.activate()
            elif e.button in (1, 7):
                self.app.close_cheats()

    def draw(self, screen, fonts):
        f_big, f_mid, f_small = fonts
        sw, sh = screen.get_size()
        draw_backdrop(screen, time.time() % 10000)  # wallpaper, not the library, behind the list
        shade(screen, (4, 6, 26, 215))
        screen.blit(f_big.render("HİLELER", True, (225, 230, 245)), (40, 22))
        src = f"  ·  kaynak: {self.app.cheat_source}" if self.app.cheat_source else ""
        hint = f"ENTER/tıkla: aç-kapat · DELETE: sil · ESC: kapat{src}"
        screen.blit(f_small.render(hint, True, (130, 145, 190)), (40, 74))
        screen.blit(f_small.render("Önce hızlı kayıt al (F2): bazı hileler oyunu bozabilir.", True, (255, 200, 120)), (40, 94))
        row_h, top = 32, 120
        visible = max(3, (sh - top - 130) // row_h)
        if self.sel < self.scroll:
            self.scroll = self.sel
        if self.sel >= self.scroll + visible:
            self.scroll = self.sel - visible + 1
        labels = [None] * len(self.app.cheats) + ["+  Yeni hile ekle", "Kapat (ESC)"]
        for i in range(self.scroll, min(self.rows(), self.scroll + visible)):
            y = top + (i - self.scroll) * row_h
            rect = pygame.Rect(40, y, sw - 80, row_h - 4)
            if i == self.sel:
                pygame.draw.rect(screen, THEME["select"], rect, border_radius=4)
            if labels[i] is None:
                c = self.app.cheats[i]
                box = pygame.Rect(rect.x + 10, y + 6, 16, 16)
                pygame.draw.rect(screen, (110, 220, 140) if c["enabled"] else (60, 70, 110), box, border_radius=3)
                pygame.draw.rect(screen, (200, 210, 240), box, 1, border_radius=3)
                screen.blit(f_small.render(c["desc"][:48], True, (230, 235, 250)), (rect.x + 36, y + 5))
                code = f_small.render(c["code"][:40], True, (170, 200, 255))
                screen.blit(code, (rect.right - code.get_width() - 12, y + 5))
            else:
                screen.blit(f_small.render(labels[i], True, (150, 220, 170) if i == len(self.app.cheats) else (200, 205, 230)),
                            (rect.x + 12, y + 5))
        if self.editing is not None:
            ed = self.editing
            box = pygame.Rect(40, sh - 125, sw - 80, 110)
            pygame.draw.rect(screen, (16, 22, 48), box, border_radius=8)
            pygame.draw.rect(screen, (90, 120, 200), box, 2, border_radius=8)
            cursor = "_" if int(time.time() * 2) % 2 else " "
            for j, (field, label) in enumerate((("desc", "Açıklama"), ("code", "Kod"))):
                active = ed["field"] == field
                txt = ed[field] + (cursor if active else "")
                col = (255, 220, 130) if active else (190, 200, 230)
                screen.blit(f_small.render(f"{label}: {txt}", True, col), (box.x + 16, box.y + 14 + j * 28))
            tip = "SNES: 7E3402B0 (PAR) veya Game Genie · NES: Game Genie · birden fazla kod: + ile · TAB alan · ENTER kaydet"
            screen.blit(f_small.render(tip, True, (130, 145, 190)), (box.x + 16, box.y + 76))


class CoresScreen:
    """Lists the emulator cores, shows which are installed, downloads missing ones."""

    def __init__(self, app: "App"):
        self.app = app
        self.sel = 0
        self.cores = sorted(core_systems().items(), key=lambda kv: kv[1][0])

    def rows(self) -> int:
        return len(self.cores) + 2  # cores, "download missing", "close"

    def status(self, name) -> str:
        st = self.app.downloads.get(name)
        if st == "downloading":
            return "İndiriliyor…"
        if st and st.startswith("hata"):
            return "Hata — tekrar dene"
        return "Kurulu" if find_core(name) else "Yok — ENTER ile indir"

    def activate(self):
        if self.sel < len(self.cores):
            self.app.start_core_download(self.cores[self.sel][0])
        elif self.sel == len(self.cores):
            missing = [n for n, _ in self.cores if not find_core(n)]
            for n in missing:
                self.app.start_core_download(n)
            if not missing:
                self.app.toast("Bütün çekirdekler kurulu")
        else:
            self.app.cores_screen = None

    def handle(self, e):
        if e.type == pygame.KEYDOWN:
            if e.key in (pygame.K_ESCAPE, pygame.K_F3):
                self.app.cores_screen = None
            elif e.key == pygame.K_UP:
                self.sel = (self.sel - 1) % self.rows()
            elif e.key == pygame.K_DOWN:
                self.sel = (self.sel + 1) % self.rows()
            elif e.key == pygame.K_RETURN:
                self.activate()
        elif e.type == pygame.MOUSEBUTTONDOWN and e.button == 1:
            i = (e.pos[1] - 120) // 34
            if 0 <= i < self.rows():
                self.sel = i
                self.activate()
        elif e.type == pygame.JOYHATMOTION and e.value[1]:
            self.sel = (self.sel - e.value[1]) % self.rows()
        elif e.type == pygame.JOYBUTTONDOWN:
            if e.button == 0:
                self.activate()
            elif e.button in (1, 7):
                self.app.cores_screen = None

    def draw(self, screen, fonts):
        f_big, f_mid, f_small = fonts
        sw, sh = screen.get_size()
        draw_backdrop(screen, time.time() % 10000)
        shade(screen, (4, 6, 26, 200))
        screen.blit(f_big.render("ÇEKİRDEKLER", True, (225, 230, 245)), (40, 22))
        hint = "Emülatör çekirdekleri libretro'nun resmi sunucusundan indirilir · ENTER/A indir · ESC/B kapat"
        screen.blit(f_small.render(hint, True, (130, 145, 190)), (40, 76))
        labels = [None] * len(self.cores) + ["Eksiklerin hepsini indir", "Kapat"]
        for i in range(self.rows()):
            y = 120 + i * 34
            rect = pygame.Rect(40, y, sw - 80, 30)
            if i == self.sel:
                pygame.draw.rect(screen, THEME["select"], rect, border_radius=4)
            if labels[i] is None:
                name, systems = self.cores[i]
                screen.blit(f_small.render(" · ".join(systems), True, (230, 235, 250)), (rect.x + 12, y + 6))
                screen.blit(f_small.render(name.replace("_libretro.dll", ""), True, (130, 145, 190)), (rect.x + 260, y + 6))
                st = self.status(name)
                col = (120, 220, 150) if st == "Kurulu" else (255, 210, 120)
                v = f_small.render(st, True, col)
                screen.blit(v, (rect.right - v.get_width() - 12, y + 6))
            else:
                screen.blit(f_small.render(labels[i], True, (200, 210, 240)), (rect.x + 12, y + 6))


# ───────────────────────── Gamepads ─────────────────────────

class Player:
    """One connected pad: an SDL game controller (standard layout) or a raw joystick."""

    def __init__(self, dev, is_controller: bool):
        self.dev = dev
        self.is_controller = is_controller
        js = dev.as_joystick() if is_controller else dev
        self.iid = js.get_instance_id()
        self.name = (getattr(dev, "name", None) if is_controller else None) or js.get_name() or "Gamepad"
        self.style = pad_style(self.name)
        self.buttons = set()  # controller button names, or raw button numbers
        self.axes = {}        # controller axis names -> -1..1, or raw axis numbers -> -1..1
        self.hat = (0, 0)
        self.rumble_state = [0.0, 0.0]  # strong, weak
        self.rumble_sent = 0.0


# Controller buttons that also drive the menus (as hat / button events the screens already understand).
NAV_BUTTONS = {"up": ("hat", (0, 1)), "down": ("hat", (0, -1)), "left": ("hat", (-1, 0)), "right": ("hat", (1, 0)),
               "a": ("btn", 0), "b": ("btn", 1), "y": ("btn", 3), "start": ("btn", 7), "lb": ("btn", 4), "rb": ("btn", 5)}


# ───────────────────────── App ─────────────────────────

class App:
    def __init__(self, argv):
        pygame.init()
        pygame.display.set_caption("OmniPlay")
        try:
            pygame.display.set_icon(pygame.image.load(str(ASSETS / "icon.png")))
        except (pygame.error, FileNotFoundError):
            pass
        fresh_install = not SETTINGS_PATH.exists()
        self.settings = load_settings()
        self.device = measure_device()
        if fresh_install:  # first start on this PC: pick settings for it (existing users keep theirs)
            self.apply_profile(quiet=True)
        EFFECTS["on"] = self.settings["ui_effects"]
        flags = pygame.RESIZABLE | (pygame.FULLSCREEN if self.settings["start_fullscreen"] else 0)
        self.screen = pygame.display.set_mode((0, 0) if flags & pygame.FULLSCREEN else (W0, H0), flags)
        self.clock = pygame.time.Clock()
        self.f_big = brand_font("RussoOne-Regular.ttf", 38, bold=True)
        self.f_mid = brand_font("ChakraPetch-SemiBold.ttf", 22, bold=True)
        self.f_small = brand_font("ChakraPetch-Regular.ttf", 17)
        for d in (SYSTEM_DIR, SAVES, STATES, CHEATS):
            d.mkdir(exist_ok=True)
        self.recent = read_json(RECENT_PATH, [])
        self.stats = read_json(STATS_PATH, {})       # path -> {"secs": play time, "last": unix time}
        self.tab = "library"                           # library | recent | favorites
        self.sys_filter = ""                           # a system code: the library narrowed to one system
        self.carousel_pos = 0.0                        # animated carousel position (card index)
        self.menu_hits = []                            # clickable rects of the main menu, rebuilt every frame
        self._fonts = {}
        self.query = ""
        self.list_sel = 0
        self.list_scroll = 0
        self.library = scan_library(self.settings["library_dirs"])
        self.downloads = {}                            # core name -> downloading | ok | hata: ...
        self.download_done = deque()
        self.open_after_download = None
        self.cores_screen = None
        self.game_started = 0.0
        self.update_info = {}        # {"version", "url", "page"} when a newer release exists
        self.update_state = ""       # "" | checking | downloading | error text
        if self.settings.get("check_updates", True):
            self.start_update_check(quiet=True)
        self.core: Core | None = None
        self.rom: Path | None = None
        self.audio: AudioOut | None = None
        self.paused = False
        self.help = False
        self.settings_screen: SettingsScreen | None = None
        self.controller_screen: ControllerScreen | None = None
        self.cheat_screen: CheatScreen | None = None
        self.cheats: list = []
        self.cheat_source = ""
        self.pads = [[False] * 16, [False] * 16]  # per player (core port)
        self.pad = self.pads[0]
        self.keys_down = set()
        self.players: list = [None, None]
        if sdl_ctrl:
            try:
                sdl_ctrl.init()
            except Exception:
                pass
        self.pending_ips: Path | None = None
        self.toasts = deque()
        self.sel = 0
        self.last_sram = None
        self.sram_timer = 0.0
        self.external = None  # running PS2 process
        self.quit_requested = False
        self.about = False
        self.welcome = not self.settings.get("welcome_seen", False)
        self.scan = None
        self.fps_shown = 0.0
        if len(argv) > 1:
            self.open_file(Path(argv[1]))

    # ---- settings ----
    def save_settings(self):
        try:
            write_json(SETTINGS_PATH, self.settings)
        except OSError as e:
            self.toast(f"Ayarlar kaydedilemedi: {e}")

    def profile_tier(self) -> str:
        p = self.settings["device_profile"]
        return p if p in PROFILES else device_tier(self.device)

    def profile_text(self) -> str:
        p = self.settings["device_profile"]
        tier = PROFILE_LABEL[self.profile_tier()]
        return f"Otomatik ({tier})" if p == "otomatik" else tier

    def apply_profile(self, quiet=False):
        """Set the performance-related settings for the current profile and save them."""
        tuned = tuned_settings(self.device, self.profile_tier())
        self.settings.update(tuned)
        EFFECTS["on"] = tuned["ui_effects"]
        self.save_settings()
        if not quiet:
            self.toast(f"Ayarlar bu bilgisayara göre yapıldı: {PROFILE_LABEL[self.profile_tier()]}", 4)

    def auto_tune(self):
        self.device = measure_device()
        self.settings["device_profile"] = "otomatik"
        self.apply_profile()
        if self.settings_screen:
            self.settings_screen.rows = self.settings_screen._rows()

    def settings_changed(self, row):
        key = row[3] if row[0] == "cycle" else row[2]
        if key == "latency" and self.audio:
            self.audio.retarget()
        if key == "scale" and self.core and not (self.screen.get_flags() & pygame.FULLSCREEN):
            self.resize_for_game()
        if key == "device_profile":
            self.apply_profile()
        if key == "ui_effects":
            EFFECTS["on"] = self.settings["ui_effects"]
        self.save_settings()

    def reset_controls(self):
        self.settings["keys"] = {str(k): v for k, v in DEFAULT_KEYS.items()}
        self.settings["pad"] = {str(k): v for k, v in DEFAULT_PAD.items()}
        self.save_settings()
        self.toast("Kontroller varsayılana döndü")

    def open_settings(self):
        self.settings_screen = SettingsScreen(self)
        self.paused = bool(self.core)

    def close_settings(self):
        self.settings_screen = None
        self.paused = False

    # ---- library ----
    def rescan_library(self):
        self.library = scan_library(self.settings["library_dirs"])
        self.toast(f"Kütüphane: {len(self.library)} oyun", 2)

    def add_library_dir(self):
        try:
            import tkinter as tk
            from tkinter import filedialog
            root = tk.Tk()
            root.withdraw()
            root.attributes("-topmost", True)
            d = filedialog.askdirectory(title="Oyun klasörü seç")
            root.destroy()
        except Exception as e:
            self.toast(f"Klasör penceresi açılamadı: {e}")
            return
        if d and d not in self.settings["library_dirs"]:
            self.settings["library_dirs"].append(d)
            self.save_settings()
            self.rescan_library()

    def clear_library_dirs(self):
        self.settings["library_dirs"] = []
        self.save_settings()
        self.library = []
        self.toast("Oyun klasörleri temizlendi")

    def visible_games(self) -> list:
        if self.tab == "recent":
            games = [{"path": r["path"], "title": clean_title(r.get("title", "")), "system": r.get("system", "?")}
                     for r in self.recent]
        elif self.tab == "favorites":
            known = {g["path"]: g for g in self.library}
            games = [known.get(p) or {"path": p, "title": clean_title(Path(p).stem),
                                      "system": SYSTEMS.get(Path(p).suffix.lower(), ("?",))[0]}
                     for p in self.settings["favorites"]]
        else:
            games = self.library
        if self.sys_filter and self.tab == "library":
            games = [g for g in games if g["system"] == self.sys_filter]
        q = self.query.lower().strip()
        if q:
            games = [g for g in games if q in g["title"].lower() or q == g["system"].lower()]
        return games

    def toggle_favorite(self, path: str):
        favs = self.settings["favorites"]
        if path in favs:
            favs.remove(path)
            self.toast("Favorilerden çıkarıldı", 1.5)
        else:
            favs.append(path)
            self.toast("Favorilere eklendi", 1.5)
        self.save_settings()

    def views(self) -> list:
        """Carousel cards: all games, recent, favourites, then one card per system in the library."""
        present = {g["system"] for g in self.library}
        return ([("library", ""), ("recent", ""), ("favorites", "")]
                + [("library", c) for c in SYSTEM_ORDER if c in present]
                + [("library", c) for c in sorted(present - set(SYSTEM_ORDER))])

    def view_index(self, views=None) -> int:
        views = views or self.views()
        cur = (self.tab, self.sys_filter if self.tab == "library" else "")
        return views.index(cur) if cur in views else 0

    def set_view(self, i: int):
        views = self.views()
        self.tab, self.sys_filter = views[i % len(views)]
        self.list_sel = self.list_scroll = 0

    def switch_tab(self, d):
        """Left/right (or LB/RB): the next card in the system carousel."""
        self.set_view(self.view_index() + d)

    def record_play_time(self):
        if not self.rom or not self.game_started:
            return
        st = self.stats.setdefault(str(self.rom), {"secs": 0, "last": 0})
        st["secs"] = int(st.get("secs", 0) + (time.time() - self.game_started))
        st["last"] = int(time.time())
        self.game_started = 0.0
        try:
            write_json(STATS_PATH, self.stats)
        except OSError:
            pass

    # ---- updates ----
    def start_update_check(self, quiet=False):
        if self.update_state in ("checking", "downloading"):
            return
        self.update_state = "checking"

        def work():
            res = check_update()
            self.download_done.append(("__update__", res, quiet))

        threading.Thread(target=work, daemon=True).start()

    def install_update(self):
        info = self.update_info
        if not info:
            self.toast("Yeni sürüm yok")
            return
        if not info.get("url"):
            self.toast("Bu sürümde kurulum dosyası yok, sayfası tarayıcıda açılıyor")
            import webbrowser
            webbrowser.open(info.get("page") or f"https://github.com/{UPDATE_REPO}/releases")
            return
        self.update_state = "downloading"
        self.toast(f"OmniPlay {info['version']} indiriliyor…", 5)

        def work():
            try:
                import tempfile
                target = Path(tempfile.gettempdir()) / f"OmniPlay-Setup-{info['version']}.exe"
                with urllib.request.urlopen(info["url"], timeout=300) as r:
                    target.write_bytes(r.read())
                self.download_done.append(("__setup__", str(target), None))
            except Exception as e:
                self.download_done.append(("__setup__", "", str(e)))

        threading.Thread(target=work, daemon=True).start()

    def run_setup_and_quit(self, setup: str):
        """Hand over to the installer: it closes OmniPlay, updates in place and starts it again."""
        self.close_game()
        try:
            subprocess.Popen([setup, "/SILENT", "/SUPPRESSMSGBOXES", "/NORESTART", "/CLOSEAPPLICATIONS"])
        except OSError as e:
            self.toast(f"Kurulum başlatılamadı: {e}", 6)
            return
        self.quit_requested = True

    # ---- cores ----
    def open_about(self):
        self.settings_screen = None
        self.about = True

    def open_cores(self):
        self.cores_screen = CoresScreen(self)

    def start_core_download(self, name: str, then_open: Path | None = None):
        if self.downloads.get(name) == "downloading":
            return
        self.downloads[name] = "downloading"
        if then_open:
            self.open_after_download = (name, then_open)
        self.toast(f"Çekirdek indiriliyor: {name.replace('_libretro.dll', '')}…", 4)

        def work():
            err = download_core(name)
            self.download_done.append((name, err))

        threading.Thread(target=work, daemon=True).start()

    def process_downloads(self):
        while self.download_done:
            item = self.download_done.popleft()
            if item[0] == "__update__":
                _, res, quiet = item
                self.update_state = ""
                if res.get("error"):
                    if not quiet:
                        self.toast("Güncelleme denetlenemedi (internet yok ya da sürüm yayınlanmamış)", 4)
                elif res:
                    self.update_info = res
                    self.toast(f"Yeni sürüm hazır: OmniPlay {res['version']} — F10 ile güncelle", 8)
                elif not quiet:
                    self.toast(f"OmniPlay güncel (sürüm {APP_VERSION})", 3)
                continue
            if item[0] == "__setup__":
                _, setup, err = item
                self.update_state = ""
                if err:
                    self.toast(f"Güncelleme indirilemedi: {err[:60]}", 6)
                else:
                    self.run_setup_and_quit(setup)
                continue
            name, err = item
            short = name.replace("_libretro.dll", "")
            if err:
                self.downloads[name] = "hata: " + err
                self.toast(f"İndirilemedi ({short}): {err[:60]}", 7)
            else:
                self.downloads[name] = "ok"
                self.toast(f"Çekirdek hazır: {short}", 3)
                if self.open_after_download and self.open_after_download[0] == name:
                    path = self.open_after_download[1]
                    self.open_after_download = None
                    self.open_file(path)

    def open_controller(self):
        self.controller_screen = ControllerScreen(self)

    def open_cheats(self):
        if not self.core:
            self.toast("Hileler için önce bir oyun aç")
            return
        self.cheat_screen = CheatScreen(self)
        self.paused = True

    def close_cheats(self):
        self.cheat_screen = None
        self.paused = False
        pygame.key.stop_text_input()

    def cheats_changed(self):
        n = self.core.apply_cheats(self.cheats) if self.core else 0
        try:
            write_json(CHEATS / (self.rom.stem + ".json"), self.cheats)
        except OSError as e:
            self.toast(f"Hileler kaydedilemedi: {e}")
        self.toast(f"Aktif hile kodu: {n}", 1.5)

    def close_controller(self):
        self.controller_screen = None

    def change_volume(self, delta=0, toggle_mute=False):
        s = self.settings
        if toggle_mute:
            s["mute"] = not s["mute"]
        else:
            s["volume"] = max(0, min(100, s["volume"] + delta))
            s["mute"] = False
        self.toast("Ses: KAPALI" if s["mute"] else f"Ses seviyesi: %{s['volume']}", 1.5)
        self.save_settings()

    # ---- messages ----
    def toast(self, text, secs=3.0):
        self.toasts.append((text, time.time() + secs))
        while len(self.toasts) > 4:
            self.toasts.popleft()

    # ---- opening files ----
    def open_file(self, path: Path):
        ext = path.suffix.lower()
        if ext == ".ips":
            self.pending_ips = path
            self.toast(f"Yama seçildi: {path.name} — şimdi ROM'u bırak.", 5)
            return
        if ext not in SYSTEMS:
            self.toast(f"Desteklenmeyen dosya: {path.name}", 5)
            return
        if not path.is_file():
            self.toast(f"Dosya bulunamadı: {path}", 5)
            return
        system, core_name = SYSTEMS[ext]
        self.close_game()
        if system == "PS2" and self.settings["ps2_mode"] == "pcsx2":
            self.start_ps2(path)
        else:
            self.start_core(path, system, core_name)
        self.remember(path, system)

    def remember(self, path: Path, system: str):
        self.stats.setdefault(str(path), {"secs": 0, "last": 0})["last"] = int(time.time())
        entry = {"path": str(path), "system": system, "title": path.stem}
        self.recent = [entry] + [r for r in self.recent if r.get("path") != str(path)]
        self.recent = self.recent[:10]
        try:
            write_json(RECENT_PATH, self.recent)
        except OSError:
            pass

    def start_core(self, rom: Path, system: str, core_name: str):
        dll = find_core(core_name)
        if not dll:
            # First time this system is played: fetch its core, then open the game.
            self.start_core_download(core_name, then_open=rom)
            return
        data = None
        patch = self.pending_ips or (rom.with_suffix(".ips") if rom.with_suffix(".ips").is_file() else None)
        self.pending_ips = None
        if patch and system not in ("PS1", "PS2"):
            try:
                buf = bytearray(rom.read_bytes())
                n = apply_ips(buf, patch.read_bytes())
                data = bytes(buf)
                self.toast(f"Yama uygulandı: {patch.name} ({n} kayıt)", 5)
            except (OSError, ValueError) as e:
                self.toast(f"Yama uygulanamadı: {e}", 6)
        if system == "PS1" and not any(p.suffix.lower() == ".bin" and p.name.lower().startswith("scph") for p in SYSTEM_DIR.iterdir()):
            self.toast("PS1 BIOS yok: kendi BIOS dosyanı (örn. scph5501.bin) system klasörüne koy.", 8)
        overrides = {}
        if system == "PS2":
            if not prepare_ps2_bios():
                self.toast("PS2 BIOS yok: kendi BIOS dosyanı system/pcsx2/bios klasörüne koy.", 8)
                return
            bios = pick_ps2_bios(self.settings["ps2_bios"])
            overrides = {"pcsx2_renderer": "Software (SW)", "pcsx2_bios": bios,
                         "pcsx2_sw_renderer_threads": str(self.settings["ps2_threads"])}
            self.toast("PS2 yükleniyor… ilk açılış birkaç saniye sürebilir.", 5)
            self.draw_menu(time.time())
            self.draw_toasts()
            pygame.display.flip()
        try:
            core = Core(dll, self)
            core.overrides = {k: v.encode("utf-8") for k, v in overrides.items() if v}
            core.keep_loaded = system == "PS2"
            core.start(rom, data)
        except (OSError, RuntimeError, AttributeError) as e:
            self.toast(str(e), 7)
            return
        self.core, self.rom = core, rom
        self.game_started = time.time()
        self.paused = False
        srm = SAVES / (rom.stem + ".srm")
        if srm.is_file():
            core.load_sram(srm.read_bytes())
        self.last_sram = core.sram()
        self.cheats, self.cheat_source = load_cheats(rom)
        active = core.apply_cheats(self.cheats)
        if self.cheats:
            self.toast(f"{len(self.cheats)} hile yüklendi ({active} kod aktif) — F6 hile menüsü", 5)
            if self.cheat_source != "kayıtlı":
                try:
                    write_json(CHEATS / (rom.stem + ".json"), self.cheats)
                except OSError:
                    pass
        self.audio = open_audio(int(round(core.timing[1])) or 44100, self.settings)
        if not self.audio.dev:
            self.toast("Ses aygıtı açılamadı, sessiz devam ediliyor")
        pygame.display.set_caption(f"OMNIPLAY — {rom.stem}")
        self.resize_for_game()
        self.toast(f"{system} · {core.name} — F1 kontroller · F3 ayarlar", 4)

    def resize_for_game(self):
        if not self.core or self.screen.get_flags() & pygame.FULLSCREEN:
            return
        w, h, aspect = self.core.geometry
        scale = int(self.settings.get("scale", 3))
        aspect = aspect if aspect and aspect > 0 else w / h
        ww, wh = int(h * scale * aspect), h * scale
        # Never open a window bigger than ~85% of the desktop (PS2 frames are already 512x448+).
        try:
            dw, dh = pygame.display.get_desktop_sizes()[0]
        except (pygame.error, IndexError):
            dw, dh = 1920, 1080
        fit = min(1.0, dw * 0.85 / ww, dh * 0.85 / wh)
        ww, wh = int(ww * fit), int(wh * fit)
        self.screen = pygame.display.set_mode((max(640, ww), max(480, wh)), pygame.RESIZABLE)

    def start_ps2(self, iso: Path):
        exe = Path(self.settings.get("pcsx2", ""))
        if not exe.is_file():
            self.toast("PCSX2 bulunamadı. settings.json içinde 'pcsx2' yolunu ayarla.", 7)
            return
        self.toast("PS2 oyunu PCSX2 ile tam ekran açılıyor… Kapatınca buraya dönersin.", 6)
        cmd = [str(exe), "-fullscreen", "-batch", "--", str(iso)]  # verified with pcsx2-qt 2.8.2 -help
        try:
            proc = subprocess.Popen(cmd, cwd=str(exe.parent))  # argument list, no shell
        except OSError as e:
            self.toast(f"PCSX2 başlatılamadı: {e}", 7)
            return
        self.external = proc
        pygame.display.iconify()
        threading.Thread(target=self._wait_external, args=(proc,), daemon=True).start()

    def _wait_external(self, proc):
        proc.wait()
        self.external = None

    def close_game(self):
        if not self.core:
            return
        self.record_play_time()
        self.flush_sram(force=True)
        if self.audio:
            self.audio.close()
            self.audio = None
        try:
            self.core.stop()
        except OSError:
            pass
        self.core, self.rom = None, None
        self.paused = False
        pygame.display.set_caption("OMNIPLAY")

    # ---- saves ----
    def flush_sram(self, force=False):
        if not self.core or not self.rom:
            return
        blob = self.core.sram()
        if blob and (force or blob != self.last_sram):
            try:
                (SAVES / (self.rom.stem + ".srm")).write_bytes(blob)
                self.last_sram = blob
            except OSError as e:
                self.toast(f"Kayıt yazılamadı: {e}")

    def quick_save(self):
        blob = self.core.save_state() if self.core else None
        if blob:
            (STATES / (self.rom.stem + ".state")).write_bytes(blob)
            self.toast("Hızlı kayıt alındı (F4 ile yükle)")
        else:
            self.toast("Bu oyunda hızlı kayıt desteklenmiyor")

    def quick_load(self):
        p = STATES / (self.rom.stem + ".state") if self.rom else None
        if p and p.is_file() and self.core.load_state(p.read_bytes()):
            if self.audio:
                self.audio.clear()
            self.toast("Hızlı kayıt yüklendi")
        else:
            self.toast("Hızlı kayıt bulunamadı")

    # ---- input ----
    def update_pad(self):
        dz = float(self.settings["deadzone"])
        for i in range(2):
            p = [False] * 16
            if i == 0:  # the keyboard always plays as player 1
                for bid, key in self.settings["keys"].items():
                    if key in self.keys_down:
                        p[int(bid)] = True
            pl = self.players[i]
            if pl:
                for bid, binding in self.settings["pad" if i == 0 else "pad2"].items():
                    if self.pad_input_active(binding, dz, pl):
                        p[int(bid)] = True
                if self.settings["stick_as_dpad"]:
                    ax, ay = self.stick_value(i, 0, 0), self.stick_value(i, 0, 1)
                    p[LEFT] |= ax < -dz
                    p[RIGHT] |= ax > dz
                    p[UP] |= ay < -dz
                    p[DOWN] |= ay > dz
            self.pads[i][:] = p
        self.pad = self.pads[0]

    def pad_input_active(self, binding, dz, pl) -> bool:
        if not isinstance(binding, str):
            return False
        kind, _, rest = binding.partition(":")
        if pl.is_controller:
            if kind == "cbtn":
                return rest in pl.buttons
            if kind == "caxis":
                name, _, sign = rest.partition(":")
                v = pl.axes.get(name, 0.0)
                return v > dz if sign == "+" else v < -dz
            return False
        if kind == "btn":
            return int(rest) in pl.buttons
        if kind == "hat":
            hx, hy = pl.hat
            vx, vy = HAT_DIRS.get(rest, (0, 0))
            return bool((vx and hx == vx) or (vy and hy == vy))
        if kind == "axis":
            axis, _, sign = rest.partition(":")
            v = pl.axes.get(int(axis), -1.0 if int(axis) in (4, 5) else 0.0)
            return v > dz if sign == "+" else v < -dz
        return False

    def stick_value(self, port, index, id_) -> float:
        """Analog stick for a core port: index 0 = left, 1 = right; id_ 0 = x, 1 = y. Range -1..1."""
        pl = self.players[port] if port < 2 else None
        if not pl:
            return 0.0
        if pl.is_controller:
            v = pl.axes.get((("lx", "ly"), ("rx", "ry"))[index][id_], 0.0)
        else:
            v = pl.axes.get((0 if index == 0 else 2) + id_, 0.0)
        return max(-1.0, min(1.0, v))

    def rumble(self, port, effect, strength):
        pl = self.players[port] if port < 2 else None
        if not pl or not self.settings["rumble"]:
            return
        pl.rumble_state[1 if effect else 0] = strength / 65535.0
        now = time.time()
        if now - pl.rumble_sent < 0.12 and any(pl.rumble_state):
            return
        pl.rumble_sent = now
        strong, weak = pl.rumble_state
        try:
            if strong or weak:
                pl.dev.rumble(strong, weak, 250)
            else:
                pl.dev.stop_rumble()
        except Exception:
            pass

    # ---- gamepad hot-plug ----
    def player_for(self, iid):
        for i, pl in enumerate(self.players):
            if pl and pl.iid == iid:
                return i, pl
        return None, None

    def add_pad(self, dev, is_controller):
        try:
            pl = Player(dev, is_controller)
        except Exception as e:
            print("pad:", e)
            return
        if self.player_for(pl.iid)[1]:
            return
        for i in range(2):
            if self.players[i] is None:
                self.players[i] = pl
                kind = {"ps": "PlayStation", "nintendo": "Nintendo", "xbox": "Xbox"}[pl.style] if is_controller else "genel"
                self.toast(f"Oyuncu {i + 1}: {pl.name} ({kind} düzeni)", 4)
                return
        self.toast("En fazla 2 kol destekleniyor", 3)

    def remove_pad(self, iid):
        i, pl = self.player_for(iid)
        if pl:
            self.players[i] = None
            self.toast(f"Oyuncu {i + 1} kolu çıkarıldı", 3)

    def pick_file(self):
        try:
            import tkinter as tk
            from tkinter import filedialog
            root = tk.Tk()
            root.withdraw()
            root.attributes("-topmost", True)
            path = filedialog.askopenfilename(
                title="ROM seç",
                filetypes=[("Oyunlar", " ".join("*" + ext for ext in SYSTEMS) + " *.ips"), ("Tümü", "*.*")])
            root.destroy()
        except Exception as e:
            self.toast(f"Dosya penceresi açılamadı: {e}")
            return
        if path:
            self.open_file(Path(path))

    def handle_settings_event(self, e) -> None:
        ss = self.settings_screen
        if e.type == pygame.MOUSEBUTTONDOWN and e.button in (1, 4, 5):
            if e.button == 4:
                ss.move(-1)
            elif e.button == 5:
                ss.move(1)
            else:
                i = ss.row_at(e.pos)
                if i is not None:
                    ss.sel = i
                    ss.activate()
            return
        if e.type == pygame.KEYDOWN:
            if e.key in (pygame.K_ESCAPE, pygame.K_F3):
                self.close_settings()
            elif e.key == pygame.K_UP:
                ss.move(-1)
            elif e.key == pygame.K_DOWN:
                ss.move(1)
            elif e.key == pygame.K_LEFT:
                ss.change(-1)
            elif e.key == pygame.K_RIGHT:
                ss.change(1)
            elif e.key == pygame.K_RETURN:
                ss.activate()
        elif e.type == pygame.JOYHATMOTION:
            hx, hy = e.value
            if hy:
                ss.move(-hy)
            elif hx:
                ss.change(hx)
        elif e.type == pygame.JOYBUTTONDOWN:
            if e.button == 0:
                ss.activate()
            elif e.button in (1, 7):
                self.close_settings()

    def handle_event(self, e) -> bool:
        if e.type == pygame.QUIT:
            return False
        if e.type == pygame.DROPFILE:
            self.settings_screen = None
            self.open_file(Path(e.file))
            return True
        nav = None
        if e.type == pygame.KEYDOWN:
            self.keys_down.add(e.key)
        elif e.type == pygame.KEYUP:
            self.keys_down.discard(e.key)
        elif sdl_ctrl and e.type == pygame.CONTROLLERDEVICEADDED:
            try:
                self.add_pad(sdl_ctrl.Controller(e.device_index), True)
            except Exception as ex:
                print("controller:", ex)
            return True
        elif e.type == pygame.JOYDEVICEADDED:
            if not (sdl_ctrl and sdl_ctrl.is_controller(e.device_index)):
                self.add_pad(pygame.joystick.Joystick(e.device_index), False)
            return True
        elif e.type in (pygame.JOYDEVICEREMOVED, getattr(pygame, "CONTROLLERDEVICEREMOVED", -1)):
            self.remove_pad(e.instance_id)
            return True
        elif e.type in (getattr(pygame, "CONTROLLERBUTTONDOWN", -1), getattr(pygame, "CONTROLLERBUTTONUP", -1)):
            _, pl = self.player_for(e.instance_id)
            name = CBTN.get(e.button)
            down = e.type == pygame.CONTROLLERBUTTONDOWN
            if pl and name:
                (pl.buttons.add if down else pl.buttons.discard)(name)
            if down and name in NAV_BUTTONS:
                kind, val = NAV_BUTTONS[name]
                nav = (pygame.event.Event(pygame.JOYHATMOTION, value=val, instance_id=-1, synthetic=True) if kind == "hat"
                       else pygame.event.Event(pygame.JOYBUTTONDOWN, button=val, instance_id=-1, synthetic=True))
            # Back + Start together pauses the game from the pad.
            if down and pl and self.core and {"back", "start"} <= pl.buttons:
                self.paused = not self.paused
                return True
        elif e.type == getattr(pygame, "CONTROLLERAXISMOTION", -1):
            _, pl = self.player_for(e.instance_id)
            name = CAXIS.get(e.axis)
            if pl and name:
                pl.axes[name] = max(-1.0, min(1.0, e.value / 32767.0))
        elif e.type in (pygame.JOYBUTTONDOWN, pygame.JOYBUTTONUP, pygame.JOYHATMOTION, pygame.JOYAXISMOTION):
            _, pl = self.player_for(e.instance_id)
            if pl and pl.is_controller:
                return True  # the controller events above already carry this press
            if pl:
                if e.type == pygame.JOYBUTTONDOWN:
                    pl.buttons.add(e.button)
                elif e.type == pygame.JOYBUTTONUP:
                    pl.buttons.discard(e.button)
                elif e.type == pygame.JOYHATMOTION:
                    pl.hat = e.value
                else:
                    pl.axes[e.axis] = e.value
        capturing = self.controller_screen is not None and self.controller_screen.waiting is not None
        if nav is not None and not capturing:
            e = nav

        if self.welcome or self.about:
            if e.type in (pygame.KEYDOWN, pygame.MOUSEBUTTONDOWN, pygame.JOYBUTTONDOWN):
                if self.welcome:
                    self.welcome = False
                    self.settings["welcome_seen"] = True
                    self.save_settings()
                self.about = False
            return True

        if self.cores_screen:
            self.cores_screen.handle(e)
            return True

        if self.cheat_screen:
            self.cheat_screen.handle(e)
            return True

        if self.controller_screen:
            self.controller_screen.handle(e)
            return True

        if e.type == pygame.KEYDOWN and e.key in (pygame.K_F7, pygame.K_F8, pygame.K_F9):
            if e.key == pygame.K_F9:
                self.change_volume(toggle_mute=True)
            else:
                self.change_volume(-10 if e.key == pygame.K_F7 else 10)
            return True

        if self.settings_screen:
            self.handle_settings_event(e)
            return True

        if e.type == pygame.KEYDOWN:
            if e.key == pygame.K_F11:
                pygame.display.toggle_fullscreen()
            elif e.key == pygame.K_F1:
                self.help = not self.help
            elif e.key == pygame.K_F3:
                self.open_settings()
            elif self.core:
                if e.key == pygame.K_ESCAPE:
                    self.paused = not self.paused
                elif self.paused and e.key == pygame.K_m:
                    self.close_game()
                elif e.key == pygame.K_F2:
                    self.quick_save()
                elif e.key == pygame.K_F6:
                    self.open_cheats()
                elif e.key == pygame.K_F4:
                    self.quick_load()
                elif e.key == pygame.K_p:
                    self.paused = not self.paused
            else:
                return self.handle_menu_key(e)
        elif e.type == pygame.JOYBUTTONDOWN and self.core and self.paused:
            if e.button in (1, 7):
                self.paused = False
            elif e.button == 3:
                self.close_game()
        elif e.type == pygame.TEXTINPUT and not self.core:
            if e.text.isprintable() and not (pygame.key.get_mods() & pygame.KMOD_CTRL):
                self.query += e.text
                self.list_sel = self.list_scroll = 0
        elif e.type == pygame.JOYBUTTONDOWN and not self.core:
            games = self.visible_games()
            if e.button == 0 and games:
                self.open_file(Path(games[min(self.list_sel, len(games) - 1)]["path"]))
            elif e.button == 3 and games:
                self.toggle_favorite(games[min(self.list_sel, len(games) - 1)]["path"])
            elif e.button == 7:
                self.open_settings()
            elif e.button in (4, 5):
                self.switch_tab(-1 if e.button == 4 else 1)
        elif e.type == pygame.MOUSEBUTTONDOWN and not self.core and not self.external:
            self.handle_menu_click(e)
        elif e.type == pygame.JOYHATMOTION and not self.core:
            hx, hy = e.value
            if hy:
                self.move_list(-hy)
            elif hx:
                self.switch_tab(hx)
        return True

    def move_list(self, d):
        n = len(self.visible_games())
        if n:
            self.list_sel = max(0, min(n - 1, self.list_sel + d))

    def handle_menu_key(self, e) -> bool:
        ctrl = e.mod & pygame.KMOD_CTRL
        games = self.visible_games()
        if e.key == pygame.K_ESCAPE:
            if self.query:
                self.query = ""
                self.list_sel = self.list_scroll = 0
                return True
            return False
        if e.key == pygame.K_o and ctrl:
            self.pick_file()
        elif e.key == pygame.K_UP:
            self.move_list(-1)
        elif e.key == pygame.K_DOWN:
            self.move_list(1)
        elif e.key == pygame.K_PAGEUP:
            self.move_list(-8)
        elif e.key == pygame.K_PAGEDOWN:
            self.move_list(8)
        elif e.key in (pygame.K_LEFT, pygame.K_RIGHT):
            self.switch_tab(-1 if e.key == pygame.K_LEFT else 1)
        elif e.key == pygame.K_TAB:
            self.switch_tab(1)
        elif e.key == pygame.K_RETURN and games:
            self.open_file(Path(games[min(self.list_sel, len(games) - 1)]["path"]))
        elif e.key == pygame.K_F2 and games:
            self.toggle_favorite(games[min(self.list_sel, len(games) - 1)]["path"])
        elif e.key == pygame.K_F5:
            self.rescan_library()
        elif e.key == pygame.K_F10:
            self.install_update() if self.update_info else self.start_update_check()
        elif e.key == pygame.K_BACKSPACE:
            self.query = self.query[:-1]
            self.list_sel = self.list_scroll = 0
        return True

    # ---- drawing ----
    def scanlines(self, size):
        if not self.scan or self.scan.get_size() != size:
            s = pygame.Surface(size, pygame.SRCALPHA)
            for y in range(0, size[1], 3):
                pygame.draw.line(s, (0, 0, 0, 80), (0, y), (size[0], y))
            self.scan = s
        return self.scan

    def draw_game(self):
        s = self.screen
        s.fill((0, 0, 0))
        frame = self.core.frame
        if frame:
            sw, sh = s.get_size()
            w, h, aspect = self.core.geometry
            mode = self.settings["aspect"]
            if mode == "4:3":
                aspect = 4 / 3
            elif not aspect or aspect <= 0:
                aspect = w / h if h else 4 / 3
            if mode == "doldur":
                tw, th = sw, sh
            else:
                th = sh
                tw = int(th * aspect)
                if tw > sw:
                    tw, th = sw, int(sw / aspect)
            scaler = pygame.transform.smoothscale if self.settings["smooth"] else pygame.transform.scale
            src = frame if frame.get_bitsize() in (24, 32) or not self.settings["smooth"] else frame.convert()
            img = scaler(src, (tw, th))
            pos = ((sw - tw) // 2, (sh - th) // 2)
            s.blit(img, pos)
            if self.settings["scanlines"]:
                s.blit(self.scanlines((tw, th)), pos)
        if self.settings["show_fps"]:
            self.fps_shown = self.fps_shown * 0.9 + self.clock.get_fps() * 0.1
            f = self.f_small.render(f"{self.fps_shown:.0f} FPS", True, (120, 255, 140))
            s.blit(f, (s.get_width() - f.get_width() - 10, 10))
        if self.paused and not self.settings_screen and not self.cheat_screen:
            self.overlay("DURAKLATILDI", ["ESC / kolda B: devam et", "M / kolda Y: ana menüye dön",
                                         "Kolda Back+Start: duraklat", "F2 hızlı kayıt · F4 yükle",
                                         "F3 ayarlar · F6 hileler · F11 tam ekran"])

    def overlay(self, title, lines):
        s = self.screen
        sw, sh = s.get_size()
        shade(s, (2, 4, 18, 200))
        wmax = max([self.f_big.size(title)[0]] + [self.f_small.size(line)[0] for line in lines])
        title_y = sh // 2 - 48
        card_top = title_y - 46
        card = pygame.Rect(0, card_top, min(sw - 40, wmax + 80), sh // 2 + max(0, len(lines) - 1) * 26 + 34 - card_top)
        card.centerx = sw // 2
        panel(s, card, radius=18, fill=(8, 12, 46, 240), edge=(*THEME["accent"], 170))
        t = gradient_text(self.f_big, title, THEME["accent"], THEME["accent2"])
        s.blit(t, t.get_rect(center=(sw // 2, title_y)))
        for i, line in enumerate(lines):
            r = self.f_small.render(line, True, (170, 185, 230))
            s.blit(r, r.get_rect(center=(sw // 2, sh // 2 + i * 26)))

    def draw_menu(self, t):
        """Main menu, console style (EmulationStation-like): a system carousel on top, the game list on the
        left and a detail panel for the highlighted game on the right. The selected system tints the screen.
        Kept in one place so a new visual design only has to replace this method."""
        s = self.screen
        sw, sh = s.get_size()
        T = THEME
        f_big, f_mid, f_small = self.f_big, self.f_mid, self.f_small
        self.menu_hits = []
        draw_backdrop(s, t)
        views = self.views()
        vi = self.view_index(views)
        tint = SYSTEM_INFO.get(self.sys_filter, SYSTEM_INFO["*"])[2]
        glow = _glow(int(sw * 0.45), tint)
        s.blit(glow, glow.get_rect(center=(sw // 2, 40)))

        # Header: logo, version, update badge, drop hint
        logo = load_logo(40)
        if logo:
            s.blit(logo, (32, 16))
            hx = 32 + logo.get_width() + 12
        else:
            title = gradient_text(f_mid, "OMNIPLAY", T["accent"], T["accent2"])
            s.blit(title, (32, 22))
            hx = 40 + title.get_width()
        ver = f_small.render(f"v{APP_VERSION}", True, T["muted"])
        s.blit(ver, (hx, 26))
        if self.update_info:
            u = f_small.render(f"Yeni sürüm {self.update_info['version']} hazır — F10 ile güncelle", True, (20, 20, 30))
            ur = pygame.Rect(sw - u.get_width() - 52, 18, u.get_width() + 20, u.get_height() + 10)
            pygame.draw.rect(s, (120, 240, 170), ur, border_radius=6)
            s.blit(u, (ur.x + 10, ur.y + 5))
        else:
            h = f_small.render("ROM'u pencereye sürükle bırak · Ctrl+O dosya seç", True, T["muted"])
            s.blit(h, (sw - h.get_width() - 32, 26))

        # System carousel: the centre card slides smoothly towards the selected view.
        target = float(vi)
        if not EFFECTS["on"] or abs(self.carousel_pos - target) > 3:
            self.carousel_pos = target
        else:
            self.carousel_pos += (target - self.carousel_pos) * 0.22
        cw, ch, cy = min(380, int(sw * 0.34)), 132, 70
        step = cw + 28
        for k, (tab, sysc) in enumerate(views):
            off = k - self.carousel_pos
            if abs(off) > 2.6:
                continue
            scale = 1.0 - min(1.0, abs(off)) * 0.16
            w, h = int(cw * scale), int(ch * scale)
            rect = pygame.Rect(0, 0, w, h)
            rect.center = (sw // 2 + int(off * step), cy + ch // 2)
            self.draw_system_card(rect, tab, sysc, k == vi, abs(off))
            self.menu_hits.append((rect, ("view", k)))
        for d, x in ((-1, 30), (1, sw - 30)):  # arrows
            pts = [(x - 7 * d, cy + ch // 2 - 14), (x + 7 * d, cy + ch // 2), (x - 7 * d, cy + ch // 2 + 14)]
            pygame.draw.polygon(s, T["text"], pts)
            self.menu_hits.append((pygame.Rect(x - 20, cy + ch // 2 - 30, 40, 60), ("step", d)))

        # Game list (left) and detail (right)
        games = self.visible_games()
        top = cy + ch + 22
        foot_h = 40
        detail_w = max(300, min(440, int(sw * 0.34)))
        list_box = pygame.Rect(32, top, sw - 64 - detail_w - 16, sh - top - foot_h - 14)
        det_box = pygame.Rect(list_box.right + 16, top, detail_w, list_box.h)
        panel(s, list_box, radius=10, fill=(6, 9, 30, 215))
        info = SYSTEM_INFO.get(self.sys_filter)
        name = info[0] if info else {"library": "Tüm oyunlar", "recent": "Son oynananlar", "favorites": "Favoriler"}[self.tab]
        hd = f_small.render(f"{name.upper()}  ·  {len(games)}", True, T["muted"])
        s.blit(hd, (list_box.x + 18, list_box.y + 12))
        cursor = "_" if int(t * 2) % 2 else " "
        qtext = f"Ara: {self.query}{cursor}" if self.query else "Aramak için yaz…"
        q = f_small.render(qtext, True, T["text"] if self.query else T["dim"])
        qr = pygame.Rect(list_box.right - 14 - max(200, q.get_width() + 24), list_box.y + 7, max(200, q.get_width() + 24), 30)
        panel(s, qr, radius=6, fill=(10, 15, 51, 255), edge=(*T["accent2"], 160) if self.query else None)
        s.blit(q, (qr.x + 12, qr.y + (qr.h - q.get_height()) // 2))
        if self.pending_ips:
            m3 = f_small.render(f"Bekleyen yama: {self.pending_ips.name}", True, (255, 210, 120))
            s.blit(m3, (qr.x - m3.get_width() - 14, list_box.y + 12))
        pygame.draw.line(s, (*T["panel_edge"][:3],), (list_box.x, list_box.y + 44), (list_box.right - 1, list_box.y + 44))

        row_h, rows_top = 40, list_box.y + 50
        visible = max(3, (list_box.bottom - rows_top - 6) // row_h)
        self.list_sel = min(self.list_sel, max(0, len(games) - 1))
        if self.list_sel < self.list_scroll:
            self.list_scroll = self.list_sel
        if self.list_sel >= self.list_scroll + visible:
            self.list_scroll = self.list_sel - visible + 1
        self.list_scroll = max(0, min(self.list_scroll, max(0, len(games) - visible)))
        favs = set(self.settings["favorites"])
        for i, g in enumerate(games[self.list_scroll:self.list_scroll + visible]):
            idx = self.list_scroll + i
            rect = pygame.Rect(list_box.x + 1, rows_top + i * row_h, list_box.w - 2, row_h)
            col = SYSTEM_INFO.get(g["system"], SYSTEM_INFO["*"])[2]
            if idx == self.list_sel:
                gradient_rect(s, rect, tuple(int(c * 0.8) for c in col), (12, 16, 48), radius=0, alpha=235)
                pygame.draw.rect(s, (255, 255, 255), (rect.x, rect.y, 4, rect.h))
            elif i:
                pygame.draw.line(s, (30, 38, 80), (rect.x + 14, rect.y), (rect.right - 14, rect.y))
            badge = pygame.Rect(rect.x + 16, rect.y + 10, 50, 20)
            pygame.draw.rect(s, col, badge, border_radius=5)
            b = f_small.render(g["system"], True, (255, 255, 255))
            s.blit(b, b.get_rect(center=badge.center))
            tx = rect.x + 80
            right = rect.right - 16
            if g["path"] in favs:
                draw_star(s, (right - 8, rect.centery), 8)
                right -= 26
            st = self.stats.get(g["path"], {})
            pt = fmt_playtime(st.get("secs", 0))
            if pt:
                v = f_small.render(pt, True, (235, 240, 255) if idx == self.list_sel else T["muted"])
                s.blit(v, (right - v.get_width(), rect.centery - v.get_height() // 2))
                right -= v.get_width() + 16
            title = fit_text(f_small, g["title"], right - tx)
            s.blit(f_small.render(title, True, T["text"]), (tx, rect.centery - f_small.get_height() // 2))
            self.menu_hits.append((rect, ("game", idx)))
        if len(games) > visible:  # scroll bar
            bar_h = max(24, int((list_box.bottom - rows_top - 8) * visible / len(games)))
            bar_y = rows_top + int((list_box.bottom - rows_top - 8 - bar_h) * self.list_scroll / max(1, len(games) - visible))
            pygame.draw.rect(s, (120, 140, 220), (list_box.right - 6, bar_y, 3, bar_h), border_radius=2)
        if not games:
            if self.query:
                msg = f"'{self.query}' ile eşleşen oyun yok (ESC aramayı temizler)"
            elif self.tab == "library" and not self.library:
                msg = "Kütüphane boş: F3 > KÜTÜPHANE > Oyun klasörü ekle — ya da ROM'u sürükle bırak"
            elif self.tab == "favorites":
                msg = "Favori yok: bir oyunda F2 (kolda Y) ile ekle"
            else:
                msg = "Burada henüz oyun yok"
            m = f_small.render(fit_text(f_small, msg, list_box.w - 40), True, T["muted"])
            s.blit(m, m.get_rect(center=(list_box.centerx, (rows_top + list_box.bottom) // 2)))

        self.draw_detail(det_box, games[self.list_sel] if games else None)

        # Controller-style hint bar
        bar = pygame.Rect(0, sh - foot_h, sw, foot_h)
        pygame.draw.rect(s, (3, 4, 16), bar)
        pygame.draw.line(s, (40, 50, 100), bar.topleft, bar.topright)
        hints = [("↑↓", "Oyun"), ("←→  LB RB", "Sistem"), ("ENTER  A", "Oyna"), ("F2  Y", "Favori"),
                 ("F3  START", "Ayarlar"), ("F1", "Yardım"), ("ESC", "Çıkış")]
        parts = []
        for keys, label in hints:
            ks = f_small.render(keys, True, (10, 18, 80))
            ls = f_small.render(label, True, T["muted"])
            parts.append((ks, ls))
        total = sum(k.get_width() + 16 + 8 + l.get_width() for k, l in parts) + 22 * (len(parts) - 1)
        x = max(12, (sw - total) // 2)
        for ks, ls in parts:
            pill = pygame.Rect(x, bar.centery - 11, ks.get_width() + 16, 22)
            pygame.draw.rect(s, (255, 255, 255), pill, border_radius=11)
            s.blit(ks, ks.get_rect(center=pill.center))
            s.blit(ls, (pill.right + 8, bar.centery - ls.get_height() // 2))
            x = pill.right + 8 + ls.get_width() + 22
        if self.external:
            self.overlay("PS2 OYUNU ÇALIŞIYOR", ["PCSX2 kapanınca buraya döneceksin."])

    def draw_system_card(self, rect, tab, sysc, selected, dist):
        """One carousel card: system colours, big short name, full name, maker and game count."""
        s = self.screen
        if sysc:
            full, maker, c1, c2 = SYSTEM_INFO.get(sysc, SYSTEM_INFO["*"])
            code = sysc
            n = sum(1 for g in self.library if g["system"] == sysc)
        else:
            code, full = {"library": ("TÜMÜ", "Tüm oyunlar"), "recent": ("SON", "Son oynananlar"),
                          "favorites": ("FAV", "Favoriler")}[tab]
            c1, c2 = {"library": ((79, 116, 255), (20, 28, 110)), "recent": ((45, 143, 214), (10, 36, 80)),
                      "favorites": ((217, 154, 34), (74, 42, 6))}[tab]
            maker = "OmniPlay"
            n = {"library": len(self.library), "recent": len(self.recent), "favorites": len(self.settings["favorites"])}[tab]
        key = ("card", rect.size, code, n, selected)
        if key not in _look_cache:
            surf = pygame.Surface(rect.size, pygame.SRCALPHA)
            r = surf.get_rect()
            g = _vgradient(rect.size, [(0, c1), (1, c2)])
            mask = pygame.Surface(rect.size, pygame.SRCALPHA)
            pygame.draw.rect(mask, (255, 255, 255, 255), r, border_radius=10)
            g = g.convert_alpha()
            g.blit(mask, (0, 0), special_flags=pygame.BLEND_RGBA_MIN)
            surf.blit(g, (0, 0))
            for y in range(0, r.h, 3):  # scanlines
                pygame.draw.line(surf, (0, 0, 0, 20), (8, y), (r.w - 8, y))
            k = r.h / 132
            big = self.card_font(int(56 * k))
            code_s = big.render(code, True, (255, 255, 255))
            shadow = big.render(code, True, (0, 0, 0))
            shadow.set_alpha(80)
            surf.blit(shadow, (18 * k, r.h - 34 * k - code_s.get_height() + 4))
            surf.blit(code_s, (18 * k, r.h - 34 * k - code_s.get_height()))
            fs = self.card_font(int(15 * k), ui=True)
            surf.blit(fs.render(fit_text(fs, full.upper(), r.w - 36 * k), True, (240, 244, 255)), (18 * k, r.h - 28 * k))
            surf.blit(fs.render(maker, True, (230, 236, 255)), (18 * k, 12 * k))
            cnt = fs.render(f"{n} oyun", True, (255, 255, 255))
            cr = pygame.Rect(0, 0, cnt.get_width() + 14, cnt.get_height() + 4)
            cr.topright = (r.w - 14 * k, 10 * k)
            pygame.draw.rect(surf, (0, 0, 0, 90), cr, border_radius=5)
            surf.blit(cnt, cnt.get_rect(center=cr.center))
            if selected:
                pygame.draw.rect(surf, (255, 255, 255), r, 3, border_radius=10)
            _look_cache[key] = surf
        card = _look_cache[key]
        if selected:
            glow = _glow(rect.w // 2 + 30, c1)
            s.blit(glow, glow.get_rect(center=rect.center))
        if dist > 0.05:
            card = card.copy()
            card.set_alpha(int(255 * max(0.35, 1 - dist * 0.5)))
        s.blit(card, rect.topleft)

    def draw_detail(self, box, g):
        """Right-hand panel: a 'box art' made of the system colours and initials, then the game's details."""
        s = self.screen
        T = THEME
        panel(s, box, radius=10, fill=(6, 9, 30, 215))
        if not g:
            return
        full, _, c1, c2 = SYSTEM_INFO.get(g["system"], SYSTEM_INFO["*"])
        pad = 18
        cover = pygame.Rect(box.x + pad, box.y + pad, box.w - 2 * pad, int((box.w - 2 * pad) * 0.62))
        cover.h = min(cover.h, max(90, box.h - 250))
        key = ("cover", cover.size, g["system"], g["title"])
        if key not in _look_cache:
            surf = _vgradient(cover.size, [(0, c1), (1, c2)]).convert_alpha()
            band = int(cover.h * 0.2)
            pygame.draw.rect(surf, (0, 0, 0, 70), (0, 0, cover.w, band))
            for y in range(0, cover.h, 3):
                pygame.draw.line(surf, (0, 0, 0, 18), (0, y), (cover.w, y))
            lbl = self.card_font(max(12, int(band * 0.55))).render(g["system"], True, (255, 255, 255))
            surf.blit(lbl, lbl.get_rect(center=(cover.w // 2, band // 2)))
            mono = self.card_font(max(24, int(cover.h * 0.42))).render(initials(g["title"]), True, (255, 255, 255))
            sh_ = self.card_font(max(24, int(cover.h * 0.42))).render(initials(g["title"]), True, (0, 0, 0))
            sh_.set_alpha(80)
            c = (cover.w // 2, band + (cover.h - band) // 2)
            surf.blit(sh_, sh_.get_rect(center=(c[0], c[1] + 4)))
            surf.blit(mono, mono.get_rect(center=c))
            mask = pygame.Surface(cover.size, pygame.SRCALPHA)
            pygame.draw.rect(mask, (255, 255, 255, 255), mask.get_rect(), border_radius=8)
            surf.blit(mask, (0, 0), special_flags=pygame.BLEND_RGBA_MIN)
            pygame.draw.rect(surf, (255, 255, 255, 60), surf.get_rect(), 1, border_radius=8)
            _look_cache[key] = surf
        s.blit(_look_cache[key], cover.topleft)

        y = cover.bottom + 14
        last = max(self.stats.items(), key=lambda kv: kv[1].get("last", 0), default=(None, {}))[0]
        kicker = "KALDIĞIN YERDEN DEVAM ET" if g["path"] == last else full.upper()
        s.blit(self.f_small.render(fit_text(self.f_small, kicker, box.w - 2 * pad), True, T["accent2"]), (box.x + pad, y))
        y += 24
        tf = self.card_font(26)
        for line in wrap_text(tf, g["title"], box.w - 2 * pad)[:2]:
            s.blit(tf.render(line, True, T["text"]), (box.x + pad, y))
            y += tf.get_height() + 2
        y += 6
        st = self.stats.get(g["path"], {})
        try:
            size = Path(g["path"]).stat().st_size
            size_t = f"{size / 1024:.0f} KB" if size < 1048576 else f"{size / 1048576:.1f} MB"
        except OSError:
            size_t = "—"
        for label, value in (("Oynama", fmt_playtime(st.get("secs", 0)) or "hiç oynanmadı"),
                             ("Son", fmt_ago(st.get("last", 0))), ("Boyut", size_t)):
            if y + 26 > box.bottom - 60:
                break
            ls = self.f_small.render(label, True, T["muted"])
            vs = self.f_small.render(value, True, T["text"])
            s.blit(ls, (box.x + pad, y))
            s.blit(vs, (box.right - pad - vs.get_width(), y))
            y += 26
            pygame.draw.line(s, (30, 38, 80), (box.x + pad, y - 3), (box.right - pad, y - 3))
        btn = pygame.Rect(box.x + pad, box.bottom - pad - 44, box.w - 2 * pad - 56, 44)
        pygame.draw.rect(s, (255, 255, 255), btn, border_radius=6)
        pf = self.card_font(20)
        label = pf.render("OYNA", True, (10, 18, 80))
        tri_w = 14
        lx = btn.centerx - (label.get_width() + tri_w + 10) // 2
        pygame.draw.polygon(s, (10, 18, 80), [(lx, btn.centery - 9), (lx + tri_w, btn.centery), (lx, btn.centery + 9)])
        s.blit(label, (lx + tri_w + 10, btn.centery - label.get_height() // 2))
        self.menu_hits.append((btn, ("play", None)))
        fav = pygame.Rect(btn.right + 12, btn.y, 44, 44)
        is_fav = g["path"] in self.settings["favorites"]
        pygame.draw.rect(s, (255, 212, 90) if is_fav else (90, 110, 190), fav, 2, border_radius=6)
        draw_star(s, fav.center, 11, (255, 212, 90) if is_fav else (140, 155, 210))
        self.menu_hits.append((fav, ("fav", None)))

    def card_font(self, size: int, ui: bool = False) -> pygame.font.Font:
        """Cached brand font at any size (Russo One for display text, Chakra Petch SemiBold for labels)."""
        key = ("font", size, ui)
        if key not in self._fonts:
            self._fonts[key] = brand_font("ChakraPetch-SemiBold.ttf" if ui else "RussoOne-Regular.ttf", size)
        return self._fonts[key]

    def handle_menu_click(self, e) -> None:
        """Mouse on the main menu: cards pick a system, a click selects a game and a second click starts it."""
        if e.button in (4, 5):
            self.move_list(-3 if e.button == 4 else 3)
            return
        if e.button != 1:
            return
        games = self.visible_games()
        for rect, (kind, val) in reversed(self.menu_hits):
            if not rect.collidepoint(e.pos):
                continue
            if kind == "view":
                self.set_view(val)
            elif kind == "step":
                self.switch_tab(val)
            elif kind == "game":
                if val == self.list_sel and games:
                    self.open_file(Path(games[val]["path"]))
                else:
                    self.list_sel = val
            elif kind == "play" and games:
                self.open_file(Path(games[min(self.list_sel, len(games) - 1)]["path"]))
            elif kind == "fav" and games:
                self.toggle_favorite(games[min(self.list_sel, len(games) - 1)]["path"])
            return

    def draw_toasts(self):
        now = time.time()
        while self.toasts and self.toasts[0][1] < now:
            self.toasts.popleft()
        # While settings are open the top of the screen is taken, so stack toasts at the bottom.
        bottom = self.core is None or any(x is not None for x in (self.settings_screen, self.controller_screen,
                                                                  self.cheat_screen, self.cores_screen))
        step = self.f_small.get_height() + 12
        lift = 80 if self.controller_screen is not None else 44 if self.core is None else 12  # above buttons / footer
        y = self.screen.get_height() - lift - step * len(self.toasts) if bottom else 12
        for text, _ in self.toasts:
            r = self.f_small.render(text, True, (255, 225, 130))
            bg = pygame.Surface((r.get_width() + 16, r.get_height() + 8), pygame.SRCALPHA)
            bg.fill((0, 0, 0, 170))
            self.screen.blit(bg, (10, y))
            self.screen.blit(r, (18, y + 4))
            y += step

    def draw_help(self):
        k = self.settings["keys"]
        name = lambda bid: pygame.key.name(k[str(bid)]).upper() if str(bid) in k else "—"
        self.overlay("KONTROLLER", [
            f"D-pad: {name(UP)}/{name(DOWN)}/{name(LEFT)}/{name(RIGHT)} · A: {name(A)} · B: {name(B)} · X: {name(X)} · Y: {name(Y)}",
            f"L/R: {name(L)}/{name(R)} · L2/R2: {name(L2)}/{name(R2)} · Start: {name(START)} · Select: {name(SELECT)}",
            "Tuşları değiştirmek için F3 > KONTROLCÜ · 2. kol takılınca 2. oyuncu olur",
            "TAB basılı: hızlı ileri · P / ESC: duraklat",
            "F2: hızlı kayıt · F4: hızlı yükle · F6: hileler · F11: tam ekran",
            "Aynı isimli .ips yaması ROM'un yanındaysa otomatik uygulanır",
        ])

    # ---- main loop ----
    def run(self, shot=None, shot_frames=120):
        running, frames = True, 0
        while running:
            for e in pygame.event.get():
                if not self.handle_event(e):
                    running = False
            if self.quit_requested:
                running = False
            self.update_pad()
            self.process_downloads()
            fps = 60.0
            if self.core and not self.paused:
                fast = pygame.K_TAB in self.keys_down
                try:
                    for _ in range(int(self.settings["ff_speed"]) if fast else 1):
                        self.core.run()
                        if self.core.shutdown:
                            break
                except Exception:
                    log_error("core.run")
                    self.toast("Oyun beklenmedik bir hata verdi ve kapatıldı (ayrıntı: error.log)", 7)
                    self.close_game()
                    continue
                chunk, self.core.audio = bytes(self.core.audio), bytearray()
                if self.audio and not fast:
                    self.audio.push(chunk)
                if self.audio:
                    self.audio.pump()
                fps = self.core.timing[0] or 60.0
                # Nudge the frame rate so the audio buffer neither starves nor overflows.
                if self.audio and self.audio.dev and not fast:
                    ratio = self.audio.fill_ratio()
                    if ratio < 0.5:
                        fps *= 1.03
                    elif ratio > 1.5:
                        fps *= 0.97
                self.sram_timer += 1 / fps
                if self.sram_timer > float(self.settings["autosave_sec"]):
                    self.sram_timer = 0
                    self.flush_sram()
                if self.core.shutdown:
                    self.close_game()
            if self.core:
                self.draw_game()
            else:
                self.draw_menu(time.time() % 10000)
            fonts = (self.f_big, self.f_mid, self.f_small)
            if self.cores_screen:
                self.cores_screen.draw(self.screen, fonts)
            elif self.cheat_screen:
                self.cheat_screen.draw(self.screen, fonts)
            elif self.controller_screen:
                self.controller_screen.draw(self.screen, fonts)
            elif self.settings_screen:
                self.settings_screen.draw(self.screen, fonts)
            elif self.help:
                self.draw_help()
            if self.welcome:
                self.overlay("OMNIPLAY'E HOŞ GELDİN", [
                    "Bir oyun dosyasını pencereye sürükle bırak, oyun açılır.",
                    "Kütüphane için: F3 > KÜTÜPHANE > Oyun klasörü ekle",
                    "Bir sistemi ilk açtığında gereken çekirdek internetten otomatik iner.",
                    "PS1 ve PS2 için kendi konsolundan aldığın BIOS dosyası gerekir (system klasörü).",
                    "OmniPlay oyun içermez: yalnızca sahip olduğun oyunların yedekleriyle kullan.",
                    "F1 yardım · F3 ayarlar · Kol bağlıysa Start ayarlar",
                    "",
                    "Devam etmek için bir tuşa bas",
                ])
            elif self.about:
                self.overlay(f"OMNIPLAY {APP_VERSION}", [
                    "Ücretsiz ve açık kaynak · Lisans: GPLv3",
                    f"Kaynak kod ve sürümler: github.com/{UPDATE_REPO}",
                    "Emülatör çekirdekleri libretro projesinden kendi lisanslarıyla indirilir:",
                    "FCEUmm, Snes9x, Beetle PSX, LRPS2, Genesis Plus GX, Gambatte, mGBA, Beetle PCE Fast",
                    "OmniPlay oyun, BIOS ya da çekirdek içermez ve bunlara bağlantı vermez.",
                    "Nintendo, Sony, Sega, NEC ya da libretro/RetroArch ile bağlantılı değildir.",
                    "",
                    "Kapatmak için bir tuşa bas",
                ])
            self.draw_toasts()
            pygame.display.flip()
            self.clock.tick(fps)
            frames += 1
            if shot and frames == shot_frames // 2 and "--shot-settings" in sys.argv:
                self.open_settings()
            if shot and frames == shot_frames // 2 and "--shot-cheats" in sys.argv:
                self.open_cheats()
            if shot and frames == shot_frames // 2 and "--shot-controller" in sys.argv:
                self.open_controller()
            if shot and frames >= shot_frames:
                pygame.image.save(self.screen, shot)
                running = False
        self.close_game()
        pygame.quit()


def main():
    argv = [a for a in sys.argv if a not in ("--shot-settings", "--shot-controller", "--shot-cheats", "--shot-welcome")]
    shot, frames = None, 120
    if "--shot" in argv:
        i = argv.index("--shot")
        shot = argv[i + 1]
        argv = argv[:i] + argv[i + 2:]
    if "--frames" in argv:
        j = argv.index("--frames")
        frames = int(argv[j + 1])
        argv = argv[:j] + argv[j + 2:]
    if shot and "--shot-welcome" not in sys.argv:
        DEFAULT_SETTINGS["welcome_seen"] = True
    try:
        App(argv).run(shot, frames)
    except Exception:
        log_error("fatal")
        try:
            C.windll.user32.MessageBoxW(None, f"OmniPlay beklenmedik bir hatayla kapandı.\n\nAyrıntılar: {ERROR_LOG}",
                                        "OmniPlay", 0x10)
        except Exception:
            pass


if __name__ == "__main__":
    main()
