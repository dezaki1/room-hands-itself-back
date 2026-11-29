# Live Lab slot runbook (M1: door panel on the board)

Goal of the slot: our firmware runs on the board, then we record one full demo run.
Bring: `dist/door-panel-upload.zip` (from `python tools/make_bundle.py`), this page, and a screen recorder (OBS or Win+Alt+R) running on **your laptop**.

## Before the slot (laptop)
- [ ] `python tools/make_bundle.py` → `dist/door-panel-upload.zip`
- [ ] Screen recorder ready, browser mic allowed for the Live Lab page.

## Minute by minute

| Min | Do | Check / capture |
|---|---|---|
| 0 | Connect, wait for **Ready**, switch to **Developer Workspace**. Set **Boot switch = ON** (the workspace sets it OFF when it opens). | Screenshot of the controls |
| 2 | On the lab PC, open a terminal (VS Code → Terminal, or `modus-shell`). Run `python --version`, `dir C:\Users\DELL\ModusToolbox`, `git ls-remote https://github.com/Infineon/mtb-example-psoc-edge-gfx-lvgl-demo HEAD` | **Write down the ModusToolbox `tools_3.x` version** and whether GitHub is reachable |
| 4 | Live Lab **File Upload** → `door-panel-upload.zip`. It lands in `C:\Users\DELL\AppData\Local\Programs\Imagimob Studio\USER_UPLOADED_FILE\`. Unzip it to `C:\Users\DELL\door-panel` | `install_into_example.py` is there |
| 6 | Create the app: Eclipse/VS Code → **New Application** → BSP **KIT_PSE84_EVAL_EPC2** → **Graphics LVGL Demo** (v2.7.0 needs tools 3.8+; with 3.6/3.7, pick the newest older release the dialog offers). If the workspace already has a `PSOC_Edge_Graphics_LVGL_Demo`, copy that instead. | App folder holds `proj_cm33_s`, `proj_cm33_ns`, `proj_cm55` |
| 12 | `python C:\Users\DELL\door-panel\install_into_example.py <app folder> --mic` (real PDM microphone). If the build then fails inside `door_mic.c`, run the same command **without** `--mic` and rebuild: that's M1 with the simulated level. | Prints `[1/3] [2/3] [3/3] done` |
| 13 | Build: in the app folder `make build -j8 TARGET=KIT_PSE84_EVAL_EPC2 CONFIG=Debug` (or Eclipse **Build Application**). | Note build time. On errors, copy the first error into chat |
| 20 | Program: `make program TARGET=KIT_PSE84_EVAL_EPC2 CONFIG=Debug` (or Eclipse launch **Program Application**). | |
| 22 | Tera Term → Serial **COM4**, 115200 8N1. Press **RESET** if nothing prints. Tera Term → File → **Log** to save the serial log. | LEDs sweep red → green → blue, then `{"ev":"selftest"...}`, help text and `{"ev":"boot"...}`. Camera 2 shows the green "Free until 14:00" panel, then red "Booked" with a 4-digit check-in code |
| 24 | Smoke test: press Live Lab **BTN1**, then **BTN2**; type `s`; when the picker is up, move the **potentiometer**. | `{"ev":"button"...}` lines; LEDs on Camera 1; the picker selection follows the dial |
| 25 | **Mic calibration** (`--mic` build): the help text says `mic: REAL PDM microphone`. Type `l` to stream levels. Stay silent for 5 s (note the `level` and `floor`, expect ~20–35), then talk or play speech into your **browser mic** for 5 s (it plays from the lab speaker next to the board). Expect the level to jump by 15 or more and `"voice":1`. Type `l` again to stop. If the jump is smaller, set `/margin 8` (or `/margin 6`). If it's 0 all the time, use `v`/`q` and say the mic is simulated. | Write down the silent and speech levels |
| 26 | **Booking server (M3)**: in Tera Term, File → Disconnect (only one program can own COM4). In a terminal: `cd C:\Users\DELL\door-panel\server` then `python booking_server.py --serial COM4`. Open `http://localhost:8000` in the lab PC's browser and put it next to the Camera 2 tile. If the page stays "no data", press RESET once. | The page shows "serial COM4 - board alive", Z.1.09 follows the panel, and a log is written to `server\logs\board-*.log` (keep it, it's our serial log) |
| 27 | Type `r` (restart) **from the page** ("restart demo"), start the recorder, and run `docs/demo-script.md` once end to end (~4 min). The booker answers on the page's phone: "Still coming", or types the 4-digit code from Camera 2 and presses "I'm here". A wrong code is rejected by the board. | Full recording + serial log |
| 50 | Stop. Save the Tera Term log. Download the power graphs (CSV) if you want them for the pitch. | |

## Build B: on-board AI (only once build A is recorded, ~15 min)

| Do | Check |
|---|---|
| New Application → KIT_PSE84_EVAL_EPC2 → **Machine Learning AI Hub Deploy Vision** (Boot switch ON) | App folder created |
| `python C:\Users\DELL\door-panel\install_vision.py <vision app folder>` | `[1/3] [2/3] [3/3] done` |
| `make build -j8 TARGET=KIT_PSE84_EVAL_EPC2 CONFIG=Debug`, then `make program` | |
| Turn on your **webcam** in the Live Lab page | The kit's camera films the vision display. Camera 2 shows the camera view with person boxes and our status line at the bottom |
| Step into the webcam view | Tera Term shows `{"ev":"vision","persons":1,...}`. A booked room checks in by itself |
| Type `r`, stay out of view: booked → "nobody here" → "Free at …" | Released without any sound |
| Restart, sit still in view, silent | **No release**: the NPU sees you. This is the AI shot for the video |
| Put an object (bag, bottle) in view, book with BTN1, end early with BTN2, step out | `{"ev":"item_left",...}` and "Item left behind" in the status line. Take the object away and `item_collected` follows |
| If persons stays 0 while you're in view | The middleware doesn't draw through `draw_rectangle()`. Record what the screen shows (boxes on Camera 2) and say the hook needs one more step |

## If something goes wrong
- **`booking_server.py --serial COM4` fails** (no pyserial and the plain COM open doesn't work): try `pip install pyserial`. If that's blocked, keep Tera Term for the demo and type `h` / `b` there for the booker. Afterwards, on the laptop: `python server/booking_server.py --replay <log>` to show the floor and phone, labelled REPLAY. Save the Tera Term log with timestamps off; replay also accepts plain lines.
- **Panel stays black / coloured screens**: switch to Carousel and back, press RESET, or unplug and plug in the lab (Live Lab known issue).
- **Serial stops after `pot: init SAR ADC...`** (the CM55 can't reach the ADC): rerun the installer with `--no-pot` and rebuild. The picker still works with BTN2 ("Next option") and `/pot N`.
- **Build error in `door/`**: copy the first error into chat. Every board-specific call is in `door_app.c`.
- **Live Lab buttons don't reach the board**: type `1` / `2` in Tera Term (same input path as the buttons, but say so in the recording).
- **No build at all** (tools too old for any LVGL release): flash the stock example to prove the board path, and record the full flow in the host simulator (`python firmware/sim/build_sim.py`). Label it clearly as a simulation.
