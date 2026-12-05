# PS4Guard

[![CI](https://github.com/JoKeR-707/ps4guard/actions/workflows/ci.yml/badge.svg)](https://github.com/JoKeR-707/ps4guard/actions/workflows/ci.yml)
[![License: GPL v3](https://img.shields.io/badge/License-GPLv3-blue.svg)](LICENSE)
[![Platform: PS4 GoldHEN](https://img.shields.io/badge/Platform-PS4%20(GoldHEN)-1d4ed8.svg)](#install)
[![Ko-fi](https://img.shields.io/badge/Support-Ko--fi-ff5e5b.svg?logo=ko-fi&logoColor=white)](https://ko-fi.com/joker_707)

PS4Guard is a local parental control, playtime limiter, and app filter daemon for jailbroken PlayStation 4 consoles running GoldHEN. It runs in the background as a standalone C++17 process, starts on boot through GoldHEN AutoRun, and serves a mobile web UI on port `8844` over your LAN.

---

## Screenshots

### PS4 Companion App (`1920x1080`, `libSceVideoOut` + `libSceFreeType`)

![PS4Guard Companion Setup Screen](docs/screenshots/companion-screen.png)

### Web / PWA Control Panel (Dark Mode, English LTR & Arabic RTL)

| Live Status & Timers | App Filter (Blacklist / Whitelist) | Playtime & 24/7 Schedule |
| :---: | :---: | :---: |
| ![PWA Dashboard](docs/screenshots/pwa-dashboard.png) | ![PWA Apps](docs/screenshots/pwa-apps.png) | ![PWA Schedule](docs/screenshots/pwa-schedule.png) |

#### Accounts, Roles & PS4 Notifications

![PWA Accounts & Notifications](docs/screenshots/pwa-accounts-notifications.png)

---

## Features

- **One-time PKG install and boot auto-start:** Install `PSGD00001.pkg` once, open it on an Admin profile, and press `X`. It writes the daemon files, adds `/user/data/payloads/ps4guard.elf = 1` to `/data/GoldHEN/payloads.ini` under `[AutoRun]` (plus a fallback `ps4guard_boot.prx` entry), starts the daemon, and displays a QR code for your phone. After that, PS4Guard starts on its own every time GoldHEN loads.
- **Multi-user accounts:** Reads local console profiles from `/user/home` and `SceUserService` with their actual usernames. Each account can be set to Admin (never restricted), Managed (independent limits and app rules), or Unassigned from the first-run setup wizard or the Users tab.
- **Blacklist, Whitelist, and browser blocking:** Keep separate Blacklist and Whitelist sets per managed user and switch between them without losing either list. Blocks the PS4 Web Browser (`NPXS20102`) directly through `sceUserServiceSetParentalBrowser`. Supports a global Admin-only blocklist (`global_blocked_apps`, including `PSGD00001`), while exempting Admin accounts, `SceShellUI`, system `NPXS2xxxx` processes, and `/system/vsh/app/*` daemons.
- **Playtime limits, breaks, schedules, and quick timers:** Configure daily caps, per-session limits with forced break cooldowns, and either 24/7 play or a daily allowed time window (overnight ranges supported). Also includes a one-off countdown timer for whichever game is currently open, scheduled account lock, and instant Close / Lock / `+15m` / `+30m` actions.
- **Monotonic clock accounting and USB kill-switch:** Session and break timers are anchored to `CLOCK_MONOTONIC` (`ClockGuard`) and saved atomically to `/data/ps4guard/state.json`, so manual date changes do not bypass limits and Rest Mode jumps are not counted as playtime. Plugging in a FAT32/exFAT USB drive with an empty `disable_guard.flag` file in the root pauses enforcement immediately and restores browser access.
- **PS4 screen notifications:** Reads the console language via `sceSystemServiceParamGetInt` (Arabic or English, with manual override), resolves real game titles from `param.sfo`, groups multi-app edits into one notification with a 4-second cooldown, and uses the system notification icon (`cxml://psnotification/tex_icon_system`).
- **Local PIN auth:** Admin PINs are hashed with Argon2id (Monocypher) and a 128-bit random salt, with brute-force lockout and Bearer session tokens over LAN. Nothing phones home.

---

## Architecture

The portable C++17 core (`ps4guard_core`) is separated from Orbis OS syscalls (`OrbisSystemHal`) behind `ISystemHal`, so the enforcement engine, state storage, auth manager, and HTTP router can be built and tested natively on Linux under ASan and UBSan.

```text
+------------------------------------------------------------------------+
|                         PlayStation 4 (LAN)                            |
|                                                                        |
|  Boot: GoldHEN [AutoRun] (/data/GoldHEN/payloads.ini)                  |
|        + fallback bootstrapper (/data/GoldHEN/plugins/ps4guard_boot.prx)|
|                                 |                                      |
|                                 v                                      |
|  +-----------------------+       +----------------------------------+  |
|  | OrbisSystemHal        |<----->| GuardEngine (~1 Hz tick loop)    |  |
|  | - SceUserService      |       | - Multi-user budgets & cooldowns |  |
|  | - KERN_PROC_PROC scan |       | - Blacklist / Whitelist resolver |  |
|  | - sceKernelGetAppInfo |       | - Active-app & lock quick timers |  |
|  | - lazy sceLncUtilKill |       | - ClockGuard (CLOCK_MONOTONIC)   |  |
|  | - param.sfo scanner   |       | - Diff-based PS4 notifications   |  |
|  +-----------------------+       +-----------------+----------------+  |
|                                                    |                   |
|  +-----------------------+       +-----------------v----------------+  |
|  | /data/ps4guard/       |<----->| HttpServer + ApiRouter (:8844)   |  |
|  | - auth.json (Argon2id)|       | - REST /api/v1/* (Bearer auth)   |  |
|  | - policy.json         |       | - Static PWA (/data/ps4guard/www)|  |
|  | - state.json (atomic) |       | - Path traversal check           |  |
|  +-----------------------+       +-----------------+----------------+  |
+----------------------------------------------------|-------------------+
                                                     | HTTP (Local Wi-Fi)
                                                     v
                                       +---------------------------+
                                       | Phone / Browser PWA       |
                                       | http://<PS4-IP>:8844      |
                                       +---------------------------+
```

### How it stays stable on Orbis OS

- **Normal scheduling priority:** `elfldr` spawns payloads under `SCHED_RR`. On startup, `ps4guard.elf` drops back to `SCHED_OTHER` with `nice(10)` so it does not compete with games or `SceShellUI`.
- **Adaptive process scanning:** While a game is running, the daemon rechecks the cached game PID with a single `sceKernelGetAppInfo` call and only runs a full `KERN_PROC_PROC` sysctl every 3 seconds. When a managed user is on the Home Screen, scanning speeds up to 1 second so blocked apps are caught on the splash screen.
- **Event draining and transition grace:** Continuously drains `sceUserServiceGetEvent` and pauses enforcement/IPC for 5 seconds on user login, logout, or profile switch so `SceShellCore` can finish session changes cleanly.
- **Lazy LncUtil init:** `sceLncUtilInitialize()` is not called at boot; it is only opened when an app actually needs to be closed.

### Repository Layout

- `daemon/include/` & `daemon/src/`: Portable C++17 core (`GuardEngine`, `ClockGuard`, `AuthManager`, `StateStore`, `HttpServer`, `ApiRouter`, `sfo_parser`) and the Orbis HAL (`orbis_hal.cpp`).
- `daemon/ps4/main.cpp`: PS4 daemon entry point, priority setup, PID handling, and crash logging.
- `daemon/tests/`: Host unit and HTTP integration tests (ASan + UBSan).
- `plugin/`: Fallback GoldHEN bootstrapper (`ps4guard_boot.prx`).
- `companion/`: PS4 setup PKG (`PSGD00001.pkg`) using `libSceVideoOut`, `libSceFreeType`, `qrcodegen`, Admin check, `KERN_PROC_PROC` stop, and full uninstall.
- `web/`: Plain HTML/CSS/JS PWA (~130 KB total, EN/AR, no build step or frontend frameworks).
- `scripts/env.sh`: Local toolchain path setup.

---

## Install

1. Copy `PSGD00001.pkg` from the [Releases](https://github.com/JoKeR-707/ps4guard/releases) page to a USB drive (or `/data/pkg/`) and install it via **GoldHEN -> Package Installer**.
2. Open **PS4Guard** from an Admin profile on the PS4 and press **`X` (Install & Start)**:
   - Installs `/data/ps4guard/` (daemon, web files, `elfldr.bin`), `/data/payloads/ps4guard.elf`, and `/data/GoldHEN/plugins/ps4guard_boot.prx`.
   - Registers `/user/data/payloads/ps4guard.elf = 1` in `/data/GoldHEN/payloads.ini` and `ps4guard_boot.prx=true` in `/data/GoldHEN/plugins.ini` without modifying your other plugins or payloads.
   - Starts the daemon and displays a QR code with `http://<PS4-IP>:8844`.
3. Scan the QR code from a phone on the same Wi-Fi network and finish the 3-step setup wizard (create Admin PIN, select Admin account(s), select Managed account(s)). You can also add the page to your phone's Home Screen as a PWA.

**Uninstall:** Open PS4Guard from an Admin account, press **`△`**, and confirm with **`X`**. It stops any running PS4Guard processes, restores web browser access for managed accounts, removes only PS4Guard's entries from `payloads.ini` and `plugins.ini`, and deletes `/data/ps4guard/`, `/data/payloads/ps4guard.elf`, and `ps4guard_boot.prx`. After that, delete the app from the PS4 Home Screen.

**USB Kill-Switch:** Put an empty file named `disable_guard.flag` at the root of a FAT32/exFAT USB drive and plug it into the PS4 to pause enforcement (and skip startup on boot).

---

## Building

### Host Build & Tests (Linux / WSL2)

Needs `clang`, `cmake`, `ninja`, and the pinned `nlohmann/json` and `Monocypher` files in `.env/deps/` (see [.github/workflows/ci.yml](.github/workflows/ci.yml)).

```bash
source scripts/env.sh
cmake -S daemon -B daemon/build -G Ninja -DCMAKE_BUILD_TYPE=Debug -DPS4GUARD_ENABLE_SANITIZERS=ON
cmake --build daemon/build -j
ctest --test-dir daemon/build --output-on-failure -V

make -C companion host-test
node --check web/app.js
```

### PS4 Cross-Compilation (Daemon ELF + PRX + Companion PKG)

Needs `ps4-payload-sdk`, `OpenOrbis PS4 Toolchain`, `GoldHEN Plugins SDK`, and `ps4-payload-elfldr` set up via `scripts/env.sh`:

```bash
source scripts/env.sh

# 1. Build PS4 daemon ELF
cmake -S daemon -B daemon/build-ps4 -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="$PS4_PAYLOAD_SDK/cmake/toolchain-ps4.cmake" \
  -DPS4GUARD_DRY_RUN=OFF
cmake --build daemon/build-ps4 -j
strip --strip-unneeded -o daemon/build-ps4/ps4guard.stripped.elf daemon/build-ps4/ps4guard.elf

# 2. Build fallback GoldHEN plugin
make -C plugin clean all

# 3. Build Companion PKG -> companion/build/PSGD00001.pkg
make -C companion clean all
```

---

## API

All routes live under `/api/v1` on port `8844`.

| Endpoint | Auth | Purpose |
| --- | --- | --- |
| `GET /api/v1/health` | Public | Liveness check and daemon version |
| `GET /api/v1/auth/status` | Public | Reports whether initial setup or PIN rotation is required |
| `GET /api/v1/setup/users` | Setup-only | Lists local PS4 profiles during first-run setup (`403` once done) |
| `POST /api/v1/setup/complete` | Setup-only | Sets initial Admin PIN and account roles (`403` once done) |
| `POST /api/v1/auth/login` | Public | Verifies Argon2id PIN (with lockout) and returns a Bearer token |
| `POST /api/v1/auth/pin` | Bearer | Changes Admin PIN and invalidates old sessions |
| `GET /api/v1/status` | Bearer | Active user, active app, timers, and playtime budgets |
| `GET /api/v1/system/users` | Bearer | Local PS4 accounts with login state and assigned roles |
| `GET /api/v1/system/apps` | Bearer | Installed games and homebrew read from `param.sfo` |
| `GET / PUT /api/v1/policy` | Bearer | Read or atomically replace multi-user policy and notification settings |
| `POST /api/v1/users/:uid/bonus` | Bearer | Add bonus seconds (also extends an active app timer) |
| `POST /api/v1/users/:uid/lock` | Bearer | Lock or unlock a managed account immediately |
| `POST /api/v1/users/:uid/app-timer` | Bearer | Set or cancel a countdown timer on the foreground app |
| `POST /api/v1/users/:uid/lock-timer` | Bearer | Schedule or cancel an automatic account lock |
| `POST /api/v1/apps/terminate` | Bearer | Close the current foreground app |
| `POST /api/v1/time/sync` | Bearer | Sync wall clock time from the parent's device |
| `POST /api/v1/notifications/test` | Bearer | Send a test notification to the PS4 screen |
| `GET /api/v1/audit` | Bearer | Recent enforcement and admin events |
| `POST /api/v1/system/shutdown` | Bearer | Flush state to disk and stop the daemon |

---

## License

PS4Guard is licensed under the **GNU General Public License v3.0 (GPL-3.0)**. See [LICENSE](LICENSE) for the full text and [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) for third-party credits and licenses.

## Disclaimer

PS4Guard is an independent open-source homebrew project for parental control and personal administration on user-owned PlayStation 4 hardware. PlayStation, PS4, and Sony Interactive Entertainment are registered trademarks of Sony Interactive Entertainment Inc. This project is not affiliated with or endorsed by Sony Interactive Entertainment Inc., and does not include or distribute any proprietary Sony SDKs, keys, or binaries.
