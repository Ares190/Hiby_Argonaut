#!/usr/bin/env python3
"""Compile LVGL shell, section grids, dialogs, splash and Sport with test-only backends."""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import hashlib
import os
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
PLAYER = ROOT / "sonix-player"
CHECK = PLAYER / "preview/zero-check"
BUILD = PLAYER / "build_preview/zero-check"
SHOTS = BUILD / "screenshots"
SHOTS.mkdir(parents=True, exist_ok=True)
FLAGS = ["cc", "-c", "-O0", "-w", "-std=gnu11", "-DGB_CORE=1",
         f'-DLV_CONF_PATH="{CHECK / "lv_conf.h"}"',
         f"-I{CHECK}", f"-I{PLAYER}", f"-I{PLAYER / 'lvgl'}"]
SOURCES = sorted((PLAYER / "lvgl/src").rglob("*.c"))
LVGL_SOURCE_COUNT = len(SOURCES)
SOURCES += [PLAYER / p for p in [
    "src/gui/zero/widgets.c", "src/gui/zero/home_menu.c", "src/gui/zero/home_settings.c", "src/gui/zero/dotfont.c", "src/gui/zero/weather.c", "src/gui/zero/weather_data.c", "src/system/core/json.c", "src/system/library/lyrics.c", "src/gui/zero/design.c", "src/gui/zero/sport.c", "src/gui/zero/flow.c", "src/gui/zero/tape.c", "src/gui/zero/splash.c",
    "src/gui/library/music.c", "src/gui/shell/gridpage.c", "src/gui/shell/theme.c",
    "src/gui/shell/settingsrow.c", "src/gui/shell/icons.c", "src/gui/shell/tabbar.c", "src/gui/shell/confirm.c", "src/gui/shell/popover.c",
    "src/gui/wireless/wireless.c", "src/gui/shell/morepage.c", "src/gui/streaming/streaming.c",
    "src/gui/settings/appearance.c",
    "preview/zero-check/check.c",
]]

def compile_source(source):
    obj = BUILD / (hashlib.sha256(str(source).encode()).hexdigest()[:20] + ".o")
    # Recompile application/test objects because their headers are edited often.
    is_lvgl = (PLAYER / "lvgl") in source.parents
    if not (is_lvgl and obj.exists() and obj.stat().st_mtime > max(
            source.stat().st_mtime, (CHECK / "lv_conf.h").stat().st_mtime)):
        subprocess.run(FLAGS + [str(source), "-o", str(obj)], check=True)
    return str(obj)

try:
    if not (PLAYER / "lvgl/src").is_dir():
        raise RuntimeError("LVGL checkout is missing. Run the existing dependency setup first.")
    model_check = BUILD / "home-menu-check"
    subprocess.run(["cc", "-std=gnu11", f"-I{PLAYER}", str(CHECK / "home-menu.c"),
                    str(PLAYER / "src/gui/zero/home_menu.c"), "-o", str(model_check)], check=True)
    subprocess.run([str(model_check)], check=True)
    with ThreadPoolExecutor(max_workers=8) as pool:
        objects = list(pool.map(compile_source, SOURCES))
    language_binary = BUILD / "lang-home-check"
    language_objects = [compile_source(PLAYER / "src/system/core/lang.c"),
                        compile_source(CHECK / "lang-home.c"), *objects[:LVGL_SOURCE_COUNT]]
    subprocess.run(["cc", "-Wl,-dead_strip", *language_objects, "-o", str(language_binary)], check=True)
    subprocess.run([str(language_binary), str(ROOT / "sonix-packer/assets/R1/usr/resource/sonix/language"), str(CHECK / "zero-translation-keys.txt")], check=True)
    binary = BUILD / "check"
    subprocess.run(["cc", "-Wl,-dead_strip", *objects, "-o", str(binary)], check=True)
    env = dict(os.environ, SONIX_ZERO_SCREENSHOT_DIR=str(SHOTS))
    for height in (800, 720):
        subprocess.run([str(binary), str(height)], cwd=PLAYER, env=env, check=True)
    print(f"LVGL screenshots: {SHOTS}")
except (OSError, RuntimeError, subprocess.CalledProcessError) as error:
    print(f"UI check failed: {error.returncode}" if isinstance(error, subprocess.CalledProcessError) else str(error), file=sys.stderr)
    sys.exit(1)
