# SailToys (`harbour-sailtoys`)

Native Sailfish OS Silica manager for `systemd --user` services ("toys" and background user daemons).

## Features

- **Unified User Service Grid**: Merges `systemctl --user list-units` and `list-unit-files` (excluding template `@.service` units), highlighting SailToys (`harbour-sailtoys-*`, `snapshare`, `X-SailToys`, or units matching installed app icons) first.
- **Quick Tile Controls**: Start, stop, and restart user services directly from each tile without opening the detail view, with live status badges and `Auto` pills for enabled units.
- **Unit Detail & Auto-Start**: Inspect `systemctl --user show` metadata, control service state, toggle `"Automatic start on login"` (`enable`/`disable`), and inspect unit logs.
- **Sailfish `SplitMode=none` Journal Support**: Queries `journalctl _UID=<uid> _SYSTEMD_USER_UNIT=<unit>` first (falling back to `journalctl --user -u <unit>`).

## Build & Test

- Sync / verify version: `./scripts/sync-version.sh --check`
- Build & run SFDK unit tests + RPM checks: `./scripts/sfdk-build.sh`
- Run headless emulator E2E UI tests: `./scripts/sfdk-test-ui-headless.sh --build`
