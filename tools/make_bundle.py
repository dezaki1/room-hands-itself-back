"""Make the zip to upload to the Live Lab PC (File Upload).

    python tools/make_bundle.py      -> dist/door-panel-upload.zip

Contents: install_into_example.py + core/ app/ board/ sources + server/ (M3).
On the lab PC: unzip, then
    python install_into_example.py <path-to-lvgl-demo-app>
"""
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "dist" / "door-panel-upload.zip"


def main():
    OUT.parent.mkdir(exist_ok=True)
    with zipfile.ZipFile(OUT, "w", zipfile.ZIP_DEFLATED) as z:
        z.write(ROOT / "tools" / "install_into_example.py", "door-panel/install_into_example.py")
        z.write(ROOT / "tools" / "install_vision.py", "door-panel/install_vision.py")
        for sub in ("core", "app", "board"):
            for f in sorted((ROOT / "firmware" / sub).glob("*.[ch]")):
                z.write(f, f"door-panel/{sub}/{f.name}")
        server = ROOT / "server"
        if server.exists():
            for f in sorted(server.rglob("*")):
                if f.is_file() and "__pycache__" not in f.parts:
                    z.write(f, f"door-panel/server/{f.relative_to(server).as_posix()}")
        z.write(ROOT / "docs" / "slot-runbook.md", "door-panel/slot-runbook.md")
    print(f"{OUT}  ({OUT.stat().st_size // 1024} KB)")


if __name__ == "__main__":
    main()
