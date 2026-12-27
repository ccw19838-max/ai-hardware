"""Check a built image, then reject bad copies. No device access."""
import json
from pathlib import Path
import shutil
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import firmware


def must_fail(directory, reason, for_device=False):
    try:
        firmware.verify(directory, for_device=for_device)
    except (ValueError, OSError):
        print(f"PASS: rejected {reason}")
    else:
        raise AssertionError("Accepted " + reason)


original = Path(sys.argv[1])
firmware.verify(original)
if b"MIAO_BLANK_APP" in (firmware.ROOT / "main/app.c").read_bytes():
    must_fail(original, "empty app for installation", True)
else:
    firmware.verify(original, for_device=True)
with tempfile.TemporaryDirectory() as tmp:
    image = Path(tmp) / "firmware"
    shutil.copytree(original, image)
    meta = image / "image.json"
    good = meta.read_bytes()
    for field, wrong in (("board", "unknown"), ("source_sha256", "0" * 64), ("project", "other")):
        meta.write_text(json.dumps(dict(json.loads(good), **{field: wrong})), encoding="utf-8")
        must_fail(image, field)
    bad = json.loads(good)
    bad["files"][-1]["offset"] = "0x0"
    meta.write_text(json.dumps(bad), encoding="utf-8")
    must_fail(image, "wrong application address")
    meta.write_bytes(good)
    for name, _ in firmware.SEGMENTS.values():
        path = image / name
        data = path.read_bytes()
        path.write_bytes(data[:-1] + bytes([data[-1] ^ 1]))
        must_fail(image, "corrupt " + name)
        path.write_bytes(data)
    (image / "miao_app.bin").unlink()
    must_fail(image, "missing application")
