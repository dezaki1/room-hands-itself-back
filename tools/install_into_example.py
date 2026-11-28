"""Install the door-panel firmware into a PSOC Edge "gfx-lvgl-demo" application.

Run on the Live Lab PC after creating the LVGL demo app in ModusToolbox
(Project Creator -> KIT_PSE84_EVAL_EPC2 -> "Graphics LVGL Demo"):

    python install_into_example.py <path-to-app>  [--no-pot] [--mic]

<path-to-app> is the folder that holds proj_cm33_s, proj_cm33_ns, proj_cm55.
The script is idempotent: running it twice changes nothing the second time.
What it does:
  1. copies core/, app/, board/ (*.c, *.h) into proj_cm55/source/door/
  2. patches proj_cm55/source/main.c: door_app_start() replaces lv_demo_music(),
     door_app_poll() runs in the LVGL loop
  3. enables Montserrat 28 and 48 in proj_cm55/include/lv_conf.h
"""
import argparse
import re
import shutil
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
# Works both from the git repo (tools/ next to firmware/) and from the upload
# bundle (this script next to core/ app/ board/).
SRC_CANDIDATES = [HERE / "firmware", HERE.parent / "firmware", HERE]


def read(p: Path) -> str:
    with open(p, encoding="utf-8", newline="") as f:
        return f.read()


def write(p: Path, text: str):
    with open(p, "w", encoding="utf-8", newline="") as f:
        f.write(text)


def find_src():
    for c in SRC_CANDIDATES:
        if (c / "core" / "room_core.c").exists():
            return c
    sys.exit("cannot find core/room_core.c next to this script")


def copy_sources(src: Path, cm55: Path, no_pot: bool, mic: bool):
    dst = cm55 / "source" / "door"
    dst.mkdir(parents=True, exist_ok=True)
    n = 0
    for sub in ("core", "app", "board"):
        for f in sorted((src / sub).glob("*.[ch]")):
            shutil.copy2(f, dst / f.name)
            n += 1
    hdr = dst / "door_app.h"
    text = read(hdr)
    if no_pot:
        text = text.replace("#define DOOR_USE_POT 1", "#define DOOR_USE_POT 0")
    if mic:
        text = text.replace("#define DOOR_USE_MIC 0", "#define DOOR_USE_MIC 1")
    write(hdr, text)
    print(f"[1/3] copied {n} files -> {dst}")


def patch_main(cm55: Path):
    main = cm55 / "source" / "main.c"
    text = read(main)
    if "door_app_poll" in text:
        print("[2/3] main.c already patched")
        return
    orig = text
    text = text.replace('#include "lvgl.h"', '#include "lvgl.h"\n#include "door_app.h"  /* DOOR */', 1)
    text, n1 = re.subn(r"\blv_demo_music\(\);", "door_app_start();  /* DOOR: was lv_demo_music() */", text, count=1)
    nl = "\r\n" if "\r\n" in text else "\n"
    loop = re.compile(r"(\r?\n([ \t]*)time_till_next = lv_timer_handler\(\);\r?\n)([ \t]*vTaskDelay\(pdMS_TO_TICKS\(time_till_next\)\);)")
    text, n2 = loop.subn(
        lambda m: (f"\n{m.group(2)}uint32_t door_wait = door_app_poll();  /* DOOR */"
                   f"{m.group(1)}"
                   f"{m.group(2)}if (time_till_next > door_wait) {{ time_till_next = door_wait; }}  /* DOOR */\n"
                   f"{m.group(3)}"), text, count=1)
    if n1 != 1 or n2 != 1 or '#include "door_app.h"' not in text:
        sys.exit(f"main.c patch failed (demo call: {n1}, loop: {n2}). Patch by hand, see firmware/README.md")
    shutil.copy2(main, main.with_suffix(".c.orig"))
    write(main, text)
    assert text != orig
    print("[2/3] patched main.c (backup: main.c.orig)")


def patch_lv_conf(cm55: Path):
    conf = cm55 / "include" / "lv_conf.h"
    text = read(conf)
    new = text
    for size in (28, 48):
        new = re.sub(rf"(#define\s+LV_FONT_MONTSERRAT_{size}\s+)0\b", r"\g<1>1", new)
    if new != text:
        shutil.copy2(conf, conf.with_suffix(".h.orig"))
        write(conf, new)
        print("[3/3] enabled Montserrat 28 + 48 in lv_conf.h")
    else:
        print("[3/3] lv_conf.h fonts already enabled")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("app", type=Path)
    ap.add_argument("--no-pot", action="store_true", help="do not use the potentiometer")
    ap.add_argument("--mic", action="store_true", help="use the real PDM microphone (M2)")
    a = ap.parse_args()
    cm55 = a.app / "proj_cm55"
    if not (cm55 / "source" / "main.c").exists():
        sys.exit(f"{cm55}/source/main.c not found - pass the app folder that holds proj_cm55")
    src = find_src()
    copy_sources(src, cm55, a.no_pot, a.mic)
    patch_main(cm55)
    patch_lv_conf(cm55)
    print("done. Build: make build -j TARGET=KIT_PSE84_EVAL_EPC2 CONFIG=Debug ; then make program")


if __name__ == "__main__":
    main()
