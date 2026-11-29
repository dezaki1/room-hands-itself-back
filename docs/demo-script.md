# Demo script: "The room that hands itself back"

Board: room **Z.1.09** door panel. Demo clock starts at 13:59 and runs at **speed 10** (1 room minute = 6 real seconds; `/speed N` changes it).
Show **Camera 2** (panel) big and **Camera 1** (LEDs) + Tera Term small. Keys are typed in Tera Term on the lab PC (COM4).
**Marked SIMULATED** = a raw sensor signal we inject because the lab has no such sensor or nobody can stand in the room. The board still makes every decision.

## Part A: main flow (about 2:30)

| Real time | Do | Panel / LEDs | Say |
|---|---|---|---|
| 0:00 | Press RESET once at the start of the recording: the LEDs sweep red → green → blue (our self-test). Then type `r` (restart). | Green "Free until 14:00" | "This is the door panel of Z.1.09. It's 13:59." |
| 0:06 | Nothing. | Red "Booked, Tutoring group 14:00-16:00". LEDs red + blue = reserved | "The tutoring group booked it at 14:00. Nobody comes." |
| 0:06–0:34 | Nothing (room is quiet, nobody in view). | Red "Booked" | "The panel keeps listening and watching: sound, motion, the door, and in build B the person detector on the NPU." |
| 0:34 | Nothing. | **Amber** "Booked, nobody here", "No one has been here since 14:00". LEDs red + green (amber) | "It says so to the corridor in plain words. No scores, just the fact. Nothing is taken away yet." |
| 0:49 | Nothing. Point at Tera Term: `{"ev":"grace",...,"notify":true}` | "Free at 14:12", 5:00 countdown, "The booker has been told", the 4-digit check-in code on the left, amber LEDs pulse | "Now it's sure. It tells the booker and starts a visible 5-minute grace. The booker can hold once for 10 more minutes. Checking in from the app needs the code shown on this door, so you can't fake it from somewhere else. After that the booking is gone." |
| 1:19 | Nothing. | Green **"Free now"**: "Tutoring group didn't show up, released 14:12" | "No one came. The room hands itself back." |
| 1:25 | **Lena**: press Live Lab **BTN1** ("Use this room"). | Picker: 30 min / 1 hour / Until 16:00 | "Lena needs it for her study group. One button." |
| 1:30 | Turn the **potentiometer**, end on "1 hour". Press **BTN1** (Confirm). | "Yours until 15:12", 10 s undo bar | "She picks a duration with the dial and confirms." |
| 1:35 | **Mistake**: press **BTN2** (Undo). | "Undone - nothing was booked" | "Wrong button? Undo within 10 seconds." |
| 1:40 | **BTN1**, **BTN1** (confirm), wait 10 s. | "In use until 15:12". LEDs green + blue | "Now it's hers, and the panel tells the booking system." |
| 1:55 | Type `b` (booking app: the tutor checks in, too late). | Blue **"Booked until 15:12"**: "Tutoring group: your booking was cancelled at 14:12 (no-show)", Z.1.10 is free. Booker's phone says the same | "The tutor turns up at 14:14. They had 5 minutes of grace and could have held the room once. Their booking is cancelled, so Lena keeps the room. The panel says so plainly and points to a free room." |
| 2:00 | Press **BTN1** ("OK"), or wait 15 s. | Back to "In use until 15:12" | "No arguing at the door: one rule for everyone. To use Z.1.09 again, the tutor books it like anyone else." |

## Part B: the quiet person (about 0:40)

| Real time | Do | Panel | Say |
|---|---|---|---|
| 2:10 | Type `/speed 30` + Enter (restarts the demo 3× faster). | Booked → amber → "Releasing soon" in ~17 s | "What if someone is in there, quietly reading?" |
| 2:30 | During the countdown, **talk into your browser mic** for ~3 s (M2 build: it plays through the lab speaker, the board's PDM mic hears it, and the CM55 detects voice). Fallback (M1 build or no audio path): type `v` (SIMULATED level 70), wait 3 s, then `q`, and say it's simulated. | "Someone's here - keeping the booking." Back to red "In use" | "Two seconds of steady voices and it backs off by itself. One bang or a door alone isn't enough, and a fan that runs for a minute stops counting." |
| 2:40 | `/speed 10` + Enter. | | |

## Part C: forgotten item (about 0:30)

| Real time | Do | Panel | Say |
|---|---|---|---|
| 2:45 | Lena presses **BTN2** ("End early") and leaves. Build B: put a bottle in the webcam view, then step out of view. Build A: type `o` (SIMULATED scene change) | After 3 s: "Item left behind at 14:15. The last user has been told". Room stays **Free**, short blue blink | "A bag isn't a person, so it never keeps a ghost booking alive. But the room noticed it and told the last user." |
| 3:00 | Take the bottle away (build B) or type `o` again | "Item collected. Thanks" | |

## Part D: the AI shot (build B only, about 0:30)

| Do | Say |
|---|---|
| Type `r`. Sit still in the webcam view, silent | "No sound at all, but the person detector on the board's NPU sees someone, so the booking stays. The microphone alone would have released it." |

## Other mistakes to show if there is time
- In the picker, wait 15 s without input → "No choice made - nothing changed".
- During the countdown, type `h` (booker "still coming") → "Booker is on the way", held once. Type `h` again → "Hold already used once".
- `m` (SIMULATED motion pulse) during "Booked, nobody here" → back to "In use".
- `d` (SIMULATED door pulse) alone during the countdown → nothing changes (weak evidence).

## Fallbacks
- Live Lab button not reacting → type `1` / `2` (same code path), and say so.
- Panel stream frozen → right-click → Reload Frame. The serial log still proves every step.
