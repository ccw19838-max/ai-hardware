"""Private implementation of device.ps1. Windows x64, native USB, esptool 4.10.0."""
import argparse
from contextlib import contextmanager
import hashlib
import os
from pathlib import Path
from queue import Empty, Queue
import re
import subprocess
import sys
import threading
import time

import firmware
from firmware import require

BOARD = "Miao-V1.3-N16R8"
TOOL_SHA = "1b914336f5ef6e31ec9eaedb8c3b94db62c288551f145e60a05a06f7c81f1882"
KEEP = ["--flash_mode", "keep", "--flash_freq", "keep", "--flash_size", "keep"]
MAC = r"(?:[0-9a-f]{2}:){5}[0-9a-f]{2}"


def usb_identity(port):
    """Match the live COM interface to exactly one USB Serial/JTAG parent."""
    import winreg as reg

    def children(path):
        with reg.OpenKey(reg.HKEY_LOCAL_MACHINE, path) as key:
            return [reg.EnumKey(key, i) for i in range(reg.QueryInfoKey(key)[0])]

    def prop(path, name):
        try:
            with reg.OpenKey(reg.HKEY_LOCAL_MACHINE, path) as key:
                return reg.QueryValueEx(key, name)[0]
        except FileNotFoundError:
            return None

    with reg.OpenKey(reg.HKEY_LOCAL_MACHINE, r"HARDWARE\DEVICEMAP\SERIALCOMM") as key:
        ports = [reg.EnumValue(key, i)[1] for i in range(reg.QueryInfoKey(key)[1])]
    require(ports.count(port) == 1, "Port missing or busy. Check the direct data cable and port.")
    parent = r"SYSTEM\CurrentControlSet\Enum\USB\VID_303A&PID_1001"
    interface = parent + "&MI_00"
    keys = [interface + "\\" + k for k in children(interface)]
    ids = [prop(k, "ContainerID") for k in keys if prop(k + r"\Device Parameters", "PortName") == port]
    require(len(ids) == 1 and ids[0], "Expected one native USB Serial/JTAG interface.")
    found = [k for k in children(parent) if prop(parent + "\\" + k, "ContainerID") == ids[0]]
    require(len(found) == 1 and re.fullmatch(MAC, found[0], re.I), "Ambiguous USB identity.")
    return found[0].lower()


@contextmanager
def exclusive(path):
    # Windows releases this lock even when the client exits unexpectedly.
    import msvcrt
    with path.open("a+b") as stream:
        stream.seek(0)
        try:
            msvcrt.locking(stream.fileno(), msvcrt.LK_NBLCK, 1)
        except OSError as exc:
            raise ValueError("An installer already owns this device. Read its status instead.") from exc
        yield


class Progress:
    def __init__(self, path):
        self.path = path
        self.start = time.monotonic()

    def __call__(self, message):
        text = f"{time.strftime('%Y-%m-%d %H:%M:%S')}  +{time.monotonic() - self.start:.0f}s  {message}"
        try:
            self.path.write_text(text + "\n", encoding="utf-8")
        except OSError:
            pass  # A status viewer must never interrupt a write.
        try:
            print(text, flush=True)
        except (OSError, UnicodeError):
            pass  # Keep verifying even if a client stops reading stdout.


def execute(command, stage, report, writing=False):
    """Consume esptool's backspaces and carriage returns even with redirected output."""
    chunks = Queue()
    with subprocess.Popen(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT) as proc:
        def pump():
            try:
                for block in iter(lambda: proc.stdout.read1(8192), b""):
                    chunks.put(block)
            finally:
                chunks.put(None)

        threading.Thread(target=pump, daemon=True).start()
        log, bucket = "", -1
        last = shown = time.monotonic()
        while True:
            try:
                chunk = chunks.get(timeout=5)
            except Empty:
                chunk = b""
            if chunk is None:
                break
            now = time.monotonic()
            if chunk:
                last = now
                text = chunk.decode("utf-8", errors="replace")
                values = re.findall(r"\((\d{1,3})\s*%\)", log[-8:] + text)
                log += text
                if values and int(values[-1]) // 10 != bucket:
                    bucket = int(values[-1]) // 10
                    report(f"{stage}  {values[-1]}%")
                    shown = now
            if now - shown >= 10:
                report(f"{stage}  waiting {now - last:.0f}s for output; keep USB connected")
                shown = now
            if not writing and now - last >= 90:
                proc.kill()
                raise ValueError(f"{stage}: no response for 90s. Check USB and close any serial monitor.")
        code = proc.wait()
    if code:
        detail = next((s for s in log.splitlines() if "fatal error" in s.lower()), f"exit {code}")
        raise ValueError(f"{stage}: {re.sub(MAC, '[device]', detail, flags=re.I)[:200]}")
    return log


class Device:
    def __init__(self, tool, port, identity, report):
        self.tool, self.port, self.identity, self.report = tool, port, identity, report

    def run(self, stage, operation, *args, reset=False):
        self.report(stage)
        require(usb_identity(self.port) == self.identity, "USB device changed. Stop.")
        command = [str(self.tool), "--chip", "esp32s3", "--port", self.port, "--baud", "921600",
                   "--connect-attempts", "3", "--after", "hard_reset" if reset else "no_reset",
                   operation, *map(str, args)]
        log = execute(command, stage, self.report, writing=operation == "write_flash")
        ids = re.findall(r"^mac:\s*(" + MAC + r")\s*$", log.lower(), re.M)
        require(ids == [self.identity], f"{stage}: USB and chip identities do not match.")
        return log

    def check(self):
        info = self.run("1/3  Identify ESP32-S3", "flash_id")
        require(all(s in info for s in ("Chip is ESP32-S3", "Embedded PSRAM 8MB",
                                        "Detected flash size: 16MB", "Flash type set in eFuse: quad")),
                "Unexpected chip or storage. Expected S3 N16R8.")
        security = self.run("1/3  Check device protections", "get_security_info")
        require(all(re.search(p, security) for p in (r"Secure Boot:\s+Disabled\b",
                    r"Flash Encryption:\s+Disabled\b", r"Flags:\s+0x0+\s")),
                "Protected or unknown device. No write allowed.")

    def write(self, images):
        self.run("2/3  Write three images, progress per image", "write_flash", *KEEP, *images)

    def verify(self, images):
        stage = "3/3  Verify three images and reset"
        log = self.run(stage, "verify_flash", *KEEP, *images, reset=True)
        require(log.count("digest matched") == 3, "Incomplete device verification. Check before retrying.")


def install(device, image):
    """Validate the local build, program exactly its three segments, then check device digests."""
    meta = firmware.verify(image, for_device=True, quiet=True)
    images = [value for f in meta["files"] for value in (f["offset"], image / f["path"])]
    device.check()
    require(firmware.verify(image, for_device=True, quiet=True) == meta, "Source or image changed. Stop.")
    device.write(images)
    device.verify(images)
    device.report("DONE 100%  Wrote and verified three images. Reset requested.")


def main():
    parser = argparse.ArgumentParser(description=__doc__, allow_abbrev=False)
    parser.add_argument("--write", action="store_true", required=True)
    parser.add_argument("--board", choices=[BOARD], required=True)
    parser.add_argument("--image", type=Path, required=True)
    parser.add_argument("--esptool", type=Path, required=True)
    parser.add_argument("--port", required=True)
    args = parser.parse_args()
    require(sys.platform == "win32" and re.fullmatch(r"COM[1-9]\d*", args.port), "Expected a Windows COM port.")
    require(hashlib.sha256(args.esptool.read_bytes()).hexdigest() == TOOL_SHA, "Use the verified esptool 4.10.0 Windows x64 executable.")
    firmware.verify(args.image, for_device=True, quiet=True)
    identity = usb_identity(args.port)
    home = Path(os.environ["LOCALAPPDATA"]) / "MiaoHardware"
    home.mkdir(parents=True, exist_ok=True)
    with exclusive(home / f"install-{args.port}.lock"):
        report = Progress(home / f"status-{args.port}.txt")
        try:
            install(Device(args.esptool.resolve(), args.port, identity, report), args.image.resolve())
        except Exception as exc:
            report(f"STOP  {exc}")
            raise


if __name__ == "__main__":
    try:
        main()
    except (OSError, KeyError, ValueError, TypeError, AttributeError) as exc:
        sys.exit(f"Stopped: {exc}")
