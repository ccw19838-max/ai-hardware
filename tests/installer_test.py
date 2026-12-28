"""Exercise the shipping installer offline. No USB or device access."""
from contextlib import nullcontext
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import Mock, patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import installer as ins

ID = "00:11:22:33:aa:bb"


class InstallTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.folder = Path(tmp.name)
        self.events, self.commands = [], []
        self.device = ins.Device("fake", "COM1", ID, self.events.append)
        self.meta = {"files": [dict(offset=a, path=f[0]) for a, f in ins.firmware.SEGMENTS.items()]}
        self.verified = 3
        self.fail_write = self.protected = False
        # image_test.py exercises the real manifest and rejects stale and damaged images.
        for p in (patch.object(ins, "execute", self.transport),
                  patch.object(ins, "usb_identity", return_value=ID),
                  patch.object(ins.firmware, "verify", return_value=self.meta)):
            p.start()
            self.addCleanup(p.stop)

    def transport(self, command, stage, report, writing=False):
        self.assertEqual(command[1:10], ["--chip", "esp32s3", "--port", "COM1", "--baud", "921600",
                                        "--connect-attempts", "3", "--after"])
        op, args = command[11], command[12:]
        self.commands.append(op)
        self.assertEqual(command[10], "hard_reset" if op == "verify_flash" else "no_reset")
        self.assertEqual(writing, op == "write_flash")
        log = "MAC: " + ID + "\r\n"
        if op == "flash_id":
            return log + "Chip is ESP32-S3\nEmbedded PSRAM 8MB\nDetected flash size: 16MB\nFlash type set in eFuse: quad"
        if op == "get_security_info":
            flags = "0x0010" if self.protected else "0x00000000"
            return log + f"Flags: {flags} (0)\nSecure Boot: Disabled\nFlash Encryption: Disabled\n"
        self.assertIn(op, ("write_flash", "verify_flash"), "Unexpected access to device contents")
        self.assertEqual(args[:6], ins.KEEP)
        self.assertEqual(args[6::2], ["0x0", "0x8000", "0x10000"])
        self.assertEqual(args[7::2], [str(self.folder / f["path"]) for f in self.meta["files"]])
        if writing and self.fail_write:
            raise ValueError("Disconnected")
        return log if writing else log + "-- verify OK (digest matched)\n" * self.verified

    def test_first_and_repeat_are_direct(self):
        for _ in range(2):
            self.commands.clear()
            ins.install(self.device, self.folder)
            self.assertEqual(self.commands, ["flash_id", "get_security_info", "write_flash", "verify_flash"])
            self.assertIn("DONE 100%", self.events[-1])
            self.assertFalse(list(self.folder.iterdir()))

    def test_failed_write_is_not_retried(self):
        self.fail_write = True
        with self.assertRaisesRegex(ValueError, "Disconnected"):
            ins.install(self.device, self.folder)
        self.assertEqual(self.commands, ["flash_id", "get_security_info", "write_flash"])

    def test_incomplete_verification(self):
        self.verified = 2
        with self.assertRaisesRegex(ValueError, "Incomplete"):
            ins.install(self.device, self.folder)
        self.assertEqual(self.commands.count("write_flash"), 1)
        self.assertFalse(any("DONE" in e for e in self.events))

    def test_wrong_image_before_device_access(self):
        ins.firmware.verify.side_effect = ValueError("Refusing image")
        with self.assertRaisesRegex(ValueError, "Refusing"):
            ins.install(self.device, self.folder)
        self.assertFalse(self.commands)

    def test_image_changed_during_checks(self):
        ins.firmware.verify.side_effect = [self.meta, {"files": []}]
        with self.assertRaisesRegex(ValueError, "image changed"):
            ins.install(self.device, self.folder)
        self.assertEqual(self.commands, ["flash_id", "get_security_info"])

    def test_changed_port_before_writing(self):
        ins.usb_identity.side_effect = [ID, ID, "changed"]
        with self.assertRaisesRegex(ValueError, "USB device changed"):
            ins.install(self.device, self.folder)
        self.assertEqual(self.commands, ["flash_id", "get_security_info"])

    def test_chip_disagrees_with_usb(self):
        with patch.object(ins, "execute", return_value="MAC: 00:11:22:33:44:56\r\n"):
            with self.assertRaisesRegex(ValueError, "identities do not match"):
                ins.install(self.device, self.folder)

    def test_protected_board(self):
        self.protected = True
        with self.assertRaisesRegex(ValueError, "Protected"):
            ins.install(self.device, self.folder)
        self.assertEqual(self.commands, ["flash_id", "get_security_info"])

    @unittest.skipUnless(sys.platform == "win32", "Windows file locking")
    def test_exclusive(self):
        path = self.folder / "lock"
        with ins.exclusive(path):
            with self.assertRaisesRegex(ValueError, "already owns"):
                with ins.exclusive(path):
                    self.fail("Concurrent installation")
        with ins.exclusive(path):
            pass


class InterfaceTest(unittest.TestCase):
    def test_match_usb_parent_by_container(self):
        parent = r"SYSTEM\CurrentControlSet\Enum\USB\VID_303A&PID_1001"
        child = parent + "&MI_00"
        other = "00:11:22:33:44:56"
        nodes = {parent: [other, ID.upper()], child: ["one", "two"]}
        props = {
            child + r"\one\Device Parameters": {"PortName": "COM2"},
            child + r"\two\Device Parameters": {"PortName": "COM1"},
            child + r"\one": {"ContainerID": "A"},
            child + r"\two": {"ContainerID": "B"},
            parent + "\\" + other: {"ContainerID": "A"},
            parent + "\\" + ID.upper(): {"ContainerID": "B"},
        }
        reg = Mock()
        reg.OpenKey.side_effect = lambda root, key: nullcontext(key)
        reg.QueryInfoKey.side_effect = lambda key: (len(nodes.get(key, [])), 1, 0)
        reg.EnumValue.return_value = ("Serial", "COM1", 1)
        reg.EnumKey.side_effect = lambda key, i: nodes[key][i]
        reg.QueryValueEx.side_effect = lambda key, name: (props[key][name], 1)
        with patch.dict(sys.modules, {"winreg": reg}):
            self.assertEqual(ins.usb_identity("COM1"), ID)
            with self.assertRaisesRegex(ValueError, "missing"):
                ins.usb_identity("COM2")
            props[parent + "\\" + other]["ContainerID"] = "B"
            with self.assertRaisesRegex(ValueError, "Ambiguous"):
                ins.usb_identity("COM1")

    def test_redirected_output(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "status.txt"
            report = ins.Progress(path)
            # esptool overwrites its progress using backspaces or carriage returns.
            sample = r"print('4096 (50 %)\b\b\b8192 (100 %)\r', end='')"
            with patch("builtins.print"):
                ins.execute([sys.executable, "-u", "-c", sample], "2/3  Write", report)
            self.assertTrue(path.read_text().strip().endswith("2/3  Write  100%"))


if __name__ == "__main__":
    unittest.main()
