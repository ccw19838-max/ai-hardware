"""Build and check a fresh Miao V1.3 image. Nothing here accesses a device."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
SOURCES = ("CMakeLists.txt", "sdkconfig.defaults", "dependencies.lock")
SEGMENTS = {
    "0x0": ("bootloader/bootloader.bin", 0x8000),
    "0x8000": ("partition_table/partition-table.bin", 4096),
    "0x10000": ("miao_app.bin", 0x177000),
}
PARTITION_SHA = "5295e8c42d6fb5f95e4e8a185932c6191d27cfc5078322475347e40e71af815a"
SETTINGS = dict(chip="esp32s3", flash="16MB", mode="dio", psram="octal-8MB",
                backlight=43, reset=3)


def require(condition, message):
    if not condition:
        raise ValueError(message)


def source_id(root):
    """Identify the exact inputs, including new application files and assets."""
    digest = hashlib.sha256()
    # Keep the ID identical on Windows (case-insensitive Path) and Linux.
    paths = [root / name for name in SOURCES]
    paths += sorted((root / "main").rglob("*"), key=lambda p: p.relative_to(root).as_posix())
    for path in paths:
        require(not path.is_symlink(), f"Unexpected symlink: {path}")
        if not path.is_dir():
            digest.update(path.relative_to(root).as_posix().encode() + b"\0")
            digest.update(hashlib.sha256(path.read_bytes()).digest())
    return digest.hexdigest()


def version(source):
    return "1.0.0-" + source[:16]


def check_environment():
    require(os.environ.get("IDF_PATH"), "Activate ESP-IDF v5.5.3 first.")
    tools = Path(os.environ["IDF_PATH"]) / "tools"
    idf = [sys.executable, str(tools / "idf.py")]
    result = subprocess.run(idf + ["--version"], capture_output=True, text=True, check=False)
    require(result.returncode == 0 and "ESP-IDF v5.5.3" in result.stdout.splitlines(),
            "A working ESP-IDF v5.5.3 is required.\n" + result.stdout + result.stderr)
    subprocess.run([sys.executable, str(tools / "idf_tools.py"), "check-python-dependencies"], check=True)
    for tool in ("cmake", "ninja", "xtensa-esp32s3-elf-gcc"):
        require(shutil.which(tool), f"Missing {tool}. Activate the ESP32-S3 toolchain.")
        subprocess.run([tool, "--version"], check=True, stdout=subprocess.DEVNULL)
    print("OK: ESP-IDF v5.5.3, Python dependencies, CMake, Ninja, ESP32-S3 compiler", flush=True)
    return idf


def manifest(directory, source):
    files = []
    for address, (name, limit) in SEGMENTS.items():
        path = directory / name
        require(not path.is_symlink() and directory.resolve() in path.resolve().parents,
                f"Unexpected file location: {name}")
        require(32 <= path.stat().st_size <= limit, f"Wrong size: {name}")
        data = path.read_bytes()
        sha = hashlib.sha256(data).hexdigest()
        if address == "0x8000":
            require(sha == PARTITION_SHA, "Unexpected single-app partition table.")
        else:
            require(data[0] == 0xe9 and data[2:4] == b"\x02\x4f" and data[12:14] == b"\x09\x00",
                    f"Expected S3 DIO 16 MB 80 MHz: {name}")
            if address == "0x10000":
                require(data[80:112].rstrip(b"\0") == b"miao_app" and
                        data[48:80].rstrip(b"\0") == version(source).encode() and
                        b"Miao V1.3 N16R8, BL=43" in data,
                        "Wrong board, app, or source version.")
        files.append(dict(offset=address, path=name, sha256=sha))
    return dict(project="miao_app", board="miao-v1.3", version=version(source),
                source_sha256=source, settings=SETTINGS, files=files)


def verify(directory, for_device=False, *, quiet=False):
    meta = json.loads((directory / "image.json").read_text(encoding="utf-8"))
    source = source_id(ROOT)
    require(meta == manifest(directory, source), "Wrong manifest, file digest or stale source.")
    if for_device:
        require(b"MIAO_BLANK_APP" not in (ROOT / "main/app.c").read_bytes(),
                "Refusing to install the empty application.")
    if not quiet:
        print(f"OK: Miao V1.3 / {version(source)} / three segments verified / no USB")
    return meta


def build(work_root, china=False):
    idf = check_environment()
    require(re.fullmatch(r"[!-~]+", str(work_root.resolve())) is not None,
            "Choose a short ASCII work directory without spaces.")
    require((ROOT / "main").resolve() not in [work_root.resolve(), *work_root.resolve().parents],
            "Keep build outputs outside main/.")
    work_root.mkdir(parents=True, exist_ok=True)
    out = Path(tempfile.mkdtemp(prefix="miao-", dir=work_root.resolve()))
    print(f"Isolated build: {out}", flush=True)
    source = source_id(ROOT)
    for filename in SOURCES:
        shutil.copyfile(ROOT / filename, out / filename)
    shutil.copytree(ROOT / "main", out / "main")
    require(source_id(out) == source, "Source changed during copy. Rebuild.")
    env = dict(os.environ, IDF_TARGET="esp32s3", PYTHONUTF8="1")
    for key in ("SDKCONFIG", "SDKCONFIG_DEFAULTS"):
        env.pop(key, None)
    if china:
        env["IDF_COMPONENT_STORAGE_URL"] = "https://components-file.espressif.cn"
    subprocess.run(idf + ["-B", "build", "-DMIAO_SOURCE_ID=" + source[:16], "build"],
                   cwd=out, env=env, check=True)
    require(source_id(out) == source, "Locked dependencies or sources changed while building.")
    built = out / "build"
    flash = json.loads((built / "flasher_args.json").read_text(encoding="utf-8"))
    require(flash["flash_files"] == {key: item[0] for key, item in SEGMENTS.items()},
            "Unexpected flash offsets or files.")
    result = out / "firmware"
    result.mkdir()
    for name, _ in SEGMENTS.values():
        (result / name).parent.mkdir(exist_ok=True, parents=True)
        shutil.copyfile(built / name, result / name)
    info = manifest(result, source)
    (result / "image.json").write_text(json.dumps(info, indent=2) + "\n", encoding="utf-8")
    verify(result)
    print(result)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="action", required=True)
    commands.add_parser("check")
    compile_cmd = commands.add_parser("build")
    compile_cmd.add_argument("--work-root", type=Path, default=ROOT / "tmp")
    compile_cmd.add_argument("--china", action="store_true")
    check = commands.add_parser("verify")
    check.add_argument("directory", type=Path)
    check.add_argument("--for-device", action="store_true", help="Also reject the empty template.")
    args = parser.parse_args()
    if args.action == "check":
        check_environment()
    elif args.action == "build":
        build(args.work_root, args.china)
    else:
        verify(args.directory, args.for_device)


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, KeyError, subprocess.CalledProcessError) as exc:
        sys.exit(f"Stopped: {exc}")
