"""Render the demo video from the real firmware logic + UI (laptop simulation).

    python firmware/sim/build_sim.py     # once: compiles LVGL objects
    python firmware/sim/build_video.py   # -> docs/demo-simulation.mp4
"""

import shutil
import subprocess
import sys
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parents[2]
BUILD = ROOT / "build" / "sim"
OBJ = BUILD / "obj"
FRAMES = BUILD / "video_frames"
OUT_DIR = BUILD / "video_out"
MP4 = ROOT / "docs" / "demo-simulation.mp4"
CC = [sys.executable, "-m", "ziglang", "cc"]
CFLAGS = ["-std=gnu99", "-O1", "-w", "-DLV_CONF_INCLUDE_SIMPLE",
          f"-I{ROOT / 'firmware/sim'}", f"-I{ROOT / 'build/lvgl'}",
          f"-I{ROOT / 'firmware/core'}", f"-I{ROOT / 'firmware/app'}"]
FPS = 5
HOLD = 10          # extra frames when the caption changes (2 s to read it)


def font(size, bold=False):
    for name in (("segoeuib.ttf" if bold else "segoeui.ttf"), "arial.ttf"):
        try:
            return ImageFont.truetype(name, size)
        except OSError:
            pass
    return ImageFont.load_default()


def main():
    vobj = OBJ / "video_main.o"
    subprocess.run(CC + CFLAGS + ["-c", str(ROOT / "firmware/sim/video_main.c"), "-o", str(vobj)], check=True)
    objs = [o for o in OBJ.glob("*.o") if "sim_main" not in o.name and o.name != "video_main.o"] + [vobj]
    rsp = BUILD / "video_link.rsp"
    rsp.write_text(" ".join('"' + str(o).replace("\\", "/") + '"' for o in objs))
    exe = BUILD / "door_video.exe"
    subprocess.run(CC + [f"@{rsp}", "-o", str(exe)], check=True)

    shutil.rmtree(FRAMES, ignore_errors=True)
    shutil.rmtree(OUT_DIR, ignore_errors=True)
    FRAMES.mkdir(parents=True)
    OUT_DIR.mkdir(parents=True)
    subprocess.run([str(exe), str(FRAMES)], check=True)

    f_title, f_cap, f_small = font(26, True), font(30), font(18)
    lines = (FRAMES / "frames.csv").read_text(encoding="utf-8").splitlines()
    rows = [ln.split(",", 4) for ln in lines if ln]
    out_no = 0
    for i, (idx, r, g, b, cap) in enumerate(rows):
        canvas = Image.new("RGB", (1280, 720), (20, 20, 22))
        d = ImageDraw.Draw(canvas)
        d.text((40, 24), "The room that hands itself back  -  door panel of Z.1.09", font=f_title, fill=(237, 237, 237))
        d.text((40, 62), "Laptop simulation of the board firmware (same room_core.c + door_ui.c, LVGL 9.5). "
                         "Camera, motion and booker inputs scripted.", font=f_small, fill=(150, 150, 156))
        panel = Image.open(FRAMES / f"f{int(idx):05d}.bmp")
        canvas.paste(panel, (240, 100))
        d.rectangle([236, 96, 1043, 583], outline=(60, 60, 64), width=4)
        # corridor LEDs, as on the board
        for k, (on, col) in enumerate(((r, (230, 60, 55)), (g, (60, 200, 110)), (b, (70, 130, 240)))):
            x = 1080 + k * 40
            d.ellipse([x, 330, x + 26, 356], fill=col if on == "1" else (55, 55, 58))
        d.text((1072, 366), "corridor LEDs", font=f_small, fill=(150, 150, 156))
        d.text((40, 620), cap, font=f_cap, fill=(242, 182, 50))
        n = HOLD if (i == 0 or cap != rows[i - 1][4]) else 1
        for _ in range(n):
            canvas.save(OUT_DIR / f"o{out_no:05d}.png")
            out_no += 1

    ffmpeg = shutil.which("ffmpeg") or "ffmpeg"
    subprocess.run([ffmpeg, "-y", "-loglevel", "error", "-framerate", str(FPS), "-i", str(OUT_DIR / "o%05d.png"),
                    "-c:v", "libx264", "-pix_fmt", "yuv420p", "-r", "30", str(MP4)], check=True)
    print(f"{out_no} frames -> {MP4} ({out_no / FPS:.0f} s)")


if __name__ == "__main__":
    main()
