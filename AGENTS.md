# AGENTS.md — SailToys (`harbour-sailtoys`)

This file defines the engineering principles and conventions for AI agents and contributors working on **SailToys**, a native Sailfish OS Silica manager and collection of background utilities ("toys").

---

## 1. Repository & Build Workflow

- **Target platform**: Sailfish OS 5.x (Qt 5.6, Sailfish Silica 1.0, Wayland/Lipstick, `systemd --user`).
- **Packaging**: Single consolidated RPM per architecture (`aarch64`, `armv7hl`, `i486`) defined in `rpm/harbour-sailtoys.spec`. Do not split toys into separate subpackage RPMs.
- **Version sync**: `VERSION` is the single source of truth (`./scripts/sync-version.sh --check`).
- **Build & unit tests**: Run `./scripts/sfdk-build.sh` (runs unit tests on `i486`, builds all 3 architectures, and runs `sfdk check -s rpmlint,rpmspec` — must pass with **0 errors and 0 warnings**).
- **Emulator E2E UI tests**: Run `SAILTOYS_INSTALL=1 SNAPSHARE_INSTALL=1 ./scripts/sfdk-test-ui.sh` (or `./scripts/sfdk-test-ui-headless.sh --build`).

---

## 2. Low-Power Coding Principles

SailToys includes 24/7 background daemons and a cover-enabled Silica UI running on battery-powered Sailfish OS phones. Every change must strictly follow **event-based execution**, **coalesced timers**, and the **race-to-sleep** principle.

### 2.1 Event-Based Execution (Zero Polling)
- **No polling loops, no repeating timers, no busy waits.** Never use `repeat: true` timers or periodic background refreshes.
- **No `QProcess` spawning** for runtime monitoring or control; use asynchronous `QtDBus` APIs (`org.freedesktop.systemd1`, `com.nokia.mce`, `org.freedesktop.Notifications`, etc.).
- **Filesystem monitoring**: Use Linux `inotify` directly (`inotify_init1(IN_NONBLOCK | IN_CLOEXEC)`) with minimal event masks (`IN_CLOSE_WRITE | IN_MOVED_TO | IN_DELETE_SELF | IN_MOVE_SELF` — avoid noisy `IN_CREATE`/`IN_MODIFY` bursts). Do **not** watch user trees recursively (which hits `.cache`/`.local` and wastes watches/wakeups).
- **Disable idle notifiers**: Start `QSocketNotifier` disabled until at least one watch exists, and disable it immediately whenever the watch map becomes empty (including after `IN_DELETE_SELF`/`IN_MOVE_SELF`/`IN_IGNORED`).

### 2.2 Coalesced Timers
- **Single-shot only**: Every timer must be `setSingleShot(true)` (C++) or `repeat: false` (QML).
- **Coarse timer types**: Always use `Qt::CoarseTimer` (UI debounce / short retries) or `Qt::VeryCoarseTimer` (seconds-scale teardown / fallbacks).
- **Minimum interval `>= 20 ms`**: In Qt 5, intervals `< 20 ms` are silently promoted to `Qt::PreciseTimer` (hrtimer wakeups). Keep UI coalescing timers at `30–50 ms` or higher.
- **Shared & bounded retries**: Never allocate an unbounded number of per-file/per-item `QTimer`s; share a single coalesced timer over a capped pending map and coalesce nearby due items into one wakeup.
- **Cancel on completion**: Every safety fallback timer (e.g., D-Bus job timeouts) must be stored, stopped, and deleted as soon as the normal completion event arrives or the owner is destroyed.

### 2.3 Race-to-Sleep & Zero Idle Wakeups
- **On-demand D-Bus subscriptions**:
  - Unsubscribe from `org.freedesktop.systemd1.Manager` (`Unsubscribe`) and disconnect its signal match rules whenever the UI app is inactive/minimized (`!appActive`) and no control calls/jobs are in flight. Re-subscribe and refresh on resume.
  - In 24/7 daemons, connect `com.nokia.mce.signal.display_status_ind` **only** when an overlay is active or eligible to be shown, and connect `org.freedesktop.Notifications` (`ActionInvoked` / `NotificationClosed`) **only** while a notification ID is live. Disconnect immediately once idle.
  - Disconnect toy-daemon signals and clear `QDBusServiceWatcher` watched services whenever the toy's UI page or app is inactive.
- **Filter signals early**: Drop irrelevant unit/file events before scheduling refreshes or touching disk.
- **No reply wakeups for fire-and-forget D-Bus calls**: Use `QDBusConnection::call(msg, QDBus::NoBlock)` when no reply is needed (`Subscribe`, `Unsubscribe`, `StartUnit`, `StopUnit`, setters, `dismiss`). For `asyncCall()`, always attach a `QDBusPendingCallWatcher` that calls `deleteLater()`.
- **Lazy GPU / Wayland / QML lifecycles**:
  - Background daemons start with no `QQuickView`. Create `QQuickView` lazily only when displaying UI, with `setPersistentOpenGLContext(false)` and `setPersistentSceneGraph(false)`.
  - Check MCE display status asynchronously before creating a new overlay `QQuickView` so background events while the screen is off never instantiate a Wayland/GL surface.
  - Release hidden overlay views promptly via `Qt::VeryCoarseTimer` (and immediately on `display_status_ind == "off"`), calling `engine->clearComponentCache()`, `close()`, `releaseResources()`, and `deleteLater()`.
  - Wrap collapsible QML panels and dialogs in lazy `Loader`s (`active: ...`), stop QML timers/animations when hidden or when `!Qt.application.active`, and suppress Wayland input-mask updates during active drag gestures.
- **Minimize flash I/O and UI churn**:
  - Pre-index icon and toy directories once per metadata refresh, reuse unit file metadata when `(fragmentPath, mtimeMs)` is unchanged, and skip `ListUnitFiles` on runtime-only unit state changes.
  - Bound thumbnail decoding with `asynchronous: true`, explicit `sourceSize`, and `cache: true` (view release clears the cache on dismiss).
  - Split QML `Q_PROPERTY` `NOTIFY` signals (avoid catch-all `stateChanged` that rebuilds unrelated `Repeater`s) and update `QAbstractListModel` incrementally (`dataChanged` instead of `beginResetModel`).
  - Handle `SIGINT`/`SIGTERM` in daemons using an async-signal-safe self-pipe (`socketpair`, `volatile sig_atomic_t`, `errno` save/restore, RAII cleanup) so shutdown never deadlocks until systemd `SIGKILL`.

---

## 3. Toys Design Principles

### 3.1 Architecture & Packaging
- **Single launcher entry**: Toys MUST NOT appear as standalone icons in the Sailfish OS application launcher. SailToys (`harbour-sailtoys.desktop`) is the sole user-facing launcher entry. Any auxiliary `.desktop` files required by system integration (such as `Sailfish.Share` targets) must set `NoDisplay=true`.
- **Headless daemon + embedded Silica UI**:
  - Each toy's background logic runs as a dedicated CLI/headless `systemd --user` service named `harbour-sailtoys-<toy>-daemon.service` with `X-SailToys=true` and `X-SailToys-Page=<toy>/<Page>.qml`.
  - Each toy's UI lives as embedded Silica QML under `/usr/share/harbour-sailtoys/toys/<toy>/` backed by a lightweight QML C++ plugin (`harbour.sailtoys.<toy>`) talking to the daemon over session D-Bus.
  - Keep toy UIs modular under `toys/<toy>/` so adding or removing a toy requires minimal wiring in the host app.
- **Navigation**:
  - Tapping a toy's tile in SailToys opens its embedded UI page directly (`pageStack.push(uiPageUrl)`).
  - Service-level management (autostart, unit details, start/stop/restart) remains accessible from SailToys' **Configuration** pulley menu item and per-tile quick buttons.
  - Inside a toy's UI page, expose **Configure** (toy-specific settings) and **About** (plain-language usage overview) in the pulley menu.

### 3.2 User Experience & Silica Conventions
- **Plain, user-friendly copy**: Write concise, everyday language. Never expose internal API or system terminology (such as `systemd --user`, `CATEGORY=notification`, `D-Bus`, or Silica component names) in user-facing labels.
- **Streamlined UI**: Keep the main toy page focused on current status and primary controls. Put detailed options (e.g., watched folders) on the toy's **Configure** page and short step-by-step instructions on its **About** page.
- **Cover consistency**: The cover shows SailToys toy statistics (`running` / `total` / `errors`) rather than raw system service counts, with zero timers and zero animations.
- **Silica native components**: Prefer native `Sailfish.Silica`, `Sailfish.Pickers`, and `Sailfish.Share` components over custom widgets where appropriate.

### 3.3 Data Safety & Filesystem Access
- **Non-destructive by default**: Toys that watch, stage, or proxy user files (like SnapShare) **MUST NOT delete user files** from the filesystem and should **avoid copying files** (hold lightweight paths/metadata in memory, capped to a bounded list).
- **Accessible user directories**: Allow users to browse and monitor any accessible directory in their home directory tree (`StandardPaths.home`, including `Downloads`, `Documents`, `Pictures`, nested folders, etc.).
- **Explicit validation**: Normalize paths (expanding `~`), verify directory existence and `R_OK | X_OK` access before adding watches, avoid silently creating arbitrary nonexistent paths outside standard user defaults, and show clear inline feedback if a selected folder cannot be accessed.

---

## 4. Localization Principles

All UI strings must be written for clean, accurate translation into multiple languages (including languages with complex plural rules and longer word lengths).

### 4.1 String Extraction & Composition
- **Wrap every user-visible string**: Use `qsTr("...")` in QML and `QObject::tr("...")` (or `QCoreApplication::translate("Context", "...")`) in C++ for all labels, headers, buttons, menu items, switches, dialogs, notifications, and error/status messages.
- **Never concatenate translated fragments**: Always use full sentences with numbered Qt placeholders (`%1`, `%2`, …) and `.arg(...)` so translators can reorder clauses according to target-language grammar.
  - Good: `qsTr("Cannot monitor %1: folder is not accessible").arg(path)`
  - Bad: `qsTr("Cannot monitor ") + path + qsTr(": folder is not accessible")`
- **Keep technical values untranslated**: Never wrap internal keys (`"overlay"`, `"notification"`, `"both"`), D-Bus interfaces/paths, systemd unit names, MIME types, file paths, or QML `objectName`s in `qsTr()`/`tr()`. Always separate internal enum/key values from displayed text.

### 4.2 Plurals & Context
- **Use Qt plural forms**: Whenever a string depends on a count, use Qt's `%n` plural syntax instead of `count === 1 ? ... : ...` conditionals so languages with 3+ plural categories (e.g., Polish, Czech, Russian, Arabic) translate grammatically:
  - QML: `qsTr("Remove %n image(s) from SnapShare? Files on disk will not be deleted.", "", count)`
  - C++: `tr("%n SailToys service(s)", "", count)`
- **Add translator comments for ambiguous terms**: Prefix short or context-dependent labels (`"Mode"`, `"Auto"`, `"Open"`, `"Dismiss"`, `"Status"`) with `//:` comments explaining their UI role and length constraints.

### 4.3 Layout & Locale Formatting
- **Design for text expansion**: Translated strings may be 30–50% longer than English. Avoid hardcoded pixel widths for text labels or buttons; use `wrapMode: Text.Wrap`, `elide: Text.ElideRight` / `ElideMiddle`, or `TruncationMode.Fade` so labels never clip or overflow in portrait mode or on the cover.
- **Locale-aware formatting**: Format dates, times, and numbers using locale-aware Qt/Silica helpers (`QLocale`, `Format.formatDate`, `Qt.formatDateTime`) rather than hardcoded English templates.
- **Source language & translation files**:
  - Keep source strings in clear, concise US English with sentence case (Sailfish Silica style: `"Start automatically on login"`, `"Add folder"`, `"Reset to default"`).
  - Store translation catalogs under `translations/` as `<app>-<locale>.ts`, compile to `.qm` with `lrelease` during CMake build, install under `/usr/share/harbour-sailtoys/translations`, and load via `QTranslator` using `QLocale::system()`.
