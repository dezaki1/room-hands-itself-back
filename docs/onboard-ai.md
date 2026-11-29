# On-board AI and edge decisions

Every decision about the room is made on the PSOC Edge E84, inside the door panel. The lab PC only mirrors those decisions and forwards the booker's own answers.

## What runs where

| Layer | Runs on | What it does | Status |
|---|---|---|---|
| **Person detector (AI)** | **Ethos-U55 NPU** + Cortex-M55 | Person-segmentation model from Infineon's DEEPCRAFT Model Zoo (the `ml-aihub-deploy-vision` app) on every USB-camera frame. Output: how many people are in view | Build B, tested in the slot |
| Scene-change check | Cortex-M55 | Reduces each frame to a 16 × 12 brightness grid and compares it with the empty-room reference. Output: share of the view that changed (‰). Pixels are never stored | Build B |
| Voice activity | Cortex-M55 | PDM mic energy against an adaptive noise floor, 1.5 s of sustained speech = voices | Build A (`--mic`) |
| **Presence fusion + state machine** | Cortex-M55 | Combines person / voice / motion / door into one internal "room is empty" score, then runs: looks empty → grace → release → booking at the panel → late booker → forgotten item | Both builds, 108 unit checks |
| Booking mirror | Lab PC (Python) | Shows the floor, sends the booker's "still coming" / "I'm here" back | Off-board, never decides |

## Why the AI has to run on the board

- **It catches what the microphone can't.** Someone quietly reading makes no sound. Without the camera, the panel would hand their room away after 12 minutes. The NPU sees them, so the booking stays (`test_camera_sees_quiet_reader`).
- **Privacy.** A camera stream of a study room must not leave the room. Only two numbers leave the vision code: people in view, and how much of the view changed. No image is stored or sent.
- **It keeps working without the network.** Release, booking and late-booker decisions happen at the door, even when Wi-Fi or the booking server is down.
- **Speed and power.** The Ethos-U55 runs the model in real time at a fraction of the CPU's energy, which matters for a panel that runs all day on every door.

## How the fusion weighs the signals

The score is internal. The panel never shows a percentage, only the decision and one plain fact ("No one has been here since 14:00").

| Channel | Without camera | With camera (build B) | Counts as fully "empty" after |
|---|---|---|---|
| Person detector (NPU) | — | 50 % | 8 min with nobody in view |
| Voice activity | 45 % | 30 % | 8 min of no speech |
| Motion | 40 % | 10 % | 10 min |
| Door | 15 % | 10 % | 15 min |

Thresholds: "Booked, nobody here" at 60 %, release countdown (booker notified) at 85 %. A person in view, or 1.5 s of speech, cancels a release at once.

## Forgotten items

Belongings never count as people, so they never keep a ghost booking alive and never block a release.

1. While a group or a walk-in is using the room, nothing is flagged: bags on chairs are normal.
2. When the session ends and the NPU sees **nobody**, but more than 4 % of the view still differs from the empty-room reference for 3 seconds, the panel flags **"Item left behind at 15:12. The last user has been told."** The room state does not change: it is still Free or Booked. A short blue blink is added to the corridor light.
3. The board sends `item_left` with who used the room last. The booking server tells that person.
4. When the scene returns to the reference (someone took the item), the board sends `item_collected` and the notice disappears.
5. After 60 minutes without pickup: `item_unclaimed`, and the notice asks the next person to hand the item to the porters' lodge.
6. The empty-room reference is only refreshed while the room is settled and clean: nobody in view for 10 s, no session running, no item pending, and not right after a session.

## The two builds

| | Build A: door panel | Build B: on-board vision |
|---|---|---|
| Base example | `gfx-lvgl-demo` | `ml-aihub-deploy-vision` |
| Installer | `install_into_example.py --mic` | `install_vision.py` |
| Screen | Our LVGL door panel | Camera view with the NPU's person boxes, plus the panel's status line |
| Presence inputs | Mic (real), motion/door (simulated pulses), person/scene (simulated: `p`, `o`) | **Person detector on the NPU (real)**, scene change (real), motion/door (simulated pulses) |
| Shows best | The full walk-up flow and every screen | The AI: a quiet person keeps the room, a bag left behind is flagged |

Both builds run the same `room_core.c`.

## Hooks in Infineon's vision app (build B)

Added by `tools/install_vision.py`, 3 lines in `lcd_task.c` and 1 in `main.c`:
- `draw_rectangle()`: `door_vision_box()`, called once per detected person.
- `draw()`, after the camera frame is converted: `door_vision_frame(yuyv, 320, 240)`.
- `display_model_name()`: `door_vision_overlay()` draws "Z.1.09 14:07  Free at 14:12" instead of the model name.
- `main.c`: `xTaskCreate(door_app_task, ...)` for buttons, LEDs, console and the room logic.

**Not yet confirmed on hardware:** that Infineon's ML middleware draws each person through `draw_rectangle()`. Check it in the slot by typing `s` in Tera Term while standing in front of the webcam: the `vision` lines must show `"persons":1`.
