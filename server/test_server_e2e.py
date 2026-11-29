"""End-to-end test: booking server + board emulator (real room_core).

    sh firmware/test/run_tests.sh        # builds build/board_emu.exe
    python server/test_server_e2e.py

Runs the whole flow through the HTTP API, the same way the web page does.
Takes about 2 minutes (the emulator runs in real time at demo speed 10).
"""
import json
import subprocess
import sys
import time
import urllib.request
from pathlib import Path

HERE = Path(__file__).resolve().parent
def _free_port():
    import socket
    with socket.socket() as so:
        so.bind(("127.0.0.1", 0))
        return so.getsockname()[1]


PORT = _free_port()
BASE = f"http://localhost:{PORT}"


def get():
    with urllib.request.urlopen(BASE + "/api/state", timeout=3) as r:
        return json.load(r)


def send(k):
    urllib.request.urlopen(urllib.request.Request(BASE + "/api/send/" + k, method="POST"), timeout=3).read()


def wait_state(st, timeout):
    t0 = time.time()
    while time.time() - t0 < timeout:
        s = get()
        if s["rooms"]["Z.1.09"].get("state") == st:
            return s
        time.sleep(0.3)
    raise AssertionError(f"timeout waiting for {st}, room is {get()['rooms']['Z.1.09']}")


def main():
    srv = subprocess.Popen([sys.executable, str(HERE / "booking_server.py"), "--emulate", "--http", str(PORT)])
    try:
        time.sleep(1.5)
        send("restart")
        wait_state("BOOKED", 15); print("ok BOOKED")
        wait_state("SUSPECT", 45); print("ok SUSPECT")
        s = wait_state("GRACE", 25); print("ok GRACE")
        assert any("Still coming?" in n["text"] for n in s["phone"]), "booker not notified"
        print("ok booker notified")
        urllib.request.urlopen(urllib.request.Request(BASE + "/api/code/0000", method="POST"), timeout=3).read()
        time.sleep(1.5)
        s = get()
        assert s["rooms"]["Z.1.09"]["state"] == "GRACE", s["rooms"]["Z.1.09"]
        assert any("wrong or expired" in n["text"] for n in s["phone"]), "wrong code not rejected"
        print("ok wrong door code rejected by the board")
        send("hold")
        s = wait_state("HELD", 5); print("ok HELD via the phone")
        send("talk"); s = wait_state("IN_USE", 6); send("quiet"); print("ok voices -> release cancelled")
        assert any("someone is in the room" in n["text"] for n in s["phone"])
        s = wait_state("SUSPECT", 30); s = wait_state("GRACE", 50); print("ok GRACE again")
        send("hold"); time.sleep(1)
        assert any("already used" in n["text"] for n in get()["phone"]), "second hold not refused"
        print("ok second hold refused")
        wait_state("RELEASED", 40); print("ok RELEASED")
        send("btn1"); wait_state("PICK", 3); send("btn1"); wait_state("UNDO", 3)
        wait_state("CLAIMED", 15); print("ok CLAIMED")
        send("arrive"); s = wait_state("LATE_BOOKER", 3)
        assert any("someone else booked it" in n["text"] for n in s["phone"]); print("ok late booker told on the phone")
        send("btn1"); s = wait_state("CLAIMED", 3)
        assert s["stats"] == {"released": 1, "claims": 1, "late": 1, "items": 0}, s["stats"]
        assert s["booking"]["status"].startswith("cancelled"), s["booking"]
        print("ok booking stays cancelled:", s["booking"]["status"])
        send("btn2"); wait_state("FREE", 3)                     # walk-in leaves early
        send("object"); time.sleep(4.5)                         # camera: scene changed, nobody in view
        s = get()
        assert s["stats"]["items"] == 1 and s["rooms"]["Z.1.09"].get("item"), s["stats"]
        assert s["rooms"]["Z.1.09"]["state"] == "FREE"          # item never changes the room state
        print("ok item left flagged, room still FREE")
        send("object"); time.sleep(3)
        assert not get()["rooms"]["Z.1.09"].get("item"); print("ok item collected")
        print("E2E PASS")
    finally:
        srv.terminate()
        if sys.platform == "win32":
            subprocess.run(["taskkill", "/IM", "board_emu.exe", "/F"], capture_output=True)


if __name__ == "__main__":
    main()
