#!/usr/bin/env python3
"""Automated E2E UI tests for SnapShare PoC on the Sailfish OS SFDK emulator."""

import json
import os
import subprocess
import sys
import time
import unittest
from pathlib import Path
from typing import Any, Dict

ROOT_DIR = Path(__file__).resolve().parent.parent.parent
sys.path.insert(0, str(ROOT_DIR / "scripts"))

from sfdk_ui import APP_NAME, EmulatorUI  # noqa: E402

_OUT_DIR_ENV = os.environ.get("SNAPSHARE_UI_OUT_DIR", "").strip()
OUT_DIR = Path(_OUT_DIR_ENV) if _OUT_DIR_ENV else ROOT_DIR / "build" / "ui-test" / "snapshare"
if not OUT_DIR.is_absolute():
    OUT_DIR = ROOT_DIR / OUT_DIR
else:
    OUT_DIR = OUT_DIR / "snapshare"


class TestSnapShareFlow(unittest.TestCase):
    ui: EmulatorUI = None  # type: ignore

    @classmethod
    def setUpClass(cls) -> None:
        OUT_DIR.mkdir(parents=True, exist_ok=True)
        cls.ui = EmulatorUI()
        cls.ui.ensure_running()
        cls.ui.setup()
        cls.ui.wake()
        cls.ui.keep_awake(True)

        if os.environ.get("SNAPSHARE_INSTALL", "0") == "1":
            rpms = sorted((ROOT_DIR / "build" / "i486" / "RPMS").glob(f"{APP_NAME}-*.i486.rpm"))
            if not rpms:
                rpms = sorted((ROOT_DIR / "RPMS").glob(f"{APP_NAME}-*.i486.rpm"))
            rpms = [p for p in rpms if "debuginfo" not in p.name and "debugsource" not in p.name]
            if not rpms:
                raise RuntimeError(f"No built {APP_NAME} i486 RPM found")
            cls._run_user(
                "systemctl --user stop snapshare-daemon.service >/dev/null 2>&1 || true; "
                "systemctl --user disable snapshare-daemon.service >/dev/null 2>&1 || true"
            )
            cls.ui.ssh_run(
                "root",
                "for p in harbour-sailtoys-snapshare snapshare; do rpm -e \"$p\" >/dev/null 2>&1 || true; done",
            )
            cls.ui.install_rpms([str(p) for p in rpms], arch="i486")

        cls._restart_daemon()

    @classmethod
    def tearDownClass(cls) -> None:
        try:
            cls._stop_sailtoys()
            cls._dbus_call("dismiss")
        except Exception:
            pass

    @classmethod
    def _launch_snapshare_page(cls, wait_s: float = 2.5) -> str:
        cls.ui.wake()
        cls.ui.keep_awake(True)
        pids = cls.ui.launch(direct=True, wait_s=wait_s)
        if not pids:
            return ""

        geom = cls.ui.geometry()
        theme = cls.ui.theme_metrics()
        w = float(geom["width"])
        h = float(geom["height"])
        is_landscape = w > h
        cols = 3 if is_landscape else 2
        cell_w = w / cols
        cell_h = round(cell_w * 1.15)
        header_h = theme["itemSizeSmall"] if is_landscape else theme["itemSizeLarge"]
        xs = theme["itemSizeExtraSmall"]

        # SnapShare is the first/only SailToy when no testdummy is installed; resolve index dynamically.
        out = cls._run_user(
            "systemctl --user list-units --type=service --all --no-pager --plain --no-legend; "
            "systemctl --user list-unit-files --type=service --no-pager --no-legend"
        )
        toy_names = []
        seen = set()
        for line in out.splitlines():
            parts = line.strip().split()
            if not parts:
                continue
            u = parts[0]
            if not u.endswith(".service") or u.endswith("@.service") or u in seen:
                continue
            seen.add(u)
            if u.startswith("harbour-sailtoys-") or "snapshare" in u.lower():
                disp = u[:-8]
                if disp.startswith("harbour-sailtoys-"):
                    disp = disp[len("harbour-sailtoys-"):]
                toy_names.append((disp.lower(), u))
        toy_names.sort()
        idx = 0
        for i, (_, u) in enumerate(toy_names):
            if u == "harbour-sailtoys-snapshare-daemon.service":
                idx = i
                break

        col = idx % cols
        row = idx // cols
        tap_x = col * cell_w + cell_w * 0.5
        tap_y = header_h + row * cell_h + (cell_h - xs) * 0.45
        cls.ui.click(tap_x, tap_y, duration_ms=80)
        time.sleep(1.5)
        return pids

    @classmethod
    def _stop_sailtoys(cls) -> None:
        cls.ui.stop()

    @classmethod
    def _run_user(cls, cmd: str) -> str:
        env_prefix = (
            'export DBUS_SESSION_BUS_ADDRESS="unix:path=/run/user/$(id -u)/dbus/user_bus_socket"; '
            'export XDG_RUNTIME_DIR="/run/user/$(id -u)"; '
            'export WAYLAND_DISPLAY="../../display/wayland-0"; '
        )
        return cls.ui.run_remote(env_prefix + cmd)

    @classmethod
    def _restart_daemon(cls) -> None:
        cls._run_user(
            "systemctl --user daemon-reload && "
            "systemctl --user restart harbour-sailtoys-snapshare-daemon.service && "
            "sleep 1.2 && "
            "systemctl --user is-active harbour-sailtoys-snapshare-daemon.service"
        )

    @classmethod
    def _capture_full_screenshot(cls, local_path: Path) -> None:
        remote_shot = f"/home/defaultuser/Pictures/Screenshots/snapshare_test_{int(time.time() * 1000)}.png"
        cls.ui.ssh_run(
            "root",
            "mkdir -p /home/defaultuser/Pictures/Screenshots && "
            "DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/100000/dbus/user_bus_socket "
            "dbus-send --session --print-reply --dest=org.nemomobile.lipstick "
            "/org/nemomobile/lipstick/screenshot "
            f"org.nemomobile.lipstick.saveScreenshot string:{remote_shot}",
        )
        time.sleep(0.35)
        subprocess.run(
            [
                "scp", "-q", "-i", cls.ui.ssh_key,
                "-o", "StrictHostKeyChecking=no", "-o", "UserKnownHostsFile=/dev/null",
                "-P", str(cls.ui.ssh_port),
                f"{cls.ui.ssh_user}@{cls.ui.ssh_host}:{remote_shot}",
                str(local_path),
            ],
            check=True,
        )
        cls.ui.ssh_run("root", f"rm -f {remote_shot}")

    @classmethod
    def _dbus_call(cls, method: str, *args: str) -> str:
        arg_str = " ".join(args)
        cmd = (
            "dbus-send --session --print-reply=literal "
            "--dest=org.bitsandpixels.snapshare "
            "/org/bitsandpixels/snapshare "
            f"org.bitsandpixels.snapshare.{method} {arg_str}".strip()
        )
        return cls._run_user(cmd).strip()

    @classmethod
    def _status(cls) -> Dict[str, Any]:
        raw = cls._dbus_call("statusJson")
        return json.loads(raw)

    @classmethod
    def _wait_for(cls, pred, timeout_s: float = 8.0, interval_s: float = 0.25) -> Dict[str, Any]:
        deadline = time.time() + timeout_s
        last: Dict[str, Any] = {}
        while time.time() < deadline:
            last = cls._status()
            if pred(last):
                return last
            time.sleep(interval_s)
        raise AssertionError(f"Timed out waiting for condition; last status={last}")

    def _drop_camera_photo(self, filename: str) -> str:
        remote_path = f"/home/defaultuser/Pictures/Camera/{filename}"
        cmd = f"""python3 - <<'PYEOF'
import os, struct, zlib
os.makedirs('/home/defaultuser/Pictures/Camera', exist_ok=True)
w, h = 320, 240
raw = b''.join(b'\\x00' + b'\\x0e\\x76\\x94\\xff' * w for _ in range(h))
def chunk(t, d):
    return struct.pack('!I', len(d)) + t + d + struct.pack('!I', zlib.crc32(t + d) & 0xffffffff)
png = (
    b'\\x89PNG\\r\\n\\x1a\\n'
    + chunk(b'IHDR', struct.pack('!IIBBBBB', w, h, 8, 6, 0, 0, 0))
    + chunk(b'IDAT', zlib.compress(raw))
    + chunk(b'IEND', b'')
)
with open({remote_path!r}, 'wb') as f:
    f.write(png)
print('OK')
PYEOF"""
        out = self._run_user(cmd).strip()
        self.assertEqual(out, "OK")
        return remote_path

    def test_01_share_proxy_button_carousel_share_and_dismiss(self) -> None:
        # Verify Sailfish.Share cache registered SnapShare share recipient.
        cache_out = self._run_user("cat /var/lib/sailfish-share/desktopfiles.list || true")
        self.assertIn("harbour-sailtoys-snapshare-share.desktop", cache_out)

        self._dbus_call("dismiss")
        self._dbus_call("setMode", "string:overlay")
        self._run_user(
            "gdbus call --session --dest org.bitsandpixels.snapshare "
            "--object-path /org/bitsandpixels/snapshare "
            "--method org.bitsandpixels.snapshare.setWatchedDirs "
            "\"['/home/defaultuser/Pictures/Camera']\""
        )

        # Launch an independent foreground app (jolla-settings) so we verify the
        # floating button & carousel float on top of another application.
        self._run_user(
            "pkill -x jolla-settings >/dev/null 2>&1 || true; "
            "systemd-run --user --no-block --collect --unit=test-fg-settings "
            "--setenv=DBUS_SESSION_BUS_ADDRESS=\"$DBUS_SESSION_BUS_ADDRESS\" "
            "--setenv=XDG_RUNTIME_DIR=\"$XDG_RUNTIME_DIR\" "
            "--setenv=WAYLAND_DISPLAY=\"$WAYLAND_DISPLAY\" "
            "sailjail -p /usr/share/applications/jolla-settings.desktop /usr/bin/jolla-settings >/dev/null; "
            "sleep 2.0"
        )
        # Accept first-run Sailjail permission dialog if present so Settings itself is visible.
        self.ui.click(0.75, 0.625, norm=True)
        time.sleep(1.5)

        photo1_path = self._drop_camera_photo(f"e2e_cam_{int(time.time())}.png")

        status = self._wait_for(
            lambda s: s.get("overlayVisible") is True
            and s.get("stagedCount") == 1
            and s.get("overlayRect", {}).get("width", 0) > 40
        )
        btn_rect = status["overlayRect"]
        self.assertEqual(status.get("panelRect", {}).get("width", 0), 0)
        # Wait briefly for the first Wayland frame to paint before capturing screenshot.
        time.sleep(0.4)
        self._capture_full_screenshot(OUT_DIR / "01_floating_button_1_straight.png")

        # Tap outside the masked floating button -> stays visible (input passes through).
        outside_x = max(10, btn_rect["x"] // 3)
        outside_y = max(120, btn_rect["y"])
        self.ui.click(outside_x, outside_y)
        time.sleep(0.4)
        self.assertTrue(self._status()["overlayVisible"])

        # Drag the floating button across the screen.
        cx = btn_rect["x"] + btn_rect["width"] * 0.5
        cy = btn_rect["y"] + btn_rect["height"] * 0.5
        target_x = max(80.0, btn_rect["x"] - 140.0)
        target_y = cy + 60.0
        self.ui.swipe(cx, cy, target_x, target_y, duration_ms=350, steps=18)
        time.sleep(0.4)

        moved_status = self._status()
        moved_btn = moved_status["overlayRect"]
        self.assertNotEqual(
            (moved_btn["x"], moved_btn["y"]),
            (btn_rect["x"], btn_rect["y"]),
            "Floating button should move when dragged",
        )

        # Send a 2nd, 3rd, and 4th image via Sailfish.Share D-Bus endpoint and capture collapsed stack states.
        extra_paths = []
        colors = [
            "b'\\x00' + b'\\x5e\\xe0\\xd4\\xff' * w",
            "b'\\x00' + b'\\xff\\xc8\\x57\\xff' * w",
            "b'\\x00' + b'\\xe6\\x5c\\x4f\\xff' * w",
        ]
        for idx, color_expr in enumerate(colors, start=2):
            p = f"/home/defaultuser/Pictures/e2e_shared_{idx}_{int(time.time())}.png"
            extra_paths.append(p)
            self._run_user(f"""python3 - <<'PYEOF'
import struct, zlib
w, h = 240, 180
raw = b''.join({color_expr} for _ in range(h))
def chunk(t, d):
    return struct.pack('!I', len(d)) + t + d + struct.pack('!I', zlib.crc32(t + d) & 0xffffffff)
png = (
    b'\\x89PNG\\r\\n\\x1a\\n'
    + chunk(b'IHDR', struct.pack('!IIBBBBB', w, h, 8, 6, 0, 0, 0))
    + chunk(b'IDAT', zlib.compress(raw))
    + chunk(b'IEND', b'')
)
with open({p!r}, 'wb') as f:
    f.write(png)
PYEOF""")
            self._run_user(
                f"gdbus call --session --dest org.bitsandpixels.snapshare "
                f"--object-path /share/snapshare --method org.sailfishos.share.share "
                f"\"{{'mimeType': <'image/png'>, 'resources': <[{{'type': <2>, 'path': <'{p}'>}}]>}}\""
            )
            st = self._wait_for(lambda s, expected=idx: s.get("stagedCount") == expected, timeout_s=5.0)
            self.assertEqual(st["stagedCount"], idx)
            time.sleep(0.3)
            self._capture_full_screenshot(OUT_DIR / f"01_stack_{idx}_images.png")

        photo2_path = extra_paths[0]

        # Tap the floating button -> expands Polaroid carousel.
        self.ui.click(
            moved_btn["x"] + moved_btn["width"] * 0.5,
            moved_btn["y"] + moved_btn["height"] * 0.5,
        )
        expanded_status = self._wait_for(
            lambda s: s.get("panelRect", {}).get("width", 0) > 120
            and s.get("panelRect", {}).get("height", 0) > 120
        )
        panel_rect = expanded_status["panelRect"]
        self.assertEqual(expanded_status["stagedCount"], 4)
        self.assertIn(photo1_path, expanded_status["stagedImages"])
        self.assertIn(photo2_path, expanded_status["stagedImages"])
        self._capture_full_screenshot(OUT_DIR / "02_expanded_polaroid_carousel.png")

        # Long-press an image inside the carousel -> opens share menu and increments shareCount.
        before_shares = expanded_status["shareCount"]
        img_x = panel_rect["x"] + panel_rect["width"] * 0.45
        img_y = panel_rect["y"] + panel_rect["height"] * 0.55
        self.ui.long_press(img_x, img_y, duration_ms=900)

        shared_status = self._wait_for(lambda s: s.get("shareCount", 0) > before_shares, timeout_s=6.0)
        self.assertGreater(shared_status["shareCount"], before_shares)
        time.sleep(1.5)
        self._capture_full_screenshot(OUT_DIR / "03_share_sheet_from_carousel.png")

        # Dismiss the share sheet by tapping outside, keeping SnapShare proxy overlay visible.
        self.ui.click(panel_rect["x"] + panel_rect["width"] * 0.5, max(50, panel_rect["y"] - 80))
        time.sleep(0.8)

        # Tap the overlaid "Dismiss" button on the top-right of the carousel image -> removes 1 image.
        dismiss_x = panel_rect["x"] + panel_rect["width"] - 90
        dismiss_y = panel_rect["y"] + 88
        self.ui.click(dismiss_x, dismiss_y)
        three_left = self._wait_for(lambda s: s.get("stagedCount") == 3, timeout_s=5.0)
        self.assertEqual(three_left["stagedCount"], 3)

        # Guardrail: all files MUST still exist on the filesystem.
        all_paths = [photo1_path] + extra_paths
        check_cmd = " && ".join(f"test -f {p!r}" for p in all_paths) + " && echo ALL_EXIST"
        self.assertEqual(self._run_user(check_cmd).strip(), "ALL_EXIST")

        # Long-press the main button while expanded -> opens "Dismiss all" confirmation dialog.
        btn_now = three_left["overlayRect"]
        self.ui.long_press(
            btn_now["x"] + btn_now["width"] * 0.5,
            btn_now["y"] + btn_now["height"] * 0.5,
            duration_ms=900,
        )
        confirm_status = self._wait_for(
            lambda s: s.get("panelRect", {}).get("width", 0) > 100
            and s.get("panelRect", {}).get("height", 0) != panel_rect["height"],
            timeout_s=5.0,
        )
        dlg_rect = confirm_status["panelRect"]
        self._capture_full_screenshot(OUT_DIR / "04_dismiss_all_confirm_dialog.png")

        # Tap "Dismiss all" button (right button in bottom row of confirm dialog).
        confirm_btn_x = dlg_rect["x"] + dlg_rect["width"] * 0.70
        confirm_btn_y = dlg_rect["y"] + dlg_rect["height"] - 70
        self.ui.click(confirm_btn_x, confirm_btn_y)

        cleared = self._wait_for(
            lambda s: s.get("overlayVisible") is False and s.get("stagedCount") == 0,
            timeout_s=5.0,
        )
        self.assertEqual(cleared["stagedCount"], 0)
        self.assertFalse(cleared["overlayVisible"])

        # Guardrail: files on disk MUST NOT be deleted after dismiss all.
        self.assertEqual(self._run_user(check_cmd).strip(), "ALL_EXIST")

        self._run_user("pkill -x jolla-settings >/dev/null 2>&1 || true")

    def test_02_notification_mode(self) -> None:
        self._dbus_call("dismiss")
        self._dbus_call("setMode", "string:notification")

        photo_name = f"e2e_notif_{int(time.time())}.png"
        photo_path = self._drop_camera_photo(photo_name)

        status = self._wait_for(lambda s: s.get("lastPhotoPath") == photo_path, timeout_s=6.0)
        self.assertFalse(status["overlayVisible"])
        time.sleep(0.8)
        self._capture_full_screenshot(OUT_DIR / "04_notification_mode.png")

    def test_03_embedded_snapshare_page_opens_and_simulates_photo(self) -> None:
        self._dbus_call("setMode", "string:overlay")
        self._dbus_call("dismiss")

        pids = self._launch_snapshare_page(wait_s=2.5)
        self.assertTrue(bool(pids), f"{APP_NAME} failed to start")
        self._capture_full_screenshot(OUT_DIR / "05_embedded_snapshare_page.png")

        sim_path = self._dbus_call("simulatePhoto")
        self.assertTrue(sim_path.endswith(".png"), f"Unexpected simulatePhoto output: {sim_path}")

        status = self._wait_for(
            lambda s: s.get("overlayVisible") is True and s.get("lastPhotoPath") == sim_path,
            timeout_s=6.0,
        )
        self.assertTrue(status["overlayVisible"])
        self._capture_full_screenshot(OUT_DIR / "06_embedded_page_with_overlay.png")
        self._dbus_call("dismiss")
        self._stop_sailtoys()

    def _drop_image_at(self, remote_path: str) -> str:
        cmd = f"""python3 - <<'PYEOF'
import os, struct, zlib
os.makedirs(os.path.dirname({remote_path!r}), exist_ok=True)
w, h = 240, 180
raw = b''.join(b'\\x00' + b'\\x22\\x88\\xcc\\xff' * w for _ in range(h))
def chunk(t, d):
    return struct.pack('!I', len(d)) + t + d + struct.pack('!I', zlib.crc32(t + d) & 0xffffffff)
png = (
    b'\\x89PNG\\r\\n\\x1a\\n'
    + chunk(b'IHDR', struct.pack('!IIBBBBB', w, h, 8, 6, 0, 0, 0))
    + chunk(b'IDAT', zlib.compress(raw))
    + chunk(b'IEND', b'')
)
with open({remote_path!r}, 'wb') as f:
    f.write(png)
print('OK')
PYEOF"""
        out = self._run_user(cmd).strip()
        self.assertEqual(out, "OK")
        return remote_path

    def test_04_monitors_downloads_and_nested_user_dirs_and_rejects_inaccessible(self) -> None:
        self._dbus_call("dismiss")
        self._dbus_call("setMode", "string:overlay")

        nested_dir = "/home/defaultuser/Documents/SnapShareWatchTest"
        locked_dir = "/home/defaultuser/Documents/SnapShareLockedTest"
        dl_photo = f"/home/defaultuser/Downloads/e2e_dl_{int(time.time())}.png"
        nested_photo = f"{nested_dir}/e2e_nested_{int(time.time())}.png"

        self._run_user(
            f"mkdir -p {nested_dir!r} {locked_dir!r} /home/defaultuser/Downloads && "
            f"chmod 000 {locked_dir!r}"
        )
        try:
            self._run_user(
                "gdbus call --session --dest org.bitsandpixels.snapshare "
                "--object-path /org/bitsandpixels/snapshare "
                "--method org.bitsandpixels.snapshare.setWatchedDirs "
                f"\"['/home/defaultuser/Downloads', '{nested_dir}', '{locked_dir}', '/root']\""
            )
            status = self._wait_for(
                lambda s: "/home/defaultuser/Downloads" in s.get("watchedDirs", [])
                and nested_dir in s.get("watchedDirs", []),
                timeout_s=5.0,
            )
            watched = status.get("watchedDirs", [])
            self.assertIn("/home/defaultuser/Downloads", watched)
            self.assertIn(nested_dir, watched)
            self.assertNotIn(locked_dir, watched)
            self.assertNotIn("/root", watched)

            # Dropping an image into Downloads triggers SnapShare overlay.
            self._drop_image_at(dl_photo)
            st1 = self._wait_for(
                lambda s: s.get("overlayVisible") is True
                and dl_photo in s.get("stagedImages", []),
                timeout_s=6.0,
            )
            self.assertEqual(st1["stagedCount"], 1)

            # Dropping an image into a nested user folder also triggers SnapShare.
            self._drop_image_at(nested_photo)
            st2 = self._wait_for(
                lambda s: nested_photo in s.get("stagedImages", []),
                timeout_s=6.0,
            )
            self.assertEqual(st2["stagedCount"], 2)
        finally:
            self._dbus_call("dismiss")
            self._run_user(
                "gdbus call --session --dest org.bitsandpixels.snapshare "
                "--object-path /org/bitsandpixels/snapshare "
                "--method org.bitsandpixels.snapshare.setWatchedDirs "
                "\"['/home/defaultuser/Pictures/Camera']\""
            )
            self._run_user(
                f"chmod 700 {locked_dir!r} >/dev/null 2>&1 || true; "
                f"rm -rf {locked_dir!r} {nested_dir!r} {dl_photo!r}"
            )


if __name__ == "__main__":
    unittest.main()
