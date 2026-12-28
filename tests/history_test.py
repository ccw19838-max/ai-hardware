"""Check source history inside an existing working tree without touching the user's Git state."""
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import save_source


class HistoryTest(unittest.TestCase):
    @unittest.skipUnless(shutil.which("git"), "Git unavailable")
    def test_local_only(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp).resolve()
            for item in save_source.FILES:
                path = root / item.replace("*", "example")
                path.parent.mkdir(exist_ok=True)
                path.write_text("one\n")
            (root / "main/secret.bin").write_bytes(b"ignore")
            (root / "main/.env").write_text("PRIVATE=1\n")

            def git(*args):
                return subprocess.check_output(["git", *args], cwd=root, text=True).strip()

            git("init", "-q")
            git("add", "sdkconfig.defaults")
            index = git("ls-files", "--stage")
            history = "--git-dir=" + save_source.HISTORY
            save_source.save(root)
            save_source.save(root)
            self.assertEqual(git(history, "rev-list", "--count", "HEAD"), "1")
            (root / "main/example.c").write_text("two\n")
            save_source.save(root)
            self.assertEqual(git(history, "show", "HEAD:main/example.c"), "two")
            self.assertEqual(git(history, "show", "HEAD^:main/example.c"), "one")
            self.assertEqual(git("ls-files", "--stage"), index)
            self.assertFalse(git(history, "remote"))
            self.assertEqual(set(git(history, "ls-tree", "-r", "--name-only", "HEAD").splitlines()),
                             {item.replace("*", "example") for item in save_source.FILES})

    def test_git_optional(self):
        with patch.object(shutil, "which", return_value=None), patch.object(subprocess, "run") as run:
            save_source.save(Path("."))
            run.assert_not_called()


if __name__ == "__main__":
    unittest.main()
