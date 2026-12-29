#!/usr/bin/env python3
# Managed by Heat Control. Runs on the Dragino host, outside the container.
import errno
import json
import os
import re
import socket
import socketserver
import stat
import struct
import subprocess
import threading
import uuid
from datetime import datetime, timezone
from pathlib import Path

BASE = Path("/run/heat-control-usb")
SYS = Path("/sys/class/block")
SOCKET = BASE / "control.sock"
MOUNTS = BASE / "mounts"
ALLOWED_FS = {"vfat", "exfat", "ext2", "ext3", "ext4"}
LOCK = threading.Lock()
ACTIVE = set()
MOUNTED = {}


def command(args, timeout=15):
    return subprocess.run(args, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                          text=True, timeout=timeout, check=False)


def usb_parent(path):
    for parent in (path, *path.parents):
        subsystem = parent / "subsystem"
        if subsystem.is_symlink() and subsystem.resolve().name == "usb":
            return True
    return False


def unescape_mount(value):
    return re.sub(r"\\([0-7]{3})", lambda m: chr(int(m.group(1), 8)), value)


def mount_table():
    mounts = {}
    with open("/proc/self/mountinfo", encoding="utf-8") as stream:
        for line in stream:
            fields = line.split()
            if len(fields) >= 6:
                separator = fields.index("-") if "-" in fields else -1
                super_options = fields[separator + 3].split(",") if separator >= 0 and len(fields) > separator + 3 else []
                read_only = "ro" in fields[5].split(",") or "ro" in super_options
                mounts.setdefault(fields[2], []).append(
                    (unescape_mount(fields[4]), unescape_mount(fields[3]), read_only))
    return mounts


def devices():
    result = {}
    mounts = mount_table()
    for entry in SYS.iterdir():
        try:
            real = entry.resolve(strict=True)
            if not usb_parent(real):
                continue
            partition = (entry / "partition").exists()
            if not partition and any((child / "partition").exists() for child in real.iterdir()):
                continue
            if not re.fullmatch(r"[A-Za-z0-9_.!-]+", entry.name):
                continue
            major_minor = (entry / "dev").read_text().strip()
            node = Path("/dev") / entry.name
            info = node.stat()
            if not stat.S_ISBLK(info.st_mode) or major_minor != f"{os.major(info.st_rdev)}:{os.minor(info.st_rdev)}":
                continue
            disk = real.parent if partition else real
            seq = disk / "diskseq"
            generation = seq.read_text().strip() if seq.exists() else str(real.stat().st_ino)
            ident = f"{major_minor}:{generation}"
            fs = command(["blkid", "-p", "-s", "TYPE", "-o", "value", str(node)], 4).stdout.strip()
            label = command(["blkid", "-p", "-s", "LABEL", "-o", "value", str(node)], 4).stdout.strip()
            locations = mounts.get(major_minor, [])
            own = str(MOUNTS / major_minor.replace(":", "-"))
            mount = next(((p, ro) for p, root, ro in locations if root == "/" and
                          (p == own or p.startswith(("/media/", "/mnt/", "/run/media/")))), None)
            location = mount[0] if mount else None
            blocked = bool(locations) and location is None
            result[ident] = {"node": str(node), "dev": major_minor, "fs": fs,
                             "label": label or entry.name, "location": location,
                             "managed": location == own, "blocked": blocked,
                             "read_only": bool(mount and mount[1])}
        except (OSError, subprocess.SubprocessError):
            continue
    return result


def device_state(device, busy):
    if busy:
        return "busy"
    if device["blocked"]:
        return "blocked"
    if device["fs"] not in ALLOWED_FS:
        return "unsupported"
    if device["read_only"]:
        return "read_only"
    if device["managed"]:
        return "managed"
    if device["location"]:
        return "mounted"
    return "detected"


def public_devices():
    with LOCK:
        found = current_devices()
        return [{"id": key, "label": d["label"], "device": Path(d["node"]).name, "filesystem": d["fs"],
                 "mounted": bool(d["location"]), "managed": d["managed"],
                 "state": device_state(d, key in ACTIVE),
                 "available": d["fs"] in ALLOWED_FS and not d["blocked"] and not d["read_only"],
                 "busy": key in ACTIVE}
                for key, d in found.items()]


def get_device(ident):
    found = current_devices()
    if not isinstance(ident, str) or ident not in found:
        raise ValueError("Clé USB absente ou remplacée.")
    return dict(found[ident], id=ident)


def current_devices():
    # Called with LOCK held. Only unmount paths created by this helper.
    found = devices()
    changed = False
    for ident, location in list(MOUNTED.items()):
        if ident in ACTIVE:
            continue
        if ident not in found or found[ident]["location"] != location:
            if command(["umount", "--", location]).returncode == 0:
                del MOUNTED[ident]
                changed = True
    if changed:
        found = devices()
    for ident, device in found.items():
        if device["managed"] and MOUNTED.get(ident) != device["location"]:
            device["blocked"] = True
            device["managed"] = False
    return found


def mount_device(device):
    if device["fs"] not in ALLOWED_FS or device["blocked"] or device["read_only"]:
        raise ValueError("Clé indisponible, en lecture seule ou format non pris en charge.")
    if device["location"]:
        return device["location"]
    target = MOUNTS / device["dev"].replace(":", "-")
    target.mkdir(mode=0o700, parents=True, exist_ok=True)
    if target.is_symlink():
        raise ValueError("Point de montage invalide.")
    mounted = command(["mount", "-t", device["fs"], "-o", "rw,nosuid,nodev,noexec",
                       "--", device["node"], str(target)])
    if mounted.returncode:
        raise ValueError("Montage impossible. Vérifiez la clé et son système de fichiers.")
    if not any(p == str(target) and not ro for p, _, ro in mount_table().get(device["dev"], [])):
        command(["umount", "--", str(target)])
        raise ValueError("Le montage USB n’a pas pu être vérifié.")
    MOUNTED[device["id"]] = str(target)
    return str(target)


def open_export(device):
    location = mount_device(device)
    root = os.open(location, os.O_RDONLY | os.O_DIRECTORY | os.O_NOFOLLOW)
    try:
        info = os.fstat(root)
        if f"{os.major(info.st_dev)}:{os.minor(info.st_dev)}" != device["dev"]:
            raise ValueError("Le périphérique monté a changé.")
        try:
            os.mkdir("heat-control-exports", mode=0o700, dir_fd=root)
        except FileExistsError:
            pass
        directory = os.open("heat-control-exports", os.O_RDONLY | os.O_DIRECTORY | os.O_NOFOLLOW, dir_fd=root)
    finally:
        os.close(root)
    name = "heat-control-" + datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%SZ") + "-" + uuid.uuid4().hex + ".csv"
    partial = name + ".part"
    try:
        fd = os.open(partial, os.O_WRONLY | os.O_CREAT | os.O_EXCL | os.O_NOFOLLOW, 0o600, dir_fd=directory)
    except Exception:
        os.close(directory)
        raise
    return directory, fd, partial, name


def read_exact(stream, size):
    data = stream.read(size)
    if len(data) != size:
        raise ValueError("Export interrompu.")
    return data


def reply(stream, body):
    stream.write(json.dumps(body, ensure_ascii=False).encode("utf-8") + b"\n")
    stream.flush()


def export(stream, ident):
    with LOCK:
        if ident in ACTIVE:
            raise ValueError("Un export est déjà en cours sur cette clé.")
        device = get_device(ident)
        directory, fd, partial, name = open_export(device)
        ACTIVE.add(ident)
    complete = False
    try:
        with os.fdopen(fd, "wb") as output:
            reply(stream, {"ok": True, "ready": True})
            while True:
                size = struct.unpack("!I", read_exact(stream, 4))[0]
                if size == 0:
                    break
                if size > 65536:
                    raise ValueError("Bloc d’export invalide.")
                output.write(read_exact(stream, size))
            output.flush()
            os.fsync(output.fileno())
        # UUID names avoid replacing an existing export.
        try:
            os.stat(name, dir_fd=directory, follow_symlinks=False)
            raise ValueError("Un fichier porte déjà ce nom.")
        except FileNotFoundError:
            pass
        os.rename(partial, name, src_dir_fd=directory, dst_dir_fd=directory)
        complete = True
        try:
            os.fsync(directory)
        except OSError as exc:
            if exc.errno not in (errno.EINVAL, errno.ENOTSUP):
                raise
        reply(stream, {"ok": True, "file": name})
    finally:
        if not complete:
            try:
                os.unlink(partial, dir_fd=directory)
            except OSError:
                pass
        os.close(directory)
        with LOCK:
            ACTIVE.discard(ident)


class Handler(socketserver.StreamRequestHandler):
    def handle(self):
        self.connection.settimeout(120)
        try:
            _, uid, _ = struct.unpack("3i", self.connection.getsockopt(socket.SOL_SOCKET, socket.SO_PEERCRED, 12))
            if uid not in (0, 10001):
                raise ValueError("Accès refusé.")
            line = self.rfile.readline(65537)
            if len(line) > 65536 or not line.endswith(b"\n"):
                raise ValueError("Requête invalide.")
            request = json.loads(line)
            action, ident = request.get("action"), request.get("id")
            if action == "list":
                reply(self.wfile, {"ok": True, "devices": public_devices()})
            elif action == "export" and isinstance(ident, str):
                export(self, ident)
            elif action == "eject" and isinstance(ident, str):
                with LOCK:
                    if ident in ACTIVE:
                        raise ValueError("Export en cours.")
                    device = get_device(ident)
                    if not device["managed"]:
                        raise ValueError("Cette clé n’est pas montée par Heat Control.")
                    if command(["umount", "--", device["location"]]).returncode:
                        raise ValueError("Éjection impossible. La clé est peut-être occupée.")
                    MOUNTED.pop(ident, None)
                reply(self.wfile, {"ok": True})
            else:
                raise ValueError("Action invalide.")
        except (OSError, ValueError, TypeError, KeyError, subprocess.SubprocessError) as exc:
            try:
                reply(self.wfile, {"ok": False, "error": str(exc)})
            except OSError:
                pass

    def read(self, size):
        return self.rfile.read(size)

    def write(self, data):
        return self.wfile.write(data)

    def flush(self):
        self.wfile.flush()


class Server(socketserver.ThreadingUnixStreamServer):
    daemon_threads = True


def reap_loop():
    while True:
        threading.Event().wait(10)
        try:
            with LOCK:
                if MOUNTED:
                    current_devices()
        except (OSError, subprocess.SubprocessError):
            pass


def main():
    BASE.mkdir(mode=0o755, parents=True, exist_ok=True)
    os.chmod(BASE, 0o755)
    MOUNTS.mkdir(mode=0o700, exist_ok=True)
    # Clean up mounts left by a previous instance before accepting requests.
    for locations in mount_table().values():
        for location, _, _ in locations:
            if re.fullmatch(re.escape(str(MOUNTS)) + r"/[0-9]+-[0-9]+", location):
                if command(["umount", "--", location]).returncode:
                    raise RuntimeError("Impossible de démonter un ancien montage USB.")
    if SOCKET.exists():
        if not stat.S_ISSOCK(SOCKET.lstat().st_mode):
            raise RuntimeError("Le chemin du socket existe déjà.")
        SOCKET.unlink()
    with Server(str(SOCKET), Handler) as server:
        os.chown(SOCKET, 0, 10001)
        os.chmod(SOCKET, 0o660)
        threading.Thread(target=reap_loop, daemon=True).start()
        server.serve_forever()


if __name__ == "__main__":
    main()
