#!/usr/bin/env python3
"""Automated E2E UI tests for harbour-sailtoys on the SFDK emulator.

Usage:
  ./scripts/sfdk-test-ui.sh --setup
  SAILTOYS_INSTALL=1 ./scripts/sfdk-test-ui.sh
  ./scripts/sfdk-test-ui-headless.sh --build
"""

import glob
import json
import os
import subprocess
import sys
import time
import unittest
from pathlib import Path
from typing import Dict, List, Tuple

ROOT_DIR = Path(__file__).resolve().parent.parent.parent
sys.path.insert(0, str(ROOT_DIR / "scripts"))

from sfdk_ui import APP_BIN, APP_NAME, EmulatorUI  # noqa: E402

DUMMY_UNIT = "harbour-sailtoys-testdummy.service"
DUMMY_UNIT_PATH = f"~/.config/systemd/user/{DUMMY_UNIT}"
DUMMY_LOG_MARKER = "SAILTOYS_E2E_LOG_MARKER"
SNAPSHARE_UNIT = "harbour-sailtoys-snapshare-daemon.service"

_OUT_DIR_ENV = os.environ.get("SAILTOYS_UI_OUT_DIR", "").strip()
OUT_DIR = Path(_OUT_DIR_ENV) if _OUT_DIR_ENV else ROOT_DIR / "build" / "ui-test"
if not OUT_DIR.is_absolute():
    OUT_DIR = ROOT_DIR / OUT_DIR


class SailToysLayout:
    """Device-pixel coordinates derived from live Screen + Theme metrics."""

    def __init__(self, geom: Dict[str, int], theme: Dict[str, float]):
        self.w = float(geom["width"])
        self.h = float(geom["height"])
        self.t = theme

        self.xs = theme["itemSizeExtraSmall"]
        self.sm = theme["itemSizeSmall"]
        self.md = theme["itemSizeMedium"]
        self.lg = theme["itemSizeLarge"]
        self.pad_s = theme["paddingSmall"]
        self.pad_m = theme["paddingMedium"]
        self.icon_lg = theme.get("iconSizeLarge", round(64 * theme.get("pixelRatio", 1.5)))

        is_landscape = self.w > self.h
        self.cols = 3 if is_landscape else 2
        self.cell_w = self.w / self.cols
        self.cell_h = round(self.cell_w * 1.15)
        self.header_h = self.sm if is_landscape else self.lg

        # UnitDetailPage positions
        # Summary block sits below PageHeader + pad_m.
        summary_est_h = max(self.icon_lg, self.md * 1.15)
        btn_row_y = self.header_h + self.pad_m + summary_est_h + self.pad_m + 0.5 * self.sm
        self.detail_start_btn = (self.w * 0.18, btn_row_y)
        self.detail_stop_btn = (self.w * 0.50, btn_row_y)
        self.detail_restart_btn = (self.w * 0.82, btn_row_y)
        self.detail_open_btn = (
            self.w * 0.50,
            self.header_h + self.pad_m + summary_est_h + self.pad_m + self.sm + self.pad_m + 0.5 * self.sm,
        )
        self.detail_autostart_switch = (
            self.w * 0.45,
            self.header_h + self.pad_m + summary_est_h + self.pad_m + self.sm + self.pad_m + 0.5 * self.md,
        )

    def tile_body(self, index: int) -> Tuple[float, float]:
        col = index % self.cols
        row = index // self.cols
        x0 = col * self.cell_w
        y0 = self.header_h + row * self.cell_h
        return (x0 + self.cell_w * 0.5, y0 + (self.cell_h - self.xs) * 0.45)

    def tile_play_stop_btn(self, index: int) -> Tuple[float, float]:
        col = index % self.cols
        row = index // self.cols
        x0 = col * self.cell_w
        y0 = self.header_h + row * self.cell_h
        return (x0 + self.cell_w * 0.25, y0 + self.cell_h - self.pad_s * 0.5 - self.xs * 0.5)

    def tile_restart_btn(self, index: int) -> Tuple[float, float]:
        col = index % self.cols
        row = index // self.cols
        x0 = col * self.cell_w
        y0 = self.header_h + row * self.cell_h
        return (x0 + self.cell_w * 0.75, y0 + self.cell_h - self.pad_s * 0.5 - self.xs * 0.5)


class SailToysUITest(unittest.TestCase):
    ui: EmulatorUI
    layout: SailToysLayout
    dummy_index: int = 0
    snapshare_index: int = 0

    @classmethod
    def setUpClass(cls):
        OUT_DIR.mkdir(parents=True, exist_ok=True)
        cls.ui = EmulatorUI()
        cls.ui.ensure_running()
        if os.environ.get("SFDK_UI_AUTO_SETUP", "").lower() in ("1", "true", "yes", "on"):
            cls.ui.ensure_setup()
        cls.ui.wake()

        if os.environ.get("SAILTOYS_INSTALL") == "1":
            rpms = sorted(glob.glob(str(
                ROOT_DIR / "build" / "i486" / "RPMS" / f"{APP_NAME}-*.i486.rpm"
            )))
            if not rpms:
                rpms = sorted(glob.glob(str(ROOT_DIR / "RPMS" / f"{APP_NAME}-*.i486.rpm")))
            rpms = [p for p in rpms if "debuginfo" not in p and "debugsource" not in p]
            assert rpms, f"No {APP_NAME} i486 RPM found in build/i486/RPMS/ or RPMS/"
            cls.ui.ssh_run(
                "root",
                "for p in harbour-sailtoys-snapshare snapshare; do rpm -e \"$p\" >/dev/null 2>&1 || true; done",
            )
            print(cls.ui.install_rpms(rpms))

        cls.ui.run_remote(
            'export DBUS_SESSION_BUS_ADDRESS="unix:path=/run/user/$(id -u)/dbus/user_bus_socket"; '
            'export XDG_RUNTIME_DIR="/run/user/$(id -u)"; '
            'export WAYLAND_DISPLAY="../../display/wayland-0"; '
            'systemctl --user daemon-reload && '
            'systemctl --user restart harbour-sailtoys-snapshare-daemon.service && '
            'sleep 1.0 && '
            'gdbus call --session --dest org.bitsandpixels.snapshare '
            '--object-path /org/bitsandpixels/snapshare '
            '--method org.bitsandpixels.snapshare.setWatchedDirs '
            '"[\'/home/defaultuser/Pictures/Camera\']" >/dev/null'
        )

        cls._setup_dummy_service()
        cls.dummy_index = cls._detect_toy_tile_index(DUMMY_UNIT)
        cls.snapshare_index = cls._detect_toy_tile_index(SNAPSHARE_UNIT)

        geom = cls.ui.geometry()
        theme = cls.ui.theme_metrics()
        cls.layout = SailToysLayout(geom, theme)
        (OUT_DIR / "device_info.json").write_text(
            json.dumps(
                {"geometry": geom, "theme": theme, "dummy_index": cls.dummy_index},
                indent=2,
            )
        )

        cls.ui.run_remote("pkill -f '[s]ailjail.*harbour-sailtoys' >/dev/null 2>&1 || true")
        pids = cls.ui.launch(direct=True, wait_s=3.5)
        assert pids, "harbour-sailtoys did not start"
        time.sleep(1.5)

    @classmethod
    def tearDownClass(cls):
        cls.ui.stop()
        cls._cleanup_dummy_service()

    @classmethod
    def _setup_dummy_service(cls):
        unit_content = (
            "[Unit]\n"
            "Description=SailToys E2E Test Dummy Service\n"
            "X-SailToys=true\n\n"
            "[Service]\n"
            "Type=simple\n"
            f"ExecStart=/bin/sh -c 'echo {DUMMY_LOG_MARKER}; while true; do sleep 5; done'\n"
            "Restart=no\n\n"
            "[Install]\n"
            "WantedBy=default.target\n"
        )
        cls.ui.ssh_run(
            cls.ui.ssh_user,
            f"mkdir -p ~/.config/systemd/user && cat > {DUMMY_UNIT_PATH} && "
            f"systemctl --user daemon-reload && "
            f"systemctl --user enable --now {DUMMY_UNIT}",
            stdin_data=unit_content,
        )
        time.sleep(1.0)

    @classmethod
    def _cleanup_dummy_service(cls):
        try:
            cls.ui.ssh_run(
                cls.ui.ssh_user,
                f"systemctl --user disable --now {DUMMY_UNIT} >/dev/null 2>&1 || true; "
                f"rm -f {DUMMY_UNIT_PATH}; "
                "systemctl --user daemon-reload >/dev/null 2>&1 || true",
            )
        except Exception:
            pass

    @classmethod
    def _detect_toy_tile_index(cls, target_unit: str) -> int:
        # Toys are sorted first alphabetically by displayName (stripped harbour-sailtoys-).
        out = cls.ui.run_remote(
            "systemctl --user list-units --type=service --all --no-pager --plain --no-legend; "
            "systemctl --user list-unit-files --type=service --no-pager --no-legend"
        )
        toy_names: List[str] = []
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
        for idx, (_, u) in enumerate(toy_names):
            if u == target_unit:
                return idx
        return 0

    def shot(self, name: str) -> Path:
        local_path = OUT_DIR / f"{name}.png"
        remote_shot = f"/home/defaultuser/Pictures/Screenshots/sailtoys_test_{name}_{int(time.time() * 1000)}.png"
        self.ui.ssh_run(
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
                "scp", "-q", "-i", self.ui.ssh_key,
                "-o", "StrictHostKeyChecking=no", "-o", "UserKnownHostsFile=/dev/null",
                "-P", str(self.ui.ssh_port),
                f"{self.ui.ssh_user}@{self.ui.ssh_host}:{remote_shot}",
                str(local_path),
            ],
            check=True,
        )
        self.ui.ssh_run("root", f"rm -f {remote_shot}")
        return local_path

    def tap(self, xy: Tuple[float, float], wait: float = 0.6):
        self.ui.click(xy[0], xy[1], duration_ms=80)
        time.sleep(wait)

    def service_active_state(self) -> str:
        return self.ui.run_remote(
            f"systemctl --user is-active {DUMMY_UNIT} || true"
        ).strip()

    def service_enabled_state(self) -> str:
        return self.ui.run_remote(
            f"systemctl --user is-enabled {DUMMY_UNIT} || true"
        ).strip()

    def pid(self) -> str:
        return self.ui.run_remote(f"pgrep -f '^{APP_BIN}' | head -1 || true").strip()

    def test_01_grid_and_tile_controls(self):
        pid_before = self.pid()
        self.assertTrue(pid_before, "app should be running")
        self.assertEqual(self.service_active_state(), "active")

        self.shot("01_grid_main")

        # Tap Stop button on the dummy tile -> stops service without leaving MainPage
        self.tap(self.layout.tile_play_stop_btn(self.dummy_index), wait=1.2)
        self.assertEqual(self.service_active_state(), "inactive")

        # Tap Start button on the dummy tile -> starts service again
        self.tap(self.layout.tile_play_stop_btn(self.dummy_index), wait=1.2)
        self.assertEqual(self.service_active_state(), "active")

        # Tap Restart button on the dummy tile -> keeps service active
        self.tap(self.layout.tile_restart_btn(self.dummy_index), wait=1.2)
        self.assertEqual(self.service_active_state(), "active")

        self.shot("02_after_service_control")
        self.assertEqual(self.pid(), pid_before)

    def test_02_unit_detail_autostart(self):
        pid_before = self.pid()

        # Open UnitDetailPage by tapping the tile body
        self.tap(self.layout.tile_body(self.dummy_index), wait=1.5)
        self.shot("03_unit_detail")

        # Toggle auto-start checkbox (currently enabled -> disabled -> enabled)
        initial_enabled = self.service_enabled_state()
        self.assertEqual(initial_enabled, "enabled")

        self.tap(self.layout.detail_autostart_switch, wait=1.2)
        self.assertEqual(self.service_enabled_state(), "disabled")

        self.tap(self.layout.detail_autostart_switch, wait=1.2)
        self.assertEqual(self.service_enabled_state(), "enabled")

        # Scroll down to verify unit details section
        self.ui.scroll("down", distance=450, duration_ms=320)
        time.sleep(0.6)
        self.shot("04_unit_details")
        self.assertEqual(self.pid(), pid_before)

    def test_03_tile_opens_embedded_snapshare_ui_and_pulley_opens_config(self):
        # Verify SnapShare ships no standalone GUI binary or launcher .desktop file,
        # only the daemon binary and embedded SailToys QML page.
        check_out = self.ui.run_remote(
            "test ! -e /usr/bin/harbour-sailtoys-snapshare && "
            "test ! -e /usr/share/applications/harbour-sailtoys-snapshare.desktop && "
            "grep -q '^NoDisplay=true$' /usr/share/applications/harbour-sailtoys-snapshare-share.desktop && "
            "grep -q '^X-Share-Methods=snapshare' /usr/share/applications/harbour-sailtoys-snapshare-share.desktop && "
            "test -x /usr/bin/harbour-sailtoys-snapshare-daemon && "
            "test -f /usr/share/harbour-sailtoys/toys/snapshare/SnapSharePage.qml && "
            "test -f /usr/share/harbour-sailtoys/toys/snapshare/SnapShareAboutPage.qml && "
            "test -f /usr/share/harbour-sailtoys/toys/snapshare/SnapShareConfigurePage.qml && "
            "echo PACKAGING_OK"
        ).strip()
        self.assertEqual(check_out, "PACKAGING_OK")

        pid_before = self.pid()
        self.assertTrue(bool(pid_before))

        # Swipe back in the header/top area (above TextArea) to pop UnitDetailPage -> MainPage
        self.ui.swipe(
            self.layout.w * 0.20,
            self.layout.h * 0.14,
            self.layout.w * 0.85,
            self.layout.h * 0.14,
            duration_ms=280,
        )
        time.sleep(1.0)

        # Tapping SnapShare's tile on MainPage opens its embedded UI page inside SailToys.
        self.tap(self.layout.tile_body(self.snapshare_index), wait=1.5)
        self.shot("05_snapshare_opened_from_tile")
        self.assertEqual(self.pid(), pid_before)
        external_ui = self.ui.run_remote(
            "pgrep -f '/usr/bin/[h]arbour-sailtoys-snapshare($| )' || true"
        ).strip()
        self.assertEqual(external_ui, "", "SnapShare UI should run inside SailToys, not a separate binary")

        # Pull down on SnapSharePage to open the pulley menu, then tap "Configure" (2nd item).
        self.ui.swipe(
            self.layout.w * 0.50,
            self.layout.h * 0.58,
            self.layout.w * 0.50,
            self.layout.h * 0.58 + self.layout.sm * 4.7,
            duration_ms=900,
            steps=42,
        )
        time.sleep(0.8)
        self.tap((self.layout.w * 0.50, self.layout.sm * 2.55), wait=1.2)
        self.shot("05b_snapshare_configure")

        # Toggle Screenshots switch on SnapShareConfigurePage (2nd TextSwitch under Quick folders).
        screenshots_switch_y = self.layout.h * 0.255
        self.tap((self.layout.w * 0.50, screenshots_switch_y), wait=1.0)
        snap_status_raw = self.ui.run_remote(
            'DBUS_SESSION_BUS_ADDRESS="unix:path=/run/user/$(id -u)/dbus/user_bus_socket" '
            'dbus-send --session --print-reply=literal --dest=org.bitsandpixels.snapshare '
            '/org/bitsandpixels/snapshare org.bitsandpixels.snapshare.statusJson'
        ).strip()
        snap_status = json.loads(snap_status_raw)
        self.assertIn("/home/defaultuser/Pictures/Screenshots", snap_status.get("watchedDirs", []))

        # Toggle Screenshots back off, then open "Add folder" from PullDownMenu to verify
        # FolderPickerDialog opens at the user's home directory tree (showing Downloads, etc.).
        self.tap((self.layout.w * 0.50, screenshots_switch_y), wait=0.8)
        self.ui.swipe(
            self.layout.w * 0.50,
            self.layout.h * 0.58,
            self.layout.w * 0.50,
            self.layout.h * 0.58 + self.layout.sm * 3.8,
            duration_ms=850,
            steps=38,
        )
        time.sleep(0.8)
        # 2nd item in SnapShareConfigurePage PullDownMenu is "Add folder" (below "Reset to default").
        self.tap((self.layout.w * 0.50, self.layout.sm * 2.55), wait=1.2)
        self.shot("05b_folder_picker_home")

        # Pick "Downloads" (3rd row in FolderPickerDialog: Desktop, Documents, Downloads),
        # then accept the dialog via right-to-left swipe to add /home/defaultuser/Downloads.
        self.tap((self.layout.w * 0.50, self.layout.h * 0.24), wait=1.0)
        self.ui.swipe(
            self.layout.w * 0.85,
            self.layout.h * 0.50,
            self.layout.w * 0.15,
            self.layout.h * 0.50,
            duration_ms=280,
        )
        time.sleep(1.2)
        snap_status_raw = self.ui.run_remote(
            'DBUS_SESSION_BUS_ADDRESS="unix:path=/run/user/$(id -u)/dbus/user_bus_socket" '
            'dbus-send --session --print-reply=literal --dest=org.bitsandpixels.snapshare '
            '/org/bitsandpixels/snapshare org.bitsandpixels.snapshare.statusJson'
        ).strip()
        snap_status = json.loads(snap_status_raw)
        self.assertIn("/home/defaultuser/Downloads", snap_status.get("watchedDirs", []))

        # Toggle Downloads quick switch (3rd TextSwitch) to restore default watched folders (Camera only),
        # then go back to SnapSharePage.
        downloads_switch_y = self.layout.h * 0.32
        self.tap((self.layout.w * 0.50, downloads_switch_y), wait=0.8)
        self.ui.swipe(
            self.layout.w * 0.20,
            self.layout.h * 0.14,
            self.layout.w * 0.85,
            self.layout.h * 0.14,
            duration_ms=280,
        )
        time.sleep(1.0)

        # Pull down on SnapSharePage to open the pulley menu, then tap "About" (1st item).
        self.ui.swipe(
            self.layout.w * 0.50,
            self.layout.h * 0.58,
            self.layout.w * 0.50,
            self.layout.h * 0.58 + self.layout.sm * 4.7,
            duration_ms=900,
            steps=42,
        )
        time.sleep(0.8)
        self.tap((self.layout.w * 0.50, self.layout.sm * 1.90), wait=1.2)
        self.shot("05c_snapshare_about")

        # Swipe back twice: SnapShareAboutPage -> SnapSharePage -> MainPage.
        for _ in range(2):
            self.ui.swipe(
                self.layout.w * 0.20,
                self.layout.h * 0.14,
                self.layout.w * 0.85,
                self.layout.h * 0.14,
                duration_ms=280,
            )
            time.sleep(0.9)

        # Open Configuration from MainPage PullDownMenu (3 items: Search, Configuration, Refresh).
        pull_start_y = self.layout.h * 0.55
        pull_end_y = pull_start_y + self.layout.sm * 3.5
        self.ui.swipe(
            self.layout.w * 0.50,
            pull_start_y,
            self.layout.w * 0.50,
            pull_end_y,
            duration_ms=800,
            steps=40,
        )
        time.sleep(1.5)
        self.shot("06_configuration_page")

        # Tap SnapShare row on ConfigurationPage -> opens UnitDetailPage (configuration).
        row_y = self.layout.header_h + (self.snapshare_index + 0.5) * self.layout.md
        self.tap((self.layout.w * 0.50, row_y), wait=1.5)
        self.shot("07_snapshare_config_detail")

        # Verify Open button on UnitDetailPage also pushes SnapShare's embedded UI inside SailToys.
        self.tap(self.layout.detail_open_btn, wait=1.5)
        self.assertEqual(self.pid(), pid_before)
        self.shot("08_snapshare_opened_from_config")


if __name__ == "__main__":
    unittest.main()
