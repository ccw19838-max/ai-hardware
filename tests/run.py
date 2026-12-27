"""Run host-only C tests with an installed desktop compiler. No ESP-IDF or USB."""
from pathlib import Path
import argparse
import os
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--cc", nargs="+", help="C compiler and optional subcommand")
args = parser.parse_args()
cc = args.cc or [os.environ.get("CC") or next((c for c in ("cc", "gcc", "clang") if shutil.which(c)), "cc")]
if not shutil.which(cc[0]):
    parser.exit(2, "Desktop C compiler unavailable. Host tests skipped. You can still build with ESP-IDF.\n")

with tempfile.TemporaryDirectory(prefix="miao-tests-") as out:
    for case, sources in (
        ("touch", []),
        ("input", ["main/paint.c"]),
        ("app", ["main/paint.c", "main/app.c"]),
    ):
        exe = Path(out) / (case + (".exe" if os.name == "nt" else ""))
        subprocess.run(cc + ["-std=c11", "-O1", "-UNDEBUG", "-Wall", "-Wextra", "-Werror=implicit-function-declaration",
                             "-Imain", f"tests/{case}_test.c", *sources, "-lm", "-o", str(exe)],
                       cwd=ROOT, check=True)
        subprocess.run([str(exe)], cwd=ROOT, check=True)
        print(f"PASS: {case}", flush=True)
