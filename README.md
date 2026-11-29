# The room that hands itself back

**AAU Campus Compile, Infineon Challenge 01: Smart Campus Room Assistant** on the Infineon PSOC™ Edge E84 Evaluation Kit (KIT_PSE84_EVAL), run remotely in the Infineon Live Lab.

Lena, a 2nd-semester student in exam week, needs a room for her study group at 14:00. Every room on the floor says "booked", but several are empty: people book "just in case" and never show up (ghost bookings).
The door panel of room Z.1.09 doesn't just show a status. It **builds its own evidence** that the room is empty, **explains** that evidence on screen, runs a **fair, visible release** (notify the booker, countdown, one "still coming" hold), and lets the next person take the room with one button, a dial and a 10-second undo. If someone is quietly inside, it **backs off by itself**. If the booker turns up after the release, their booking is already cancelled: the panel tells them so and points to a free room, and the person who took the room keeps it.

![door panel states](docs/screens/03_grace.png)

## Architecture

```
            ┌──────────────────── PSOC Edge E84 board (CM55 core) ─────────────────────┐
 BTN1/BTN2 ─┤ door_app.c  (glue)                                                       │
 pot (ADC) ─┤   raw inputs ──► room_core.c  presence fusion · state machine · timers   │
 PDM mic*  ─┤                      release · claim · undo · late-booker rule          │
 UART RX   ─┤                       │ view model        │ JSON events                  │
            │                       ▼                   ▼                              │
            │               door_ui.c (LVGL)       UART TX / Wi-Fi (M3)                │
            │             4.3" panel + LEDs                                            │
            └───────────────────────────────────────────┬──────────────────────────────┘
                                                        │ events: grace, released, claimed, late_booker…
                                        ┌───────────────▼─────────────────┐
                                        │ mock booking server (lab PC,M3) │  mirrors bookings,
                                        │ "notify booker", floor view     │  never decides
                                        └─────────────────────────────────┘
 * M2
```

Every decision runs on the board. The server only mirrors state and forwards the booker's own answers ("still coming", "I'm here").

## What is real, simulated, or off-board

| Signal / function | Status | Notes |
|---|---|---|
| State machine, presence fusion, timers, release, claim, undo, late-booker rule | **Real, on the board (CM55)** | `firmware/core/room_core.c`, unit-tested on the laptop |
| Door panel UI (LVGL on the 4.3" display) | **Real** | Visible on Live Lab Camera 2 |
| USER BTN1 / BTN2 | **Real** | Pressed through the Live Lab controls. Touch on the panel does the same, but nobody can touch the screen remotely |
| Potentiometer = duration dial | **Real** (SAR ADC) | Fallback: BTN2 "Next option" |
| LEDs (red, green, blue) | **Real** | Corridor light, visible on Camera 1 |
| Microphone sound level / voice activity | **Real** PDM mic on the CM55 (`--mic` build, `firmware/board/door_mic.c`). The sound reaches the lab through our browser mic → lab speaker → board mic. Fallback: **SIMULATED** level typed over UART (`v` / `q` / `/snd N`), printed as `"ev":"sim"` | The ISR keeps only energy and zero crossings, never samples. Voice = level above an adaptive noise floor for 1.5 s (pauses up to 0.6 s allowed); the first 2 s after start only learn the floor |
| Person detector (AI) | **Real, on the Ethos-U55 NPU** in build B: Infineon's person-segmentation model on the USB camera, which films our webcam on the lab's vision display. In build A its output is **SIMULATED** with `p` | Only "people in view" leaves the vision code. No image is stored. See `docs/onboard-ai.md` |
| Forgotten items | **Real** scene-change check on the CM55 in build B (16 × 12 brightness grid vs. the empty-room reference). **SIMULATED** with `o` in build A | Flagged only when the detector sees nobody, so it never changes the room state |
| Motion sensor | **SIMULATED** raw pulse (`m`) | The kit has no PIR or radar |
| Door contact | **SIMULATED** raw pulse (`d`) | |
| Booker "still coming" / booker check-in | **SIMULATED** booking-app messages (`h` / `b`), via the mock server in M3 | These are a human's own answers, not sensor decisions |
| Booking data, floor view, booker's phone | **Off-board, mock**: `server/booking_server.py` (Python stdlib) on the Live Lab PC, page at `localhost:8000` | It mirrors board events and forwards the booker's answers. It never decides |
| Board ↔ server link | **USB-UART** (KitProg3, COM4) in the demo. The server also listens for the same JSON lines over **TCP** (`--tcp 50007`), the Wi-Fi path | Not done: Wi-Fi. On this kit Wi-Fi runs on the CM33, our app on the CM55, so it needs an inter-core link plus the Wi-Fi stack merged into the LVGL app. Too risky without a local build. Next step |
| Laptop emulator (`--emulate`) | **Testing only**: real `room_core` on the laptop, labelled EMULATOR on the page | Never used as "the board" |
| Sound / chimes | **Not used** | The kit speaker isn't fitted, and the lab can't play kit audio |

## Repository

| Path | What |
|---|---|
| `firmware/core/` | `room_core.c/.h`: hardware-free brain (C99, no malloc, no float) |
| `firmware/app/` | `door_ui.c/.h`: LVGL v9 door panel (800×480) |
| `firmware/board/` | `door_app.c`: PSOC Edge glue (GPIO, SAR ADC, UART). `door_mic.c`: PDM mic. `door_vision.c`: hooks into the NPU person detector (build B) |
| `firmware/test/` | host unit tests (`sh firmware/test/run_tests.sh`) |
| `firmware/sim/` | host simulator: real core + UI on LVGL, renders `docs/screens/*.png` |
| `tools/install_into_example.py` | installs the firmware into Infineon's `gfx-lvgl-demo` app (two hooks in `main.c`, two fonts in `lv_conf.h`) |
| `tools/install_vision.py` | build B: installs the room logic into Infineon's `ml-aihub-deploy-vision` app (person detector on the NPU) |
| `tools/make_bundle.py` | builds `dist/door-panel-upload.zip` for the Live Lab File Upload |
| `docs/` | recon, slot runbook, demo script, pitch outline, screenshots |

## Build and flash

The firmware is an overlay on Infineon's **PSOC Edge Graphics LVGL Demo** (v2.7.0, ModusToolbox 3.8+, BSP `KIT_PSE84_EVAL_EPC2`, Boot switch ON).

1. `python tools/make_bundle.py`, then upload `dist/door-panel-upload.zip` with the Live Lab File Upload and unzip it on the lab PC.
2. Create the LVGL demo app for `KIT_PSE84_EVAL_EPC2` in ModusToolbox.
3. `python install_into_example.py <app folder>` (add `--no-pot` if the ADC isn't reachable from the CM55, `--mic` for the real mic in M2).
4. `make build -j8 TARGET=KIT_PSE84_EVAL_EPC2 CONFIG=Debug`, then `make program`.
5. Tera Term on COM4, 115200. Press `?` for the console keys.

The step-by-step version is in `docs/slot-runbook.md`, and the demo itself in `docs/demo-script.md`.

### On the laptop (no board)
```
pip install ziglang pillow
sh firmware/test/run_tests.sh          # 68 checks
python firmware/sim/build_sim.py       # renders docs/screens/*.png
```

## Design choices (and why)
- **Decisions on screen, scores inside.** The board fuses person detector, voice, motion and door into an internal "room is empty" score (weights in `docs/onboard-ai.md`). The panel never shows a percentage. It shows the decision and one plain fact: "No one has been here since 14:00". "Booked, nobody here" at 60 %, release countdown at 85 %.
- **Check-in proves you are at the door.** While a booking waits for its group, the panel shows a 4-digit code that changes every 30 s. Checking in from the booking app needs that code (the current or the previous one), so nobody can keep a ghost booking alive from the library. The board checks the code; wrong or old codes are rejected. Pressing the button at the door also checks in. Codes come from a hash of a seed taken at boot from timer and dial noise: fine for a door code, not a cryptographic secret.
- **Start-up self-test.** At boot the LEDs light red, green, blue in turn, so Camera 1 shows that our firmware is running.
- **Forgotten items are an overlay, not a state.** A bag left behind is flagged ("Item left behind at 15:12. The last user has been told") but never keeps a booking alive or blocks a release.
- **Voice = sustained activity.** The sound level must stay above an adaptive noise floor for 1.5 s (with short pauses allowed). A single bang doesn't count, and a constant sound for over a minute (fan, projector) is learned as background.
- **A door event alone is weak.** It could be someone leaving, so it can't stop a release.
- **Fairness, one rule for everyone.** The booker is notified and gets a visible 5-minute grace, plus one "still coming" hold (+10 min). Arriving during that time keeps the booking. Arriving later: the booking is cancelled for good. If the room is still free, they book it again at the panel like anyone else. If someone has booked it, that person keeps it, and the panel shows the late booker a free room (Z.1.10).
- **Mistakes.** Every claim has a 10 s undo. The picker times out to the previous state. "Leave early" releases the room again.
- **Corridor LEDs**: red + blue = reserved, red = in use, red + green (amber) = nobody here, pulsing amber = releasing, green = free, green + blue = taken by a walk-in, blinking green = someone is choosing, short blue blink = item left behind.
- **Privacy**: no audio and no images stored or sent. Only a 0–100 sound level, a person count, a scene-change share and the decisions leave the sensing code.

## License

Our code and docs are under the [MIT License](LICENSE). The Infineon code example we install into, the PSOC Edge PDL/BSP and LVGL are not part of this repository and keep their own licences: Infineon's software license for the example and PDL, MIT for LVGL.
