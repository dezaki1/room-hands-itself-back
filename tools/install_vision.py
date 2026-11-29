"""Build B: install the room logic into Infineon's "ML AI Hub deploy vision" app.

That app runs a person-segmentation model on the Ethos-U55 NPU on frames from
the USB camera (in the Live Lab: our webcam, shown on the vision display that
the kit's camera films). This script adds our room_core next to it:

    python install_vision.py <path-to-aihub-deploy-vision-app>

What it changes (idempotent, backups as *.orig):
  1. copies core/ and board/ sources into proj_cm55/source/door/ with
     DOOR_NO_UI=1, DOOR_USE_VISION=1, DOOR_USE_POT=0, DOOR_USE_MIC=0
  2. lcd_task.c: draw_rectangle() counts each detected person,
     draw() hands each camera frame to door_vision_frame(),
     display_model_name() draws the panel's status line instead of the model name
  3. main.c: starts door_app_task (buttons, LEDs, console, room logic)
Build: make build -j8 TARGET=KIT_PSE84_EVAL_EPC2 CONFIG=Debug ; make program
"""
import argparse
import shutil
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
SRC_CANDIDATES = [HERE / "firmware", HERE.parent / "firmware", HERE]


def read(p):
    with open(p, encoding="utf-8", newline="") as f:
        return f.read()


def write(p, t):
    with open(p, "w", encoding="utf-8", newline="") as f:
        f.write(t)


def find_src():
    for c in SRC_CANDIDATES:
        if (c / "core" / "room_core.c").exists():
            return c
    sys.exit("cannot find core/room_core.c next to this script")


def patch(path: Path, edits, marker):
    text = read(path)
    if marker in text:
        print(f"  {path.name}: already patched")
        return
    orig = text
    for old, new in edits:
        if old not in text:
            sys.exit(f"{path.name}: cannot find\n---\n{old}\n---\nPatch by hand (see docs/onboard-ai.md)")
        text = text.replace(old, new, 1)
    shutil.copy2(path, path.with_suffix(path.suffix + ".orig"))
    write(path, text)
    assert text != orig
    print(f"  {path.name}: patched")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("app", type=Path)
    a = ap.parse_args()
    cm55 = a.app / "proj_cm55" / "source"
    if not (cm55 / "lcd_task.c").exists():
        sys.exit(f"{cm55}/lcd_task.c not found - pass the aihub-deploy-vision app folder")
    src = find_src()

    dst = cm55 / "door"
    dst.mkdir(exist_ok=True)
    n = 0
    for sub in ("core", "board"):
        for f in sorted((src / sub).glob("*.[ch]")):
            shutil.copy2(f, dst / f.name)
            n += 1
    hdr = dst / "door_app.h"
    t = read(hdr)
    for k, v in (("DOOR_USE_POT", 0), ("DOOR_USE_MIC", 0), ("DOOR_USE_VISION", 1), ("DOOR_NO_UI", 1)):
        t = t.replace(f"#define {k} 0", f"#define {k} {v}").replace(f"#define {k} 1", f"#define {k} {v}")
    write(hdr, t)
    print(f"[1/3] copied {n} files -> {dst}")

    nl = "\r\n" if "\r\n" in read(cm55 / "lcd_task.c") else "\n"
    patch(cm55 / "lcd_task.c", [
        ('#include "lcd_task.h"', '#include "lcd_task.h"' + nl + '#include "door_vision.h"  /* DOOR */'),
        ("void draw_rectangle( uint32_t color, int16_t min_x, int16_t min_y, int16_t max_x, int16_t max_y )" + nl + "{",
         "void draw_rectangle( uint32_t color, int16_t min_x, int16_t min_y, int16_t max_x, int16_t max_y )" + nl + "{"
         + nl + "    door_vision_box();  /* DOOR: one call per detected person */"),
        ("    vg_lite_finish();" + nl + nl + "    if (!point3mp_camera_enabled) {",
         "    vg_lite_finish();" + nl
         + "    door_vision_frame((const uint8_t *)usb_yuv_frames[work_buffer].memory, CAMERA_WIDTH, CAMERA_HEIGHT);  /* DOOR */"
         + nl + nl + "    if (!point3mp_camera_enabled) {"),
        ('    ifx_print_to_buffer( 10 , 438, "%s",NN_MODEL_NAME);',
         "    door_vision_overlay();  /* DOOR: was the model name */"),
    ], "door_vision_box")
    print("[2/3] lcd_task.c hooks")

    patch(cm55 / "main.c", [
        ('#include "lcd_task.h"', '#include "lcd_task.h"' + nl + '#include "door_app.h"  /* DOOR */'),
        ("    /* Start the RTOS Scheduler */",
         "    xTaskCreate(door_app_task, \"door\", 2048, NULL, 2, NULL);  /* DOOR: room logic */" + nl + nl
         + "    /* Start the RTOS Scheduler */"),
    ], "door_app_task")
    print("[3/3] main.c task")
    print("done. Build: make build -j8 TARGET=KIT_PSE84_EVAL_EPC2 CONFIG=Debug ; then make program")


if __name__ == "__main__":
    main()
