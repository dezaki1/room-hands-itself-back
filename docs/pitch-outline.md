# Pitch outline (5 minutes)

Mapped to the six rubric parts. Slides: one idea each, big visuals. Screenshots are in `docs/screens/`; the live demo or recording replaces slides 4–5.

| # | Time | Slide | Rubric part | Say (short) |
|---|---|---|---|---|
| 1 | 0:00–0:40 | **Lena, 13:55, exam week.** A photo-style floor map where every room says "booked" | 01 Problem | "Lena needs a room for her 3-person study group at 14:00. Every room on the floor says booked. Half of them are empty: people book just in case and don't come. Students lose study time, and rooms sit empty during the busiest weeks of the year. The users: students who walk up without a booking, and bookers who sometimes run late." |
| 2 | 0:40–1:10 | **"The room that hands itself back"**: one line, plus the 4 state colours | 02 Idea | "Our door panel doesn't just show a status. It builds its own evidence that the room is empty, explains it in plain words, runs a fair and visible release, and backs off by itself if someone is quietly inside." |
| 3 | 1:10–1:20 | Floor page + Camera 2 tile side by side | 04 Working scenario | "Everything you'll see runs on the PSOC Edge board in the Infineon Live Lab." |
| 4 | 1:20–3:20 | **Live demo or recording** (`docs/demo-script.md`, Part A, then Part B) | 03 Ease of use, 04 Working scenario | Booked → "Booked, nobody here" with one plain fact → booker's phone asks "still coming?" → countdown → free → Lena: one button, dial, confirm, **undo** → tutor arrives too late → booking stays cancelled, Lena keeps the room → quiet person speaks → release cancelled |
| 5 | 3:20–3:45 | **Mistakes and cheating handled** (4 screenshots): undo, picker timeout, one-time hold, late booker told plainly, check-in only with the code on the door | 03 Ease of use | "A walk-up user needs no instructions: one big button, the panel always says what happens next, and every step can be undone or times out to a safe state." |
| 6 | 3:45–4:15 | **Board capabilities table** (below) | 05 Capabilities | "Six board capabilities, each with one job." |
| 7 | 4:15–4:40 | **On-board decisions**: diagram board vs lab PC | 06 On-board logic | "Presence fusion, the state machine, timers, release and late-booker rules all run on the Cortex-M55. The server only mirrors and forwards the booker's own answers. The mic ISR keeps energy, never audio." |
| 8 | 4:40–5:00 | **Honest table: real / simulated / next** | (required) | "Simulated: motion and door pulses, because the kit has none; the booker's phone is a mock. Real: mic, buttons, dial, LEDs, display, all decisions. Next: Wi-Fi from the CM33, an on-NPU person detector for silent rooms, and a building-wide ghost-booking report." |

## Slide 6: capabilities

| Board capability | Role in the scenario | Why it matters |
|---|---|---|
| 4.3" MIPI-DSI display + LVGL (GPU) | Door panel: decision, one plain fact, countdown, undo. No scores on screen | A walk-up user sees *why* the room is free, not just that it is |
| PDM microphone (CM55 ISR) | Voice-activity evidence: sustained speech, adaptive noise floor | Catches the people who sit still. No audio stored |
| USER BTN1 / BTN2 | Use room · confirm · I'm here / next · undo · leave early | Big, physical, accessible. Touch on the panel maps to the same actions |
| Potentiometer (SAR ADC) | Duration dial: 30 min / 1 h / until 16:00 | One-motion choice without menus |
| USB camera + Ethos-U55 NPU | Person detector (build B): sees the silent reader. Scene change finds forgotten items | The AI runs where the camera is. No image leaves the board |
| RGB user LEDs | Corridor light: reserved, nobody here, releasing, free, walk-in, item left | Visible from down the corridor |
| UART (KitProg3) + TCP-ready protocol | Events to the booking server, booker answers back | The building's booking system stays in sync |

## Numbers to quote (from the tests and the demo config)
- Demo clock speed 10× (1 room minute = 6 s). Real policy: "looks empty" after ~5 min of no evidence, booker notified at ~7.5 min, released after a 5 min grace, one 10 min hold.
- Voice detected after ~1.6 s of speech. A door slam, typing or a constant fan isn't counted as voices.
- 76 unit checks + an end-to-end test of server ↔ logic.

## Q&A prep
- **"Isn't this just a timer?"** No. It's evidence from four sensors including an NPU person detector, turned into a plain decision on screen, with a cancel path when someone *is* there, and one clear rule when the booker shows up too late: the booking is gone, rebook like anyone else.
- **"Privacy?"** No camera, no recordings. Only a 0–100 level leaves the ISR, and only decisions leave the board.
- **"Where is the AI?"** A person-segmentation model on the Ethos-U55 NPU (Infineon's model, our integration in `door_vision.c`) is the strongest presence signal: it keeps a silent reader's booking and tells a forgotten bag apart from a person. Fusion, voice activity and every rule run on the M55. Details in `docs/onboard-ai.md`. If build B wasn't recorded, say that its output is simulated with `p` in the door-panel build.
