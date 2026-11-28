"""Build and run the host simulator of the door panel.

Compiles LVGL v9.5.0 (same version as the PSOC Edge LVGL code example) plus our
room_core + door_ui with zig cc, runs the demo flow and writes PNG screenshots
to docs/screens/.

    pip install ziglang pillow
    python firmware/sim/build_sim.py
"""
import concurrent.futures as cf
import os
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
BUILD = ROOT / "build" / "sim"
LVGL = ROOT / "build" / "lvgl"
SHOTS = ROOT / "docs" / "screens"
CC = [sys.executable, "-m", "ziglang", "cc"]
CFLAGS = ["-std=gnu99", "-O1", "-DLV_CONF_INCLUDE_SIMPLE",
          f"-I{ROOT / 'firmware' / 'sim'}", f"-I{LVGL}",
          f"-I{ROOT / 'firmware' / 'core'}", f"-I{ROOT / 'firmware' / 'app'}"]


def sh(cmd):
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode:
        print(" ".join(map(str, cmd)))
        print(r.stdout, r.stderr)
        raise SystemExit(r.returncode)
    return r


def compile_one(src: Path, warn: bool):
    obj = BUILD / "obj" / (str(src.relative_to(ROOT)).replace(os.sep, "_").replace("/", "_") + ".o")
    if obj.exists() and obj.stat().st_mtime > src.stat().st_mtime and not warn:
        return obj
    flags = CFLAGS + (["-Wall", "-Wextra", "-Werror"] if warn else ["-w"])
    sh(CC + flags + ["-c", str(src), "-o", str(obj)])
    return obj


def main():
    if not LVGL.exists():
        sh(["git", "clone", "-q", "--depth", "1", "--branch", "v9.5.0",
            "https://github.com/lvgl/lvgl.git", str(LVGL)])
    (BUILD / "obj").mkdir(parents=True, exist_ok=True)
    lv_srcs = sorted((LVGL / "src").rglob("*.c"))
    ours = [ROOT / "firmware/core/room_core.c", ROOT / "firmware/app/door_ui.c",
            ROOT / "firmware/sim/sim_main.c"]
    with cf.ThreadPoolExecutor(os.cpu_count() or 4) as ex:
        objs = list(ex.map(lambda s: compile_one(s, False), lv_srcs))
        objs += list(ex.map(lambda s: compile_one(s, True), ours))
    exe = BUILD / "door_sim.exe"
    rsp = BUILD / "link.rsp"
    rsp.write_text(" ".join('"' + str(o).replace("\\", "/") + '"' for o in objs))
    sh(CC + [f"@{rsp}", "-o", str(exe)])
    bmp_dir = BUILD / "shots"
    bmp_dir.mkdir(exist_ok=True)
    r = sh([str(exe), str(bmp_dir)])
    print(r.stdout)
    from PIL import Image
    SHOTS.mkdir(parents=True, exist_ok=True)
    for bmp in sorted(bmp_dir.glob("*.bmp")):
        Image.open(bmp).save(SHOTS / (bmp.stem + ".png"))
    print(f"screenshots -> {SHOTS}")


if __name__ == "__main__":
    main()
