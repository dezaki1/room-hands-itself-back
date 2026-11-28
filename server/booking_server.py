"""Mock campus booking server for "the room that hands itself back".

Mirrors what the Z.1.09 door panel (the PSOC Edge board) decides, shows the
floor and the booker's phone, and forwards the booker's own answers
("still coming", "I'm here") back to the board. It NEVER decides about the
room: every decision arrives from the board as a JSON event.

Python 3.8+ standard library only (pyserial is used if it is installed).

Links to the board (same JSON-lines protocol on all of them):
    --serial COM4      KitProg3 USB-UART (close Tera Term first)
    --tcp 50007        board connects as TCP client (Wi-Fi path, future)
    --replay FILE      replay a captured serial log (shown as REPLAY)
Then open http://localhost:8000

    python booking_server.py --serial COM4
    python booking_server.py --replay ../docs/logs/run1.log --speed 1
"""
import argparse
import datetime as dt
import json
import queue
import socket
import sys
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

HERE = Path(__file__).resolve().parent
LOG_DIR = HERE / "logs"

# ----------------------------------------------------------------- state

lock = threading.Lock()
STATE = {
    "link": "none",               # serial / tcp / replay / none
    "link_ok": False,
    "board_seen": None,           # wall-clock time of the last board line
    "rooms": {
        # Z.1.09 is mirrored from the board. The others are SIMULATED backdrop.
        "Z.1.08": {"state": "IN_USE", "label": "occupied - 24 people", "simulated": True},
        "Z.1.09": {"state": "?", "label": "waiting for the board", "simulated": False},
        "Z.1.10": {"state": "FREE", "label": "free until 17:00", "simulated": True},
        "Z.1.11": {"state": "IN_USE", "label": "occupied", "simulated": True},
        "Z.1.12": {"state": "FREE", "label": "free", "simulated": True},
    },
    "board": {},                  # last "state" heartbeat from the board
    "booking": {"room": "Z.1.09", "who": "Tutoring group (booker: Tom)",
                "slot": "14:00-16:00", "status": "booked"},
    "phone": [],                  # notifications on the booker's phone
    "events": [],                 # board event log (newest last)
    "stats": {"released": 0, "minutes_recovered": 0, "claims": 0, "conflicts": 0},
}
to_board: "queue.Queue[bytes]" = queue.Queue()
log_file = None


def now_hms():
    return dt.datetime.now().strftime("%H:%M:%S")


def phone(text, actions=None, kind="info"):
    STATE["phone"].append({"at": now_hms(), "text": text, "actions": actions or [], "kind": kind})
    STATE["phone"] = STATE["phone"][-6:]


ROOM_LABEL = {
    "FREE": "free", "BOOKED": "booked - nobody here yet", "IN_USE": "in use",
    "SUSPECT": "booked, but looks empty", "GRACE": "releasing soon", "HELD": "booker on the way",
    "RELEASED": "FREE NOW - ghost booking handed back", "PICK": "someone is taking it",
    "UNDO": "someone is taking it", "CLAIMED": "walk-in", "CONFLICT": "booker arrived - resolving",
}


def on_board_event(ev: dict):
    """Mirror one board event. Only bookkeeping and notifications here."""
    name = ev.get("ev")
    room = ev.get("room", "Z.1.09")
    st = ev.get("state")
    r = STATE["rooms"].setdefault(room, {"simulated": False})
    if st:
        r["state"] = st
        r["label"] = ROOM_LABEL.get(st, st)
        r["empty"] = ev.get("empty")
        r["t"] = ev.get("t")
    if name == "state":
        STATE["board"] = ev
        return
    STATE["events"].append({"at": now_hms(), **ev})
    STATE["events"] = STATE["events"][-40:]
    b = STATE["booking"]
    if name == "booking_start":
        b["status"] = "booked"
    elif name == "suspect":
        b["status"] = "looks unused"
    elif name == "grace":
        b["status"] = f"release at {ev.get('until')} unless you answer"
        phone(f"Room {room}: your booking {b['slot']} looks unused (no voices, no movement). "
              f"It will be released at {ev.get('until')}. Still coming?",
              actions=["hold", "arrive"], kind="ask")
    elif name == "held":
        b["status"] = f"held until {ev.get('until')}"
        phone(f"OK - {room} is held for you until {ev.get('until')}. This works once.")
    elif name == "hold_refused":
        phone(f"{room}: you already used your one hold.", kind="warn")
    elif name in ("released", "released_early"):
        b["status"] = "released"
        STATE["stats"]["released"] += 1
        phone(f"{room} was released at {ev.get('t')} because nobody used it. "
              f"If you still arrive before someone takes it, check in at the door.", kind="warn")
    elif name == "claimed":
        STATE["stats"]["claims"] += 1
        r["label"] = f"walk-in until {ev.get('until')}"
    elif name == "conflict":
        STATE["stats"]["conflicts"] += 1
        phone(f"You're at {room}. It was released at no-show and a student is using it. "
              f"Fair rule on the panel: they keep it until their end time, then your booking resumes. "
              f"Z.1.10 is free until 17:00.", kind="ask")
    elif name == "conflict_resolved":
        rule = ev.get("rule")
        b["status"] = "moved to Z.1.10" if rule == "booker_moved" else "resumes after the walk-in"
        phone(f"Agreed ({rule.replace('_', ' ') if rule else 'default'}).")
    elif name in ("booking_restored", "checkin") and ev.get("by") in (None, "booker", "button", "voice", "motion"):
        b["status"] = "in use"
    elif name == "release_cancelled":
        b["status"] = "in use (someone is there)"
        phone(f"{room}: someone is in the room, your booking stays.")
    elif name == "booking_resumed":
        b["status"] = "in use"


def handle_line(line: str, source: str):
    global log_file
    line = line.strip()
    if not line:
        return
    if log_file:
        log_file.write(f"{time.time():.3f} {line}\n")
        log_file.flush()
    with lock:
        STATE["board_seen"] = time.time()
        STATE["link_ok"] = True
        if line.startswith("{"):
            try:
                on_board_event(json.loads(line))
            except json.JSONDecodeError:
                pass


# ----------------------------------------------------------------- links

def serial_link(port: str, baud: int):
    try:
        import serial  # pyserial
        ser = serial.Serial(port, baud, timeout=0.1)
        read = lambda: ser.readline()
        write = ser.write
    except ImportError:
        # No pyserial: open the COM port as a file. Windows keeps the baud
        # rate Tera Term last set (115200), so this usually works.
        dev = open(rf"\\.\{port}" if sys.platform == "win32" else port, "r+b", buffering=0)
        read = dev.readline
        write = dev.write
    print(f"[serial] {port} open")
    STATE["link"] = f"serial {port}"

    def writer():
        while True:
            write(to_board.get())
    threading.Thread(target=writer, daemon=True).start()
    buf = b""
    while True:
        chunk = read()
        if not chunk:
            continue
        buf += chunk
        while b"\n" in buf:
            raw, buf = buf.split(b"\n", 1)
            handle_line(raw.decode("utf-8", "replace"), "serial")


def tcp_link(port: int):
    srv = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    srv.bind(("0.0.0.0", port))
    srv.listen(1)
    print(f"[tcp] waiting for the board on port {port}")
    while True:
        conn, addr = srv.accept()
        print(f"[tcp] board connected from {addr}")
        STATE["link"] = f"tcp {addr[0]}"

        def writer(c=conn):
            while True:
                try:
                    c.sendall(to_board.get())
                except OSError:
                    return
        threading.Thread(target=writer, daemon=True).start()
        f = conn.makefile("rb")
        for raw in f:
            handle_line(raw.decode("utf-8", "replace"), "tcp")
        print("[tcp] board disconnected")


def replay_link(path: Path, speed: float):
    STATE["link"] = f"REPLAY of {path.name}"
    lines = path.read_text(encoding="utf-8", errors="replace").splitlines()
    t_prev = None
    for ln in lines:
        parts = ln.split(" ", 1)
        try:
            t = float(parts[0]); payload = parts[1]
        except (ValueError, IndexError):
            t, payload = None, ln
        if t is not None and t_prev is not None:
            time.sleep(max(0.0, (t - t_prev) / speed))
        t_prev = t if t is not None else t_prev
        handle_line(payload, "replay")
    print("[replay] done")


def emulator_link(exe: Path):
    """Host emulator (real room_core on the laptop, NOT the board)."""
    import subprocess
    STATE["link"] = "EMULATOR (laptop, not the board)"
    p = subprocess.Popen([str(exe)], stdin=subprocess.PIPE, stdout=subprocess.PIPE, bufsize=0)
    import atexit
    atexit.register(p.kill)

    def writer():
        while True:
            p.stdin.write(to_board.get())
            p.stdin.flush()
    threading.Thread(target=writer, daemon=True).start()
    for raw in p.stdout:
        handle_line(raw.decode("utf-8", "replace"), "emulator")


def send_key(key: str):
    """Forward one console key to the board (same keys as Tera Term)."""
    to_board.put(key.encode())


# ----------------------------------------------------------------- http

class Handler(BaseHTTPRequestHandler):
    def log_message(self, *a):
        pass

    def _send(self, code, body, ctype="application/json"):
        data = body if isinstance(body, bytes) else body.encode()
        self.send_response(code)
        self.send_header("Content-Type", ctype)
        self.send_header("Cache-Control", "no-store")
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def do_GET(self):
        if self.path in ("/", "/index.html"):
            self._send(200, (HERE / "index.html").read_bytes(), "text/html; charset=utf-8")
        elif self.path == "/api/state":
            with lock:
                s = dict(STATE)
                s["board_age_s"] = (time.time() - STATE["board_seen"]) if STATE["board_seen"] else None
                self._send(200, json.dumps(s))
        else:
            self._send(404, "{}")

    # Booker answers come from a human on the phone. Sensor keys are labelled
    # SIMULATED in the page. Nothing here decides about the room.
    ALLOWED = {"hold": "h", "arrive": "b", "btn1": "1", "btn2": "2", "talk": "v",
               "quiet": "q", "motion": "m", "door": "d", "state": "s", "restart": "r"}

    def do_POST(self):
        name = self.path.rsplit("/", 1)[-1]
        if self.path.startswith("/api/send/") and name in self.ALLOWED:
            send_key(self.ALLOWED[name])
            with lock:
                if name == "hold":
                    phone("You answered: still coming.")
                elif name == "arrive":
                    phone("You checked in at the door (app).")
            self._send(200, '{"ok":true}')
        else:
            self._send(400, '{"ok":false}')


def main():
    global log_file
    ap = argparse.ArgumentParser()
    g = ap.add_mutually_exclusive_group()
    g.add_argument("--serial", metavar="PORT")
    g.add_argument("--tcp", type=int, metavar="PORT")
    g.add_argument("--replay", type=Path, metavar="FILE")
    g.add_argument("--emulate", nargs="?", const=HERE.parent / "build" / "board_emu.exe", type=Path,
                   metavar="EXE", help="laptop emulator of the board (testing only)")
    ap.add_argument("--baud", type=int, default=115200)
    ap.add_argument("--speed", type=float, default=1.0, help="replay speed factor")
    ap.add_argument("--http", type=int, default=8000)
    a = ap.parse_args()

    if a.serial or a.tcp:
        LOG_DIR.mkdir(exist_ok=True)
        path = LOG_DIR / f"board-{dt.datetime.now():%Y%m%d-%H%M%S}.log"
        log_file = open(path, "w", encoding="utf-8")
        print(f"[log] {path}")
    if a.serial:
        threading.Thread(target=serial_link, args=(a.serial, a.baud), daemon=True).start()
    elif a.tcp:
        threading.Thread(target=tcp_link, args=(a.tcp,), daemon=True).start()
    elif a.replay:
        threading.Thread(target=replay_link, args=(a.replay, a.speed), daemon=True).start()
    elif a.emulate:
        threading.Thread(target=emulator_link, args=(a.emulate,), daemon=True).start()

    srv = ThreadingHTTPServer(("0.0.0.0", a.http), Handler)
    print(f"[http] open http://localhost:{a.http}")
    try:
        srv.serve_forever()
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    main()
