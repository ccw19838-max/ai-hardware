"""Record local source revisions separately from any existing checkout. Never called by flashing."""
import os
from pathlib import Path
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
HISTORY = ".miao-history"
FILES = ("CMakeLists.txt", "sdkconfig.defaults", "dependencies.lock",
         "main/CMakeLists.txt", "main/idf_component.yml", "main/*.c", "main/*.h",
         "tests/*.c", "tests/*.py")


def save(root):
    if not shutil.which("git"):
        print("Git unavailable. Source files stay in the project. Installation is independent.")
        return
    # An extracted ZIP may be inside another repository. Leave its index and branches alone.
    env = {k: v for k, v in os.environ.items() if not k.startswith("GIT_")}
    directory = root / HISTORY
    if directory.resolve() != directory or (directory.exists() and not (directory / "HEAD").is_file()):
        raise ValueError(f"Unexpected local history directory: {directory}")
    if not directory.exists():
        subprocess.run(["git", "init", "--bare", "--quiet", HISTORY], cwd=root, env=env, check=True)

    def git(*args):
        return subprocess.check_output(
            ["git", f"--git-dir={HISTORY}", "--work-tree=.", "-c", "core.autocrlf=false",
             "-c", "user.name=Miao Local", "-c", "user.email=miao@localhost", *args],
            cwd=root, env=env, text=True).strip()

    git("add", "-A", "--", *FILES)
    if git("diff", "--cached", "--name-only"):
        git("commit", "--quiet", "--no-gpg-sign", "-m", "Save local Miao source")
    print("Local source:", git("rev-parse", "--short", "HEAD"))


if __name__ == "__main__":
    try:
        save(ROOT)
    except (ValueError, OSError, subprocess.CalledProcessError) as exc:
        sys.exit(f"Local Git save failed. Source files are unchanged. {exc}")
