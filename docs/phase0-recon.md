# Phase 0 recon: "The room that hands itself back"

Sources: `Infineon Board Documentation/` (Live Lab User Manual v1.6, Wi-Fi and Tera Term guides, Supported Code Examples v0.2, KIT_PSE84_EVAL user guide, code-example READMEs), the rubric PDF, the challenge slide, and the notes from our earlier attempt in `../AAU Hackathon Infineon Challenge/CLAUDE.md`.
Status labels: **DOC** = stated in an official doc. **TO VERIFY** = check in the first slot.

## 1. Live Lab workflow (how firmware reaches the board)

- **No firmware upload button.** We build *and* flash on the lab's remote Windows PC (the "Developer Workspace"). It has ModusToolbox (Eclipse + VS Code extension), DEEPCRAFT Studio, Tera Term, Audacity and Python (it ships `tcp_server.py`). **DOC**
- Getting our code there: the Live Lab **File Upload** puts files in `C:\Users\DELL\AppData\Local\Programs\Imagimob Studio\USER_UPLOADED_FILE\`. **DOC.** `git clone` from GitHub probably works, because Project Creator downloads from GitHub. **TO VERIFY**
- Target BSP: `KIT_PSE84_EVAL_EPC2`. Examples are 3-project apps (CM33-S, CM33-NS, CM55), XIP from QSPI, **BOOT SW = ON**. Build with `CONFIG=Debug` (some examples fail in Release with GCC_ARM). **DOC**
- **Risk:** the LVGL demo v2.7.0 needs ModusToolbox **3.8+**. The overview video showed `tools_3.6` on the lab PC. If the lab PC is still on 3.6, pick an older LVGL demo release in Project Creator. **TO VERIFY first thing**
- Serial: COM4 "KitProg3 USB-UART", 115200 8N1, in Tera Term. We can **type** into it, so UART RX is our injection channel for raw simulated sensor values. **DOC** (typing: TO VERIFY)
- Slots: 2 boards shared by all teams, booked via "Reserve for Later", max 1 h at a time.

## 2. What we can reach remotely

| Board capability | Reachable remotely? | Our role for it |
|---|---|---|
| 4.3" MIPI-DSI display | **Yes, visible on Camera 2** | Door panel UI (LVGL): status, evidence, confidence bar, countdown, undo |
| Touchscreen | **No.** Nobody can tap it. Live Lab only offers serial commands for the demos | UI is still touch-enabled (a real door works with touch), but the demo uses buttons + dial |
| USER BTN1 (SW2), BTN2 (SW4) | **Yes**, Live Lab buttons press them | BTN1 = primary ("Use this room" / confirm / "I'm here"), BTN2 = secondary ("Undo" / back) |
| Potentiometer (0–1.8 V on the ADC) | **Yes**, Live Lab slider | **Duration dial**: 30 min / 1 h / until 16:00 |
| 3 user LEDs: D3 red, D4 green, D5 blue (discrete) | Yes, visible on Camera 1 | Corridor light. Red+blue = reserved, red+green = amber "looks empty", green = free/yours, blinking = countdown |
| 2 PDM mics (+2 analog) | **Yes, a real acoustic path**: our browser mic → lab speaker next to the EVK | Presence evidence: sound level + voice activity, on-device |
| USB camera (films the Vision Simulation Display, which shows our webcam) | Yes | Stretch: NPU person detection (catches the *quiet* student that the mic misses) |
| Wi-Fi (CYW55513) | Yes, to the lab PC's Wi-Fi, where `tcp_server.py` runs | Sync with the mock booking server, notify the booker |
| Speaker / buzzer | **No.** Speaker ACC6 is not populated, and the lab says audio cannot be played on the kit speaker | No sound. Visual "chimes" (flash) instead |
| CAPSENSE buttons/slider | **No** (touch) | Not used |
| Motion / radar sensor | **Not on this kit** (radar is on the AI/HMI kits only). The IMU is on a static board | Motion and door-contact events are **simulated** as raw UART events |
| Power graphs (3.3 V / 1.8 V) | Yes | Optional story: the panel dims when the room is free and empty |

## 3. Closest code examples (all "Supported" in the Live Lab)

| Need | Start from | Notes |
|---|---|---|
| LVGL UI + touch, UART from CM55 | `gfx-lvgl-demo` v2.7.0 | LVGL, touch, retarget-io and FreeRTOS all on **CM55**. Swap `lv_demo_music` for our UI. Needs MTB 3.8+ |
| Mic level | `pdm-pcm` v2.2.0 | PDM-PCM on CM33-NS today; we port the read loop into the CM55 app |
| On-device audio ML | `ml-deepcraft-deploy-audio` / `deploy-ready-model` | Ready models: baby cry, cough, alarm, siren, direction-of-arrival. **No speech/VAD model.** |
| Keyword "claim room" | `voice-assistant-deploy` | **No-go tonight.** Needs LLVM/ARM compiler, the licence stops after 15–30 min, and custom words need the DEEPCRAFT VA cloud tool (myInfineon) |
| Person detection on the NPU | `ml-aihub-deploy-vision` v1.1.2 | Real on-device AI through the webcam path. Heavy to merge with LVGL, so stretch only |
| Buttons, LEDs, ADC | `gpio-interrupt`, `adc-basic` | Small, copy the pin/ADC setup |
| Wi-Fi link | `wifi-tcp-client` v2.1.0 | Pairs with the lab's `tcp_server.py`. Adds wifi-core libs to the CM33-NS project |

## 4. Local toolchain

- No ModusToolbox, no `gcc`, no `make` on this laptop (WSL Ubuntu has no gcc either). Firmware only compiles on the lab PC.
- For host unit tests of the state machine: install a small C compiler (`pip install ziglang`, gives `zig cc`).
- Consequence: keep board-specific code in a few files with clear hooks. Everything hardware-free is unit-tested here first.

## 5. Go / no-go

| Item | Verdict |
|---|---|
| State machine, timers, presence fusion, release and conflict rules on the board (CM55) | **GO, real** |
| LVGL door panel on the display (Camera 2) | **GO, real** (verify the MTB version) |
| BTN1/BTN2 + potentiometer duration dial | **GO, real** (pressed by lab actuators) |
| LEDs as corridor light | **GO, real** |
| Mic presence evidence (level + simple voice activity) | **GO, real** (sound played into the lab) |
| Motion sensor, door contact | **SIMULATED**: raw events typed over UART (`motion`, `door`) |
| Touch taps | **NOT in the demo** (cannot be touched remotely). The code supports it |
| Spoken keyword "claim room" | **NO-GO** (licence and cloud tool). Fallback: BTN1, plus voice used as presence evidence |
| Sound / chimes | **NO-GO** (no speaker in the lab) |
| Wi-Fi sync to the mock booking server on the lab PC | **GO-ish** (M3). Fallback: a UART→server bridge script on the lab PC, labelled as such |
| NPU person detection (camera) | **Stretch** (M2b) |
