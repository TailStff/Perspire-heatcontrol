import csv
import importlib.util
import io
import http.cookiejar
import json
import os
import ssl
import sqlite3
import subprocess
import tempfile
import threading
import time
import urllib.request
import urllib.error
from pathlib import Path
from unittest.mock import patch

spec = importlib.util.spec_from_file_location("usb_helper", "/test/host/usb-helper.py")
usb = importlib.util.module_from_spec(spec)
spec.loader.exec_module(usb)

base = Path("/run/heat-control-usb")
base.mkdir(mode=0o755, exist_ok=True)
os.chmod(base, 0o755)
os.chown("/data", 10001, 10001)
def new_client():
    return urllib.request.build_opener(urllib.request.ProxyHandler({}),
        urllib.request.HTTPSHandler(context=ssl._create_unverified_context()),
        urllib.request.HTTPCookieProcessor(http.cookiejar.CookieJar()))


opener = new_client()


def api(path, body=None, method=None, client=None):
    headers = {}
    if body is not None:
        headers["Content-Type"] = "application/json"
    request = urllib.request.Request("https://127.0.0.1:4443/api/" + path,
                                     data=json.dumps(body).encode() if body is not None else None, headers=headers, method=method)
    with (client or opener).open(request, timeout=15) as response:
        return json.load(response)


def expect_status(status, fn):
    try:
        fn()
    except urllib.error.HTTPError as error:
        assert error.code == status, error.code
    else:
        raise AssertionError("Expected HTTP " + str(status))


def drop_privileges():
    os.setgroups([])
    os.setgid(10001)
    os.setuid(10001)


with tempfile.TemporaryDirectory() as output:
    def open_export(_):
        directory = os.open(output, os.O_RDONLY | os.O_DIRECTORY)
        fd = os.open("test.csv.part", os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600, dir_fd=directory)
        return directory, fd, "test.csv.part", "test.csv"

    with patch.object(usb, "get_device", return_value={}), patch.object(usb, "open_export", open_export), \
         patch.object(usb, "public_devices", return_value=[{"id": "test", "available": True}]):
        with usb.Server(str(base / "control.sock"), usb.Handler) as server:
            os.chown(base / "control.sock", 0, 10001)
            os.chmod(base / "control.sock", 0o660)
            thread = threading.Thread(target=server.serve_forever, daemon=True)
            thread.start()
            app = subprocess.Popen(["/app/entrypoint.sh"], preexec_fn=drop_privileges)
            try:
                for _ in range(100):
                    try:
                        api("login", {"username": "admin", "password": Path("/data/admin-password").read_text().strip()})
                        break
                    except (OSError, ValueError):
                        if app.poll() is not None:
                            raise RuntimeError("Heat Control stopped")
                        time.sleep(.1)
                else:
                    raise RuntimeError("HTTPS did not start")
                api("lorawan/devices", {"sensorId": "l:a840411e1e5b6cb1", "name": "=Sonde", "profile": "LHT52", "color": "#12ab34", "enabled": True}, "PUT")
                with sqlite3.connect("/data/heat-control.sqlite") as db:
                    db.executemany("INSERT INTO measurements(timestamp_utc,deveui,type,value) VALUES(?,?,?,?)", [
                        ("2026-01-01T00:00:00.000Z", "a840411e1e5b6cb1", "TMP", 21.4),
                        ("2026-01-01T00:00:00.000Z", "a840411e1e5b6cb1", "HR", 40)])
                assert api("usb")["devices"][0]["id"] == "test"
                result = api("usb/export", {"id": "test", "codes": ["TMP"], "devices": ["l:a840411e1e5b6cb1"]}) 
                assert result["file"] == "test.csv"
                with open(Path(output) / "test.csv", encoding="utf-8-sig", newline="") as stream:
                    rows = list(csv.reader(stream, delimiter=";"))
                assert rows[0] == ["timestamp_utc", "sensorId", "sonde", "code", "valeur"], rows
                assert len(rows) == 2 and rows[1][1:4] == ["l:a840411e1e5b6cb1", "'=Sonde", "TMP"] and rows[1][-1] == "21,4", rows
                viewer = new_client()
                expect_status(401, lambda: api("dashboard", client=viewer))
                api("users", {"username": "viewer", "role": "user", "enabled": True,
                              "password": "viewer-password-123", "create": True}, "PUT")
                api("login", {"username": "viewer", "password": "viewer-password-123"}, client=viewer)
                assert api("session", client=viewer)["role"] == "user"
                assert api("dashboard", client=viewer)["devices"][0]["name"] == "=Sonde"
                assert api("dashboard", client=viewer)["devices"][0]["color"] == "#12ab34"
                api("series?code=TMP&from=2026-01-01T00:00:00Z&to=2026-01-02T00:00:00Z&interval=900&aggregation=average", client=viewer)
                expect_status(400, lambda: api("series?code=TMP&hours=24", client=viewer))
                expect_status(403, lambda: api("users", client=viewer))
                expect_status(403, lambda: api("lorawan/settings", client=viewer))
                expect_status(403, lambda: api("lorawan/devices", {"sensorId": "l:0000000000000001"}, "PUT", viewer))
                expect_status(403, lambda: api("settings", client=viewer))
                expect_status(403, lambda: api("history/statistics", client=viewer))
                expect_status(403, lambda: api("usb/export", {"id": "test"}, client=viewer))
                expect_status(400, lambda: api("users/delete", {"username": "admin"}))
                api("users", {"username": "viewer", "role": "user", "enabled": False}, "PUT")
                expect_status(401, lambda: api("session", client=viewer))
                expect_status(401, lambda: api("login", {"username": "viewer", "password": "viewer-password-123"}, client=viewer))
                api("users/delete", {"username": "viewer"})
                assert len(api("users")) == 1
                reset = subprocess.run(["/app/heat-control", "--reset-admin-password"],
                    input=b"new-admin-password-123\n", capture_output=True, preexec_fn=drop_privileges)
                assert reset.returncode == 0, reset.stderr
                app.terminate()
                app.wait(timeout=10)
                app = subprocess.Popen(["/app/entrypoint.sh"], preexec_fn=drop_privileges)
                fresh = new_client()
                for _ in range(100):
                    try:
                        api("login", {"username": "admin", "password": "new-admin-password-123"}, client=fresh)
                        break
                    except (OSError, ValueError):
                        time.sleep(.1)
                else:
                    raise RuntimeError("Password reset failed")
                expect_status(401, lambda: api("session"))
                expect_status(401, lambda: api("login", {"username": "admin",
                    "password": Path("/data/admin-password").read_text().strip()}, client=new_client()))
                print("USB HTTPS integration passed")
            finally:
                app.terminate()
                app.wait(timeout=10)
                server.shutdown()
                thread.join()
