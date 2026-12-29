import importlib.util
import json
import os
import socket
import struct
import tempfile
import threading
import time
import unittest
from pathlib import Path
from unittest.mock import patch

spec = importlib.util.spec_from_file_location("usb_helper", Path(__file__).parent.parent / "host/usb-helper.py")
usb = importlib.util.module_from_spec(spec)
spec.loader.exec_module(usb)


class UsbTests(unittest.TestCase):
    def test_device_states(self):
        device = {"fs": "vfat", "blocked": False, "read_only": False, "managed": False, "location": None}
        self.assertEqual(usb.device_state(device, False), "detected")
        self.assertEqual(usb.device_state(dict(device, location="/media/key"), False), "mounted")
        self.assertEqual(usb.device_state(dict(device, location="/run/key", managed=True), False), "managed")
        self.assertEqual(usb.device_state(dict(device, location="/media/key", read_only=True), False), "read_only")
        self.assertEqual(usb.device_state(dict(device, fs="ntfs"), False), "unsupported")
        self.assertEqual(usb.device_state(dict(device, blocked=True), False), "blocked")
        self.assertEqual(usb.device_state(device, True), "busy")

    def test_mount_escaping(self):
        self.assertEqual(usb.unescape_mount(r"/media/USB\040drive"), "/media/USB drive")

    def test_stale_mount_is_not_reused(self):
        usb.MOUNTED["8:1:old"] = "/run/heat-control-usb/mounts/8-1"
        found = {"8:1:new": {"managed": True, "location": usb.MOUNTED["8:1:old"], "blocked": False}}
        try:
            with patch.object(usb, "devices", return_value=found), \
                 patch.object(usb, "command") as command:
                command.return_value.returncode = 1
                result = usb.current_devices()
                self.assertTrue(result["8:1:new"]["blocked"])
                self.assertFalse(result["8:1:new"]["managed"])
        finally:
            usb.MOUNTED.clear()

    def test_stream_and_interruption(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)

            def open_export(_):
                directory = os.open(root, os.O_RDONLY | os.O_DIRECTORY)
                fd = os.open("test.csv.part", os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600, dir_fd=directory)
                return directory, fd, "test.csv.part", "test.csv"

            with patch.object(usb, "get_device", return_value={}), patch.object(usb, "open_export", open_export):
                with usb.Server(str(root / "socket"), usb.Handler) as server:
                    thread = threading.Thread(target=server.serve_forever, daemon=True)
                    thread.start()
                    try:
                        with socket.socket(socket.AF_UNIX) as client:
                            client.connect(str(root / "socket"))
                            with client.makefile("rb") as reader:
                                client.sendall(b'{"action":"export","id":"test"}\n')
                                self.assertTrue(json.loads(reader.readline())["ready"])
                                client.sendall(struct.pack("!I", 4) + b"test" + struct.pack("!I", 0))
                                self.assertEqual(json.loads(reader.readline())["file"], "test.csv")
                        self.assertEqual((root / "test.csv").read_bytes(), b"test")
                        (root / "test.csv").unlink()
                        with socket.socket(socket.AF_UNIX) as client:
                            client.connect(str(root / "socket"))
                            with client.makefile("rb") as reader:
                                client.sendall(b'{"action":"export","id":"test"}\n')
                                self.assertTrue(json.loads(reader.readline())["ready"])
                                client.sendall(struct.pack("!I", 4) + b"test")
                        for _ in range(100):
                            if not (root / "test.csv.part").exists():
                                break
                            time.sleep(.02)
                        self.assertFalse((root / "test.csv.part").exists())
                        self.assertFalse((root / "test.csv").exists())
                    finally:
                        server.shutdown()
                        thread.join()


if __name__ == "__main__":
    unittest.main()
