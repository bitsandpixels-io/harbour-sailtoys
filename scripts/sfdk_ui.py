#!/usr/bin/env python3
"""Remote UI control CLI and Python helper for Sailfish OS SFDK emulator."""

import argparse
import datetime
import json
import os
import re
import shlex
import shutil
import subprocess
import sys
import time
from pathlib import Path
from typing import Dict, List, Optional, Tuple


ROOT_DIR = Path(__file__).resolve().parent.parent
APP_NAME = os.environ.get("APP_NAME", "harbour-sailtoys")
APP_BIN = f"/usr/bin/{APP_NAME}"
APP_DESKTOP = f"/usr/share/applications/{APP_NAME}.desktop"
REMOTE_SOCK = "/run/sfdk-ui-input.sock"

INPUTD_SOURCE = r'''#!/usr/bin/env python3
import fcntl
import grp
import json
import os
import signal
import socket
import struct
import time

SOCK_PATH = "/run/sfdk-ui-input.sock"
ENV_GLOB = "/var/lib/environment/compositor"

UI_SET_EVBIT = 0x40045564
UI_SET_KEYBIT = 0x40045565
UI_SET_ABSBIT = 0x40045567
UI_SET_PROPBIT = 0x4004556e
UI_DEV_CREATE = 0x5501
UI_DEV_DESTROY = 0x5502

INPUT_PROP_DIRECT = 0x01
EV_SYN = 0x00
EV_KEY = 0x01
EV_ABS = 0x03

SYN_REPORT = 0
BTN_TOUCH = 0x14a
ABS_X = 0x00
ABS_Y = 0x01
ABS_MT_SLOT = 0x2f
ABS_MT_TOUCH_MAJOR = 0x30
ABS_MT_POSITION_X = 0x35
ABS_MT_POSITION_Y = 0x36
ABS_MT_TRACKING_ID = 0x39

KEY_ESC = 1
KEY_1 = 2
KEY_2 = 3
KEY_3 = 4
KEY_4 = 5
KEY_5 = 6
KEY_6 = 7
KEY_7 = 8
KEY_8 = 9
KEY_9 = 10
KEY_0 = 11
KEY_MINUS = 12
KEY_EQUAL = 13
KEY_BACKSPACE = 14
KEY_TAB = 15
KEY_Q = 16
KEY_W = 17
KEY_E = 18
KEY_R = 19
KEY_T = 20
KEY_Y = 21
KEY_U = 22
KEY_I = 23
KEY_O = 24
KEY_P = 25
KEY_LEFTBRACE = 26
KEY_RIGHTBRACE = 27
KEY_ENTER = 28
KEY_LEFTCTRL = 29
KEY_A = 30
KEY_S = 31
KEY_D = 32
KEY_F = 33
KEY_G = 34
KEY_H = 35
KEY_J = 36
KEY_K = 37
KEY_L = 38
KEY_SEMICOLON = 39
KEY_APOSTROPHE = 40
KEY_GRAVE = 41
KEY_LEFTSHIFT = 42
KEY_BACKSLASH = 43
KEY_Z = 44
KEY_X = 45
KEY_C = 46
KEY_V = 47
KEY_B = 48
KEY_N = 49
KEY_M = 50
KEY_COMMA = 51
KEY_DOT = 52
KEY_SLASH = 53
KEY_LEFTALT = 56
KEY_SPACE = 57
KEY_HOME = 102
KEY_UP = 103
KEY_PAGEUP = 104
KEY_LEFT = 105
KEY_RIGHT = 106
KEY_END = 107
KEY_DOWN = 108
KEY_PAGEDOWN = 109
KEY_DELETE = 111
KEY_VOLUMEDOWN = 114
KEY_VOLUMEUP = 115
KEY_POWER = 116

CHAR_MAP = {
    "a": (KEY_A, False), "b": (KEY_B, False), "c": (KEY_C, False),
    "d": (KEY_D, False), "e": (KEY_E, False), "f": (KEY_F, False),
    "g": (KEY_G, False), "h": (KEY_H, False), "i": (KEY_I, False),
    "j": (KEY_J, False), "k": (KEY_K, False), "l": (KEY_L, False),
    "m": (KEY_M, False), "n": (KEY_N, False), "o": (KEY_O, False),
    "p": (KEY_P, False), "q": (KEY_Q, False), "r": (KEY_R, False),
    "s": (KEY_S, False), "t": (KEY_T, False), "u": (KEY_U, False),
    "v": (KEY_V, False), "w": (KEY_W, False), "x": (KEY_X, False),
    "y": (KEY_Y, False), "z": (KEY_Z, False),
    "A": (KEY_A, True), "B": (KEY_B, True), "C": (KEY_C, True),
    "D": (KEY_D, True), "E": (KEY_E, True), "F": (KEY_F, True),
    "G": (KEY_G, True), "H": (KEY_H, True), "I": (KEY_I, True),
    "J": (KEY_J, True), "K": (KEY_K, True), "L": (KEY_L, True),
    "M": (KEY_M, True), "N": (KEY_N, True), "O": (KEY_O, True),
    "P": (KEY_P, True), "Q": (KEY_Q, True), "R": (KEY_R, True),
    "S": (KEY_S, True), "T": (KEY_T, True), "U": (KEY_U, True),
    "V": (KEY_V, True), "W": (KEY_W, True), "X": (KEY_X, True),
    "Y": (KEY_Y, True), "Z": (KEY_Z, True),
    "1": (KEY_1, False), "2": (KEY_2, False), "3": (KEY_3, False),
    "4": (KEY_4, False), "5": (KEY_5, False), "6": (KEY_6, False),
    "7": (KEY_7, False), "8": (KEY_8, False), "9": (KEY_9, False),
    "0": (KEY_0, False),
    "!": (KEY_1, True), "@": (KEY_2, True), "#": (KEY_3, True),
    "$": (KEY_4, True), "%": (KEY_5, True), "^": (KEY_6, True),
    "&": (KEY_7, True), "*": (KEY_8, True), "(": (KEY_9, True),
    ")": (KEY_0, True),
    "-": (KEY_MINUS, False), "_": (KEY_MINUS, True),
    "=": (KEY_EQUAL, False), "+": (KEY_EQUAL, True),
    "[": (KEY_LEFTBRACE, False), "{": (KEY_LEFTBRACE, True),
    "]": (KEY_RIGHTBRACE, False), "}": (KEY_RIGHTBRACE, True),
    "\\": (KEY_BACKSLASH, False), "|": (KEY_BACKSLASH, True),
    ";": (KEY_SEMICOLON, False), ":": (KEY_SEMICOLON, True),
    "'": (KEY_APOSTROPHE, False), "\"": (KEY_APOSTROPHE, True),
    "`": (KEY_GRAVE, False), "~": (KEY_GRAVE, True),
    ",": (KEY_COMMA, False), "<": (KEY_COMMA, True),
    ".": (KEY_DOT, False), ">": (KEY_DOT, True),
    "/": (KEY_SLASH, False), "?": (KEY_SLASH, True),
    " ": (KEY_SPACE, False), "\n": (KEY_ENTER, False), "\t": (KEY_TAB, False),
}

KEY_NAMES = {
    "esc": KEY_ESC, "escape": KEY_ESC,
    "enter": KEY_ENTER, "return": KEY_ENTER,
    "backspace": KEY_BACKSPACE, "bs": KEY_BACKSPACE,
    "tab": KEY_TAB, "space": KEY_SPACE,
    "up": KEY_UP, "down": KEY_DOWN, "left": KEY_LEFT, "right": KEY_RIGHT,
    "home": KEY_HOME, "end": KEY_END,
    "pageup": KEY_PAGEUP, "pagedown": KEY_PAGEDOWN,
    "delete": KEY_DELETE, "del": KEY_DELETE,
    "ctrl": KEY_LEFTCTRL, "shift": KEY_LEFTSHIFT, "alt": KEY_LEFTALT,
    "power": KEY_POWER, "volumeup": KEY_VOLUMEUP, "volup": KEY_VOLUMEUP,
    "volumedown": KEY_VOLUMEDOWN, "voldown": KEY_VOLUMEDOWN,
}
for ch, (kc, sh) in CHAR_MAP.items():
    if not sh and ch.isalnum():
        KEY_NAMES[ch] = kc


def read_display_geometry():
    w, h, scale = 1032, 2272, 2
    if os.path.isdir(ENV_GLOB):
        for fn in sorted(os.listdir(ENV_GLOB)):
            if not fn.endswith(".conf"):
                continue
            with open(os.path.join(ENV_GLOB, fn), "r", encoding="utf-8", errors="ignore") as f:
                for line in f:
                    line = line.strip()
                    if line.startswith("QT_QPA_EGLFS_WIDTH="):
                        w = int(line.split("=", 1)[1])
                    elif line.startswith("QT_QPA_EGLFS_HEIGHT="):
                        h = int(line.split("=", 1)[1])
                    elif line.startswith("QT_QPA_EGLFS_SCALE="):
                        scale = int(float(line.split("=", 1)[1]))
    return w, h, scale


def emit_event(fd, ev_type, code, val):
    t = time.time()
    sec = int(t)
    usec = int((t - sec) * 1_000_000)
    os.write(fd, struct.pack("IIHHi", sec, usec, ev_type, code, val))


def syn(fd):
    emit_event(fd, EV_SYN, SYN_REPORT, 0)


class VirtualDevices:
    def __init__(self, width, height):
        self.width = width
        self.height = height
        self.tracking_id = 1
        self.touch_fd = self._create_touch(width, height)
        self.kbd_fd = self._create_keyboard()

    def _create_touch(self, width, height):
        fd = os.open("/dev/uinput", os.O_WRONLY | os.O_NONBLOCK)
        for ev in (EV_SYN, EV_KEY, EV_ABS):
            fcntl.ioctl(fd, UI_SET_EVBIT, ev)
        fcntl.ioctl(fd, UI_SET_KEYBIT, BTN_TOUCH)
        fcntl.ioctl(fd, UI_SET_PROPBIT, INPUT_PROP_DIRECT)
        for axis in (ABS_X, ABS_Y, ABS_MT_SLOT, ABS_MT_TOUCH_MAJOR,
                     ABS_MT_POSITION_X, ABS_MT_POSITION_Y, ABS_MT_TRACKING_ID):
            fcntl.ioctl(fd, UI_SET_ABSBIT, axis)

        absmin = [0] * 64
        absmax = [0] * 64
        absfuzz = [0] * 64
        absflat = [0] * 64
        absmax[ABS_X] = width - 1
        absmax[ABS_Y] = height - 1
        absmax[ABS_MT_POSITION_X] = width - 1
        absmax[ABS_MT_POSITION_Y] = height - 1
        absmax[ABS_MT_SLOT] = 9
        absmax[ABS_MT_TOUCH_MAJOR] = 255
        absmax[ABS_MT_TRACKING_ID] = 65535

        uud = struct.pack(
            "80sHHHHI64i64i64i64i",
            b"Sailfish Remote Touch",
            0x03, 0x1234, 0x5678, 1, 0,
            *(absmax + absmin + absfuzz + absflat)
        )
        os.write(fd, uud)
        fcntl.ioctl(fd, UI_DEV_CREATE)
        return fd

    def _create_keyboard(self):
        fd = os.open("/dev/uinput", os.O_WRONLY | os.O_NONBLOCK)
        fcntl.ioctl(fd, UI_SET_EVBIT, EV_SYN)
        fcntl.ioctl(fd, UI_SET_EVBIT, EV_KEY)
        keys = set(KEY_NAMES.values()) | {kc for kc, _ in CHAR_MAP.values()} | {
            KEY_LEFTSHIFT, KEY_LEFTCTRL, KEY_LEFTALT
        }
        for kc in sorted(keys):
            fcntl.ioctl(fd, UI_SET_KEYBIT, kc)

        zeros = [0] * (64 * 4)
        uud = struct.pack(
            "80sHHHHI64i64i64i64i",
            b"Sailfish Remote Keyboard",
            0x03, 0x1234, 0x5679, 1, 0,
            *zeros
        )
        os.write(fd, uud)
        fcntl.ioctl(fd, UI_DEV_CREATE)
        return fd

    def close(self):
        for fd in (self.touch_fd, self.kbd_fd):
            try:
                fcntl.ioctl(fd, UI_DEV_DESTROY)
            except OSError:
                pass
            try:
                os.close(fd)
            except OSError:
                pass

    def _clamp(self, x, y):
        return max(0, min(self.width - 1, int(round(x)))), max(0, min(self.height - 1, int(round(y))))

    def tap(self, x, y, duration_ms=50):
        x, y = self._clamp(x, y)
        tid = self.tracking_id
        self.tracking_id = (self.tracking_id % 60000) + 1
        emit_event(self.touch_fd, EV_ABS, ABS_MT_SLOT, 0)
        emit_event(self.touch_fd, EV_ABS, ABS_MT_TRACKING_ID, tid)
        emit_event(self.touch_fd, EV_ABS, ABS_MT_POSITION_X, x)
        emit_event(self.touch_fd, EV_ABS, ABS_MT_POSITION_Y, y)
        emit_event(self.touch_fd, EV_ABS, ABS_MT_TOUCH_MAJOR, 10)
        emit_event(self.touch_fd, EV_ABS, ABS_X, x)
        emit_event(self.touch_fd, EV_ABS, ABS_Y, y)
        emit_event(self.touch_fd, EV_KEY, BTN_TOUCH, 1)
        syn(self.touch_fd)
        time.sleep(max(10, duration_ms) / 1000.0)
        emit_event(self.touch_fd, EV_ABS, ABS_MT_TRACKING_ID, -1)
        emit_event(self.touch_fd, EV_KEY, BTN_TOUCH, 0)
        syn(self.touch_fd)

    def swipe(self, x1, y1, x2, y2, duration_ms=300, steps=24):
        x1, y1 = self._clamp(x1, y1)
        x2, y2 = self._clamp(x2, y2)
        steps = max(2, int(steps))
        step_sleep = max(0.005, (duration_ms / 1000.0) / steps)
        tid = self.tracking_id
        self.tracking_id = (self.tracking_id % 60000) + 1

        emit_event(self.touch_fd, EV_ABS, ABS_MT_SLOT, 0)
        emit_event(self.touch_fd, EV_ABS, ABS_MT_TRACKING_ID, tid)
        emit_event(self.touch_fd, EV_ABS, ABS_MT_POSITION_X, x1)
        emit_event(self.touch_fd, EV_ABS, ABS_MT_POSITION_Y, y1)
        emit_event(self.touch_fd, EV_ABS, ABS_MT_TOUCH_MAJOR, 10)
        emit_event(self.touch_fd, EV_ABS, ABS_X, x1)
        emit_event(self.touch_fd, EV_ABS, ABS_Y, y1)
        emit_event(self.touch_fd, EV_KEY, BTN_TOUCH, 1)
        syn(self.touch_fd)

        for i in range(1, steps + 1):
            cx = int(round(x1 + (x2 - x1) * i / steps))
            cy = int(round(y1 + (y2 - y1) * i / steps))
            emit_event(self.touch_fd, EV_ABS, ABS_MT_POSITION_X, cx)
            emit_event(self.touch_fd, EV_ABS, ABS_MT_POSITION_Y, cy)
            emit_event(self.touch_fd, EV_ABS, ABS_X, cx)
            emit_event(self.touch_fd, EV_ABS, ABS_Y, cy)
            syn(self.touch_fd)
            if i < steps:
                time.sleep(step_sleep)

        emit_event(self.touch_fd, EV_ABS, ABS_MT_TRACKING_ID, -1)
        emit_event(self.touch_fd, EV_KEY, BTN_TOUCH, 0)
        syn(self.touch_fd)

    def send_key_combo(self, combo):
        parts = [p.strip().lower() for p in combo.split("+") if p.strip()]
        codes = []
        for p in parts:
            if p not in KEY_NAMES:
                raise ValueError(f"Unknown key: {p}")
            codes.append(KEY_NAMES[p])
        for kc in codes:
            emit_event(self.kbd_fd, EV_KEY, kc, 1)
            syn(self.kbd_fd)
            time.sleep(0.01)
        time.sleep(0.03)
        for kc in reversed(codes):
            emit_event(self.kbd_fd, EV_KEY, kc, 0)
            syn(self.kbd_fd)
            time.sleep(0.01)

    def type_text(self, text, delay_ms=12):
        delay_s = max(0.004, delay_ms / 1000.0)
        for ch in text:
            if ch not in CHAR_MAP:
                raise ValueError(f"Unsupported character: {repr(ch)}")
            kc, shift = CHAR_MAP[ch]
            if shift:
                emit_event(self.kbd_fd, EV_KEY, KEY_LEFTSHIFT, 1)
                syn(self.kbd_fd)
                time.sleep(0.005)
            emit_event(self.kbd_fd, EV_KEY, kc, 1)
            syn(self.kbd_fd)
            time.sleep(delay_s)
            emit_event(self.kbd_fd, EV_KEY, kc, 0)
            syn(self.kbd_fd)
            if shift:
                time.sleep(0.005)
                emit_event(self.kbd_fd, EV_KEY, KEY_LEFTSHIFT, 0)
                syn(self.kbd_fd)
            time.sleep(delay_s)


def main():
    width, height, scale = read_display_geometry()
    devs = VirtualDevices(width, height)

    if os.path.exists(SOCK_PATH):
        os.unlink(SOCK_PATH)
    srv = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    srv.bind(SOCK_PATH)
    os.chmod(SOCK_PATH, 0o660)
    try:
        gid = grp.getgrnam("input").gr_gid
        os.chown(SOCK_PATH, 0, gid)
    except Exception:
        os.chmod(SOCK_PATH, 0o666)
    srv.listen(8)

    running = True
    def handle_sig(signum, frame):
        nonlocal running
        running = False
    signal.signal(signal.SIGTERM, handle_sig)
    signal.signal(signal.SIGINT, handle_sig)
    srv.settimeout(0.5)

    try:
        while running:
            try:
                conn, _ = srv.accept()
            except socket.timeout:
                continue
            with conn:
                data = conn.recv(65536).decode("utf-8").strip()
                if not data:
                    continue
                try:
                    req = json.loads(data)
                    op = req.get("op")
                    if op == "info":
                        resp = {"ok": True, "width": width, "height": height, "scale": scale}
                    elif op == "tap":
                        devs.tap(req["x"], req["y"], req.get("duration_ms", 50))
                        resp = {"ok": True}
                    elif op == "swipe":
                        devs.swipe(req["x1"], req["y1"], req["x2"], req["y2"],
                                   req.get("duration_ms", 300), req.get("steps", 24))
                        resp = {"ok": True}
                    elif op == "text":
                        if req.get("clear"):
                            devs.send_key_combo("ctrl+a")
                            time.sleep(0.03)
                            devs.send_key_combo("backspace")
                            time.sleep(0.03)
                        devs.type_text(req["text"], req.get("delay_ms", 12))
                        resp = {"ok": True}
                    elif op == "key":
                        for k in req["keys"]:
                            devs.send_key_combo(k)
                            time.sleep(0.03)
                        resp = {"ok": True}
                    else:
                        resp = {"ok": False, "error": f"Unknown op: {op}"}
                except Exception as exc:
                    resp = {"ok": False, "error": str(exc)}
                conn.sendall((json.dumps(resp) + "\n").encode("utf-8"))
    finally:
        srv.close()
        if os.path.exists(SOCK_PATH):
            os.unlink(SOCK_PATH)
        devs.close()


if __name__ == "__main__":
    main()
'''


def detect_sfdk() -> str:
    env_bin = os.environ.get("SFDK_BIN", "")
    if env_bin and os.access(env_bin, os.X_OK):
        return env_bin
    found = shutil.which("sfdk")
    if found:
        return found
    for cand in (
        Path.home() / "Applications" / "SailfishOS" / "bin" / "sfdk",
        Path.home() / "SailfishOS" / "bin" / "sfdk",
    ):
        if cand.exists() and os.access(cand, os.X_OK):
            return str(cand)
    raise RuntimeError("Could not find sfdk binary. Set SFDK_BIN=/path/to/sfdk.")


def _env_flag(name: str, default: bool = False) -> bool:
    val = os.environ.get(name)
    if val is None or not val.strip():
        return default
    return val.strip().lower() in ("1", "true", "yes", "on")


class EmulatorUI:
    """Client for driving UI interactions and screenshots on the SFDK emulator."""

    def __init__(
        self,
        sfdk_bin: Optional[str] = None,
        emulator_name: Optional[str] = None,
        headless: Optional[bool] = None,
    ):
        self.sfdk = sfdk_bin or detect_sfdk()
        self.sdk_root = Path(self.sfdk).resolve().parent.parent
        self.emulator_name = emulator_name or os.environ.get("EMULATOR_NAME", "")
        self.ssh_host = os.environ.get("EMULATOR_SSH_HOST", "127.0.0.1")
        self.ssh_port = int(os.environ.get("EMULATOR_SSH_PORT", "2223"))
        self.ssh_user = os.environ.get("EMULATOR_SSH_USER", "defaultuser")
        self.ssh_key = os.environ.get("EMULATOR_SSH_KEY", "")
        self.vbox_vm = os.environ.get("VBOX_VM_NAME", "")
        self.headless = _env_flag("SFDK_UI_HEADLESS", False) if headless is None else bool(headless)
        self.boot_timeout = int(os.environ.get("SFDK_UI_BOOT_TIMEOUT", "180"))
        self._geometry_cache: Optional[Dict[str, int]] = None
        self._theme_cache: Optional[Dict[str, float]] = None
        self._detect_device()

    def _detect_device(self) -> None:
        proc = subprocess.run(
            [self.sfdk, "device", "list"],
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
            check=False,
        )
        out = proc.stdout
        if not self.emulator_name:
            for line in out.splitlines():
                m = re.match(r'^#\d+\s+"(.*)"$', line.strip())
                if m and "emulator" in m.group(1).lower():
                    self.emulator_name = m.group(1)
                    break
            if not self.emulator_name:
                self.emulator_name = "Sailfish OS Emulator 5.1.0.11"

        for line in out.splitlines():
            if "emulator" in line and "@" in line and ":" in line:
                uhp = line.split()[-1]
                user_part, host_port = uhp.split("@", 1)
                host, port = host_port.rsplit(":", 1)
                self.ssh_user = user_part
                self.ssh_host = host
                self.ssh_port = int(port)
            if line.strip().startswith("private-key:") and not self.ssh_key:
                key_path = line.split("private-key:", 1)[1].strip()
                self.ssh_key = os.path.expanduser(key_path)

        if not self.ssh_key:
            self.ssh_key = str(self.sdk_root / "vmshare" / "ssh" / "private_keys" / "sdk")

    def is_running(self) -> bool:
        proc = subprocess.run(
            [self.sfdk, "emulator", "status"],
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
            check=False,
        )
        return "running: yes" in proc.stdout

    def _default_sfdk_emulator(self) -> Optional[str]:
        proc = subprocess.run(
            [self.sfdk, "emulator", "list"],
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
            check=False,
        )
        candidates = []
        for line in proc.stdout.splitlines():
            parts = line.strip().split()
            if not parts or parts[0].startswith("["):
                continue
            name = parts[0]
            if "default" in parts[-1].split(","):
                return name
            candidates.append(name)
        return candidates[0] if candidates else None

    def _parse_vbox_vms(self, running_only: bool = True) -> List[str]:
        subcmd = "runningvms" if running_only else "vms"
        proc = subprocess.run(
            ["VBoxManage", "list", subcmd],
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
            check=True,
        )
        return re.findall(r'^"([^"]+)"', proc.stdout, flags=re.MULTILINE)

    def _detect_vbox_vm(self, running_only: bool = True) -> str:
        vms = self._parse_vbox_vms(running_only=running_only)
        if self.vbox_vm:
            if not running_only or self.vbox_vm in vms:
                return self.vbox_vm
        default_emu = self._default_sfdk_emulator()
        if default_emu and default_emu in vms:
            self.vbox_vm = default_emu
            return default_emu
        for vm in vms:
            if "sailfish" in vm.lower():
                self.vbox_vm = vm
                return vm
        kind = "running Sailfish VirtualBox VM" if running_only else "Sailfish VirtualBox VM"
        raise RuntimeError(f"Could not locate {kind} in: {vms}")

    def wait_until_ready(self, timeout_s: Optional[int] = None) -> None:
        deadline = time.monotonic() + (self.boot_timeout if timeout_s is None else timeout_s)
        last_err = "timed out waiting for emulator SSH and Wayland compositor"
        while time.monotonic() < deadline:
            try:
                out = self.ssh_run(
                    "root",
                    "test -S /run/display/wayland-0 && "
                    "test -S /run/user/100000/dbus/user_bus_socket && "
                    "mcetool --status >/dev/null && "
                    "echo READY || true",
                ).strip()
                if out == "READY":
                    return
            except Exception as exc:  # noqa: BLE001
                last_err = str(exc)
            time.sleep(2.0)
        raise RuntimeError(f"Headless emulator did not become ready within {self.boot_timeout}s: {last_err}")

    def _clear_ssh_ctl(self) -> None:
        for u in {self.ssh_user, "root"}:
            ctl = Path(f"/tmp/sfdk-ui-ssh-{u}-{self.ssh_host}-{self.ssh_port}")
            if ctl.exists():
                ctl.unlink(missing_ok=True)

    def ensure_running(self) -> None:
        if self.is_running():
            return
        self._clear_ssh_ctl()
        self._geometry_cache = None
        self._theme_cache = None
        if self.headless:
            vm = self._detect_vbox_vm(running_only=False)
            subprocess.run(["VBoxManage", "startvm", vm, "--type", "headless"], check=True)
            self.wait_until_ready()
            return
        subprocess.run([self.sfdk, "emulator", "start"], check=True)
        self.wait_until_ready(timeout_s=60)

    def stop_vm(self, timeout_s: int = 30) -> None:
        self._clear_ssh_ctl()
        self._geometry_cache = None
        self._theme_cache = None
        if not self.is_running():
            return
        vm = self._detect_vbox_vm(running_only=True)
        if self.headless:
            subprocess.run(["VBoxManage", "controlvm", vm, "acpipowerbutton"], check=False)
        else:
            try:
                subprocess.run([self.sfdk, "emulator", "stop"], timeout=timeout_s, check=False)
            except subprocess.TimeoutExpired:
                pass
        deadline = time.monotonic() + (timeout_s if self.headless else 5)
        while time.monotonic() < deadline:
            if not self.is_running():
                return
            time.sleep(1.5)
        subprocess.run(["VBoxManage", "controlvm", vm, "poweroff"], check=False)
        for _ in range(10):
            if not self.is_running():
                return
            time.sleep(1.0)

    def ssh_run(self, user: str, remote_cmd: str, stdin_data: Optional[str] = None) -> str:
        ctl_path = f"/tmp/sfdk-ui-ssh-{user}-{self.ssh_host}-{self.ssh_port}"
        cmd = [
            "ssh",
            "-i", self.ssh_key,
            "-o", "BatchMode=yes",
            "-o", "StrictHostKeyChecking=no",
            "-o", "UserKnownHostsFile=/dev/null",
            "-o", "LogLevel=ERROR",
            "-o", "ConnectTimeout=10",
            "-o", "ControlMaster=auto",
            "-o", f"ControlPath={ctl_path}",
            "-o", "ControlPersist=60",
            "-p", str(self.ssh_port),
            f"{user}@{self.ssh_host}",
            remote_cmd,
        ]
        proc = subprocess.run(
            cmd,
            input=stdin_data,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
            check=False,
        )
        if proc.returncode != 0:
            raise RuntimeError(
                f"SSH command failed (rc={proc.returncode}): {proc.stderr.strip() or proc.stdout.strip()}"
            )
        return proc.stdout

    def setup(self) -> Dict[str, object]:
        self.ensure_running()
        unit = """[Unit]
Description=SFDK Virtual Touch and Keyboard Input Daemon
After=user@100000.service
Before=graphical.target

[Service]
Type=simple
ExecStart=/usr/local/bin/sfdk-ui-inputd
Restart=on-failure
RestartSec=1

[Install]
WantedBy=graphical.target
"""
        self.ssh_run(
            "root",
            "cat > /usr/local/bin/sfdk-ui-inputd && chmod +x /usr/local/bin/sfdk-ui-inputd",
            stdin_data=INPUTD_SOURCE,
        )
        self.ssh_run(
            "root",
            "cat > /etc/systemd/system/sfdk-ui-inputd.service && "
            "systemctl daemon-reload && "
            "systemctl enable sfdk-ui-inputd.service && "
            "systemctl restart sfdk-ui-inputd.service",
            stdin_data=unit,
        )
        time.sleep(0.8)
        self._geometry_cache = None
        return self.status()

    def ensure_setup(self) -> bool:
        """Install/start sfdk-ui-inputd only if its socket or service is unavailable."""
        self.ensure_running()
        state = self.ssh_run(
            "root",
            "test -S /run/sfdk-ui-input.sock && "
            "systemctl is-active --quiet sfdk-ui-inputd.service && "
            "echo OK || true",
        ).strip()
        if state == "OK":
            return False
        self.setup()
        return True

    def _call_daemon(self, payload: Dict[str, object]) -> Dict[str, object]:
        req_json = json.dumps(payload)
        py_snippet = (
            "import json, socket, sys; "
            f"s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM); "
            f"s.connect({REMOTE_SOCK!r}); "
            "s.sendall((sys.stdin.read() + '\\n').encode()); "
            "out = s.recv(65536).decode(); "
            "s.close(); "
            "sys.stdout.write(out)"
        )
        out = self.ssh_run(self.ssh_user, f"python3 -c {shlex.quote(py_snippet)}", stdin_data=req_json)
        resp = json.loads(out.strip())
        if not resp.get("ok"):
            raise RuntimeError(f"sfdk-ui-inputd error: {resp.get('error', resp)}")
        return resp

    def geometry(self) -> Dict[str, int]:
        if self._geometry_cache is None:
            resp = self._call_daemon({"op": "info"})
            self._geometry_cache = {
                "width": int(resp["width"]),
                "height": int(resp["height"]),
                "scale": int(resp["scale"]),
            }
        return self._geometry_cache

    def theme_metrics(self) -> Dict[str, float]:
        """Query runtime Sailfish.Silica Theme pixel constants from the emulator."""
        if self._theme_cache is not None:
            return self._theme_cache
        qml = (
            "import QtQuick 2.0\n"
            "import Sailfish.Silica 1.0\n"
            "Item {\n"
            "  Timer { interval: 50; running: true; onTriggered: Qt.quit() }\n"
            "  Component.onCompleted: console.warn('THEME', Theme.pixelRatio, "
            "Screen.sizeCategory, Theme.itemSizeExtraSmall, Theme.itemSizeSmall, "
            "Theme.itemSizeMedium, Theme.itemSizeLarge, Theme.paddingSmall, "
            "Theme.paddingMedium, Theme.paddingLarge, Theme.horizontalPageMargin, "
            "Theme.iconSizeLarge)\n"
            "}\n"
        )
        cmd = (
            f"cat > /tmp/sfdk-theme.qml << 'EOF'\n{qml}EOF\n"
            "QT_LOGGING_TO_CONSOLE=1 "
            "DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/100000/dbus/user_bus_socket "
            "XDG_RUNTIME_DIR=/run/user/100000 "
            "WAYLAND_DISPLAY=../../display/wayland-0 "
            "timeout 5 qmlscene /tmp/sfdk-theme.qml 2>&1 || true; "
            "rm -f /tmp/sfdk-theme.qml; "
            "echo CUTOUT:$(dconf read /desktop/sailfish/silica/cutouts 2>/dev/null || true)"
        )
        out = self.run_remote(cmd)
        cutout_top = 0.0
        cm = re.search(r"CUTOUT:(\[\[.*\]\])", out)
        if cm:
            try:
                rects = json.loads(cm.group(1))
                cutout_top = max((float(r[3]) for r in rects if len(r) >= 4 and r[1] == 0), default=0.0)
            except ValueError:
                pass
        m = re.search(r"THEME\s+([0-9.]+(?:\s+[0-9.]+){10})", out)
        if m:
            vals = [float(x) for x in m.group(1).split()]
            self._theme_cache = {
                "pixelRatio": vals[0],
                "sizeCategory": vals[1],
                "itemSizeExtraSmall": vals[2],
                "itemSizeSmall": vals[3],
                "itemSizeMedium": vals[4],
                "itemSizeLarge": vals[5],
                "paddingSmall": vals[6],
                "paddingMedium": vals[7],
                "paddingLarge": vals[8],
                "horizontalPageMargin": vals[9],
                "iconSizeLarge": vals[10],
                "cutoutTop": cutout_top,
            }
            return self._theme_cache
        ratio = 1.5
        self._theme_cache = {
            "pixelRatio": ratio,
            "sizeCategory": 1.0,
            "itemSizeExtraSmall": round(70 * ratio),
            "itemSizeSmall": round(80 * ratio),
            "itemSizeMedium": round(100 * ratio),
            "itemSizeLarge": round(110 * ratio),
            "paddingSmall": 10.0,
            "paddingMedium": 20.0,
            "paddingLarge": 40.0,
            "horizontalPageMargin": 46.0,
            "iconSizeLarge": round(64 * ratio),
            "cutoutTop": cutout_top,
        }
        return self._theme_cache

    def _resolve_coords(
        self, x: float, y: float, norm: bool = False, shot: bool = False
    ) -> Tuple[int, int]:
        geom = self.geometry()
        w, h = geom["width"], geom["height"]
        if norm:
            return int(round(x * w)), int(round(y * h))
        if shot:
            scale = max(1, geom["scale"])
            shot_w = (w // scale) & ~0x3
            shot_h = h // scale
            return int(round(x * (w / shot_w))), int(round(y * (h / shot_h)))
        return int(round(x)), int(round(y))

    def click(
        self,
        x: float,
        y: float,
        duration_ms: int = 50,
        norm: bool = False,
        shot: bool = False,
    ) -> None:
        px, py = self._resolve_coords(x, y, norm=norm, shot=shot)
        self._call_daemon({"op": "tap", "x": px, "y": py, "duration_ms": duration_ms})

    def long_press(
        self,
        x: float,
        y: float,
        duration_ms: int = 800,
        norm: bool = False,
        shot: bool = False,
    ) -> None:
        self.click(x, y, duration_ms=duration_ms, norm=norm, shot=shot)

    def swipe(
        self,
        x1: float,
        y1: float,
        x2: float,
        y2: float,
        duration_ms: int = 300,
        steps: int = 24,
        norm: bool = False,
        shot: bool = False,
    ) -> None:
        px1, py1 = self._resolve_coords(x1, y1, norm=norm, shot=shot)
        px2, py2 = self._resolve_coords(x2, y2, norm=norm, shot=shot)
        self._call_daemon(
            {
                "op": "swipe",
                "x1": px1,
                "y1": py1,
                "x2": px2,
                "y2": py2,
                "duration_ms": duration_ms,
                "steps": steps,
            }
        )

    def scroll(self, direction: str, distance: int = 700, duration_ms: int = 300) -> None:
        geom = self.geometry()
        cx, cy = geom["width"] // 2, geom["height"] // 2
        half = distance // 2
        if direction == "down":
            self.swipe(cx, cy + half, cx, cy - half, duration_ms=duration_ms)
        elif direction == "up":
            self.swipe(cx, cy - half, cx, cy + half, duration_ms=duration_ms)
        elif direction == "right":
            self.swipe(cx + half, cy, cx - half, cy, duration_ms=duration_ms)
        elif direction == "left":
            self.swipe(cx - half, cy, cx + half, cy, duration_ms=duration_ms)
        else:
            raise ValueError(f"Unknown scroll direction: {direction}")

    def edge_swipe(self, edge: str, duration_ms: int = 280) -> None:
        geom = self.geometry()
        w, h = geom["width"], geom["height"]
        cx, cy = w // 2, h // 2
        if edge == "bottom":
            self.swipe(cx, h - 10, cx, int(h * 0.45), duration_ms=duration_ms)
        elif edge == "top":
            self.swipe(cx, 10, cx, int(h * 0.55), duration_ms=duration_ms)
        elif edge == "left":
            self.swipe(8, cy, int(w * 0.65), cy, duration_ms=duration_ms)
        elif edge == "right":
            self.swipe(w - 8, cy, int(w * 0.35), cy, duration_ms=duration_ms)
        else:
            raise ValueError(f"Unknown edge: {edge}")

    def text(self, value: str, clear: bool = False, delay_ms: int = 12) -> None:
        self._call_daemon({"op": "text", "text": value, "clear": clear, "delay_ms": delay_ms})

    def key(self, *keys: str) -> None:
        self._call_daemon({"op": "key", "keys": list(keys)})

    def wake(self) -> None:
        self.ensure_running()
        self.ssh_run(
            "root",
            "mcetool --unblank-screen --set-tklock-mode=unlocked --tklock-close >/dev/null",
        )
        time.sleep(0.25)

    def keep_awake(self, enabled: bool) -> None:
        self.ensure_running()
        if enabled:
            self.ssh_run(
                "root",
                "mcetool --unblank-screen --set-never-blank=enabled --set-blank-prevent-mode=keep-on --set-tklock-mode=unlocked --tklock-close >/dev/null",
            )
        else:
            self.ssh_run(
                "root",
                "mcetool --set-never-blank=disabled --set-blank-prevent-mode=disabled >/dev/null",
            )

    def screenshot(self, output_path: Optional[str] = None) -> Dict[str, object]:
        self.ensure_running()
        vm = self._detect_vbox_vm()
        if output_path is None:
            ts = datetime.datetime.now().strftime("%Y%m%d-%H%M%S")
            out_dir = ROOT_DIR / "build" / "screenshots"
            out_dir.mkdir(parents=True, exist_ok=True)
            out_file = out_dir / f"screen-{ts}.png"
        else:
            out_file = Path(output_path).resolve()
            out_file.parent.mkdir(parents=True, exist_ok=True)

        subprocess.run(
            ["VBoxManage", "controlvm", vm, "screenshotpng", str(out_file)],
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            check=True,
        )
        with open(out_file, "rb") as f:
            hdr = f.read(24)
        w = int.from_bytes(hdr[16:20], "big")
        h = int.from_bytes(hdr[20:24], "big")
        return {"path": str(out_file), "width": w, "height": h}

    def install_rpms(self, rpms: List[str], arch: str = "i486") -> str:
        """Copy RPMs to the emulator and install them as root (rpm -Uvh --force)."""
        self.ensure_running()
        files = []
        for r in rpms:
            path = Path(r).resolve()
            if not path.is_file():
                raise RuntimeError(f"RPM not found: {path}")
            if f".{arch}.rpm" not in path.name and ".noarch.rpm" not in path.name:
                raise RuntimeError(f"{path.name} is not a {arch} package (emulator is {arch})")
            files.append(path)
        remote_dir = "/tmp/sfdk-ui-rpms"
        self.ssh_run(self.ssh_user, f"rm -rf {remote_dir} && mkdir -p {remote_dir}")
        for f in files:
            proc = subprocess.run(
                ["scp", "-q", "-i", self.ssh_key,
                 "-o", "StrictHostKeyChecking=no", "-o", "UserKnownHostsFile=/dev/null",
                 "-o", "LogLevel=ERROR", "-P", str(self.ssh_port),
                 str(f), f"{self.ssh_user}@{self.ssh_host}:{remote_dir}/"],
                stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, check=False)
            if proc.returncode != 0:
                raise RuntimeError(f"scp failed: {proc.stderr.strip()}")
        names = " ".join(shlex.quote(f"{remote_dir}/{f.name}") for f in files)
        return self.ssh_run(
            "root",
            f"chmod 644 {names} && rpm -Uvh --force --nodeps {names} 2>&1; "
            f"rpm -q {' '.join(shlex.quote(n) for n in self.rpm_names(files))}",
        )

    @staticmethod
    def rpm_names(files) -> List[str]:
        out = []
        for f in files:
            m = re.match(r"^(.*)-[^-]+-[^-]+\.[^.]+\.rpm$", f.name)
            out.append(m.group(1) if m else f.name)
        return out

    def run_remote(self, cmd: str, user: Optional[str] = None) -> str:
        return self.ssh_run(user or self.ssh_user, cmd)

    def launch(self, direct: bool = False, keep_awake_on: bool = True, wait_s: float = 2.0,
               env: Optional[Dict[str, str]] = None) -> str:
        self.wake()
        if keep_awake_on:
            self.keep_awake(True)
        run_target = (
            shlex.quote(APP_BIN)
            if direct
            else f"sailjail -p {shlex.quote(APP_DESKTOP)} {shlex.quote(APP_BIN)}"
        )
        extra_env = ""
        if env:
            extra_env = " ".join(
                f"--setenv={shlex.quote(f'{k}={v}')}" for k, v in env.items()
            ) + " "
        cmd = (
            f"pkill -f '^{APP_BIN}($| )' >/dev/null 2>&1 || true; "
            f"systemctl --user stop sfdk-ui-{APP_NAME}.service >/dev/null 2>&1 || true; "
            "sleep 0.2; "
            'DBUS="unix:path=/run/user/$(id -u)/dbus/user_bus_socket"; '
            'XDG="/run/user/$(id -u)"; '
            'WAYLAND="../../display/wayland-0"; '
            f"systemd-run --user --no-block --collect --unit=sfdk-ui-{APP_NAME} "
            '--setenv=DBUS_SESSION_BUS_ADDRESS="$DBUS" '
            '--setenv=XDG_RUNTIME_DIR="$XDG" '
            '--setenv=WAYLAND_DISPLAY="$WAYLAND" '
            f"{extra_env}"
            f"{run_target} >/dev/null; "
            f"sleep {wait_s}; "
            f"pgrep -f '^{APP_BIN}($| )' || true"
        )
        return self.ssh_run(self.ssh_user, cmd).strip()

    def stop(self) -> None:
        self.ssh_run(
            self.ssh_user,
            f"pkill -f '^{APP_BIN}($| )' >/dev/null 2>&1 || true; "
            f"systemctl --user stop sfdk-ui-{APP_NAME}.service >/dev/null 2>&1 || true",
        )

    def status(self) -> Dict[str, object]:
        self.ensure_running()
        geom = self.geometry()
        diag = self.ssh_run(
            "root",
            "systemctl is-active sfdk-ui-inputd.service || true; "
            "echo '---DEVICES---'; "
            "grep -E '^N: Name=' /proc/bus/input/devices | grep -E 'Sailfish Remote' || true; "
            "echo '---MCE---'; "
            "mcetool --status | grep -E 'Display state:|Display never blank:|Blank timeout:|Tklock' || true; "
            "echo '---APP---'; "
            f"pgrep -f '^{APP_BIN}' | tr '\\n' ' ' || true",
        )
        return {"emulator": self.emulator_name, "geometry": geom, "details": diag.strip()}


def build_parser() -> argparse.ArgumentParser:
    p = argparse.ArgumentParser(description="Remote UI control for Sailfish OS SFDK emulator")
    p.add_argument(
        "--headless",
        action="store_true",
        help="Control VirtualBox emulator in headless mode (or set SFDK_UI_HEADLESS=1)",
    )
    sub = p.add_subparsers(dest="cmd", required=True)

    sub.add_parser("start-vm", help="Ensure emulator VM is running (headless if --headless)")
    sub.add_parser("stop-vm", help="Stop emulator VM")
    sub.add_parser("setup", help="Install/start sfdk-ui-inputd virtual touch & keyboard on emulator")
    sub.add_parser("status", help="Show input daemon, geometry, MCE, and app status")
    sub.add_parser("info", help="Print JSON display geometry")
    sub.add_parser("wake", help="Unblank display and unlock lockscreen")

    ka = sub.add_parser("keep-awake", help="Enable or disable display never-blank mode")
    ka.add_argument("state", choices=["on", "off"])

    for name in ("click", "tap"):
        cp = sub.add_parser(name, help="Tap at screen coordinates")
        cp.add_argument("x", type=float)
        cp.add_argument("y", type=float)
        cp.add_argument("--duration-ms", type=int, default=50)
        cp.add_argument("--norm", action="store_true", help="Treat x,y as 0..1 normalized coords")
        cp.add_argument("--shot", action="store_true", help="Treat x,y as screenshot pixel coords")

    lp = sub.add_parser("long-press", help="Long-press at screen coordinates")
    lp.add_argument("x", type=float)
    lp.add_argument("y", type=float)
    lp.add_argument("--duration-ms", type=int, default=800)
    lp.add_argument("--norm", action="store_true")
    lp.add_argument("--shot", action="store_true")

    sp = sub.add_parser("swipe", help="Swipe between two points")
    sp.add_argument("x1", type=float)
    sp.add_argument("y1", type=float)
    sp.add_argument("x2", type=float)
    sp.add_argument("y2", type=float)
    sp.add_argument("--duration-ms", type=int, default=300)
    sp.add_argument("--steps", type=int, default=24)
    sp.add_argument("--norm", action="store_true")
    sp.add_argument("--shot", action="store_true")

    scp = sub.add_parser("scroll", help="Scroll in a direction from screen center")
    scp.add_argument("direction", choices=["up", "down", "left", "right"])
    scp.add_argument("--distance", type=int, default=700)
    scp.add_argument("--duration-ms", type=int, default=300)

    ep = sub.add_parser("edge-swipe", help="Perform Sailfish Silica edge swipe")
    ep.add_argument("edge", choices=["left", "right", "top", "bottom"])
    ep.add_argument("--duration-ms", type=int, default=280)

    for name in ("text", "type"):
        tp = sub.add_parser(name, help="Type text into currently focused input")
        tp.add_argument("value", help="ASCII text to enter")
        tp.add_argument("--clear", action="store_true", help="Send Ctrl+A then Backspace first")
        tp.add_argument("--delay-ms", type=int, default=12)

    kp = sub.add_parser("key", help="Send named keys or combos (e.g. enter, backspace, ctrl+a)")
    kp.add_argument("keys", nargs="+")

    shotp = sub.add_parser("screenshot", help="Capture PNG screenshot from emulator")
    shotp.add_argument("output", nargs="?", default=None)

    lnp = sub.add_parser("launch", help=f"Wake emulator and launch {APP_NAME}")
    lnp.add_argument("--direct", action="store_true", help="Run outside Sailjail")
    lnp.add_argument("--no-keep-awake", action="store_true")

    ip = sub.add_parser("install", help="Copy and install RPM(s) on the emulator as root")
    ip.add_argument("rpms", nargs="+")
    ip.add_argument("--arch", default="i486")

    sub.add_parser("stop", help=f"Stop {APP_NAME} on emulator")
    return p


def main(argv: Optional[List[str]] = None) -> int:
    args = build_parser().parse_args(argv)
    ui = EmulatorUI(headless=True if args.headless else None)

    if args.cmd == "start-vm":
        ui.ensure_running()
    elif args.cmd == "stop-vm":
        ui.stop_vm()
    elif args.cmd == "setup":
        res = ui.setup()
        print(json.dumps(res, indent=2))
    elif args.cmd == "status":
        res = ui.status()
        print(f"Emulator:   {res['emulator']}")
        g = res["geometry"]
        print(f"Display:    {g['width']}x{g['height']} (scale={g['scale']})")
        print(res["details"])
    elif args.cmd == "info":
        print(json.dumps(ui.geometry()))
    elif args.cmd == "wake":
        ui.wake()
    elif args.cmd == "keep-awake":
        ui.keep_awake(args.state == "on")
    elif args.cmd in ("click", "tap"):
        ui.click(args.x, args.y, duration_ms=args.duration_ms, norm=args.norm, shot=args.shot)
    elif args.cmd == "long-press":
        ui.long_press(args.x, args.y, duration_ms=args.duration_ms, norm=args.norm, shot=args.shot)
    elif args.cmd == "swipe":
        ui.swipe(
            args.x1, args.y1, args.x2, args.y2,
            duration_ms=args.duration_ms, steps=args.steps, norm=args.norm, shot=args.shot,
        )
    elif args.cmd == "scroll":
        ui.scroll(args.direction, distance=args.distance, duration_ms=args.duration_ms)
    elif args.cmd == "edge-swipe":
        ui.edge_swipe(args.edge, duration_ms=args.duration_ms)
    elif args.cmd in ("text", "type"):
        ui.text(args.value, clear=args.clear, delay_ms=args.delay_ms)
    elif args.cmd == "key":
        ui.key(*args.keys)
    elif args.cmd == "screenshot":
        info = ui.screenshot(args.output)
        print(json.dumps(info))
    elif args.cmd == "launch":
        pids = ui.launch(direct=args.direct, keep_awake_on=not args.no_keep_awake)
        print(f"Running PID(s): {pids or 'none'}")
    elif args.cmd == "install":
        print(ui.install_rpms(args.rpms, arch=args.arch))
    elif args.cmd == "stop":
        ui.stop()

    return 0


if __name__ == "__main__":
    sys.exit(main())
