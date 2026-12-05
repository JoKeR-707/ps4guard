# PS4Guard

[![CI](https://github.com/JoKeR-707/ps4guard/actions/workflows/ci.yml/badge.svg)](https://github.com/JoKeR-707/ps4guard/actions/workflows/ci.yml)
[![License: GPL v3](https://img.shields.io/badge/License-GPLv3-blue.svg)](LICENSE)
[![Platform: PS4 GoldHEN](https://img.shields.io/badge/Platform-PS4%20(GoldHEN)-1d4ed8.svg)](#install)
[![Ko-fi](https://img.shields.io/badge/Support-Ko--fi-ff5e5b.svg?logo=ko-fi&logoColor=white)](https://ko-fi.com/joker_707)

PS4Guard is a C++17 background daemon and local web UI for parental controls, playtime limits, and app filtering on jailbroken PS4 consoles running GoldHEN. It runs as a standalone process, boots automatically through GoldHEN AutoRun, and serves its mobile web panel over your LAN on port `8844`.

## Screenshots

### Companion PKG (`1920x1080`, `libSceVideoOut` + `libSceFreeType`)

![PS4Guard Companion Setup Screen](docs/screenshots/companion-screen.png)

### Web / PWA Panel (Dark Mode, English & Arabic)

| Dashboard & Timers | App Filter (Blacklist / Whitelist) | Playtime & 24/7 Schedule |
| :---: | :---: | :---: |
| ![PWA Dashboard](docs/screenshots/pwa-dashboard.png) | ![PWA Apps](docs/screenshots/pwa-apps.png) | ![PWA Schedule](docs/screenshots/pwa-schedule.png) |

#### Accounts, Roles & PS4 Notifications

![PWA Accounts & Notifications](docs/screenshots/pwa-accounts-notifications.png)

## Features

- **One-time PKG installer and boot auto-start:** Install `PSGD00001.pkg` once, run it from an Admin profile, and press `X`. It installs the daemon, copies the AutoRun ELF to `/data/payloads/ps4guard.elf`, registers it under `[AutoRun]` in `/data/GoldHEN/payloads.ini` (alongside a fallback PRX in `/data/GoldHEN/plugins/`), and displays a QR code for your phone. After that, GoldHEN launches PS4Guard on every reboot without a PC.
- **Multi-user profiles:** Scans local PS4 accounts from `/user/home` and `SceUserService` with their real usernames. Nothing is hardcoded. On first boot, a 3-step setup flow on your phone lets you set an Admin PIN and assign each console profile as Admin, Managed, or Unassigned.
- **Blacklist and Whitelist modes:** Switch between Blacklist and Whitelist per managed user without losing either list. The PS4 Internet Browser (`NPXS20102`) is blocked natively via `sceUserServiceSetParentalBrowser`. Admin accounts, `SceShellUI`, system `NPXS2xxxx` processes, and `/system/vsh/app/*` daemons are always exempt. You can also restrict specific title IDs (such as `PSGD00001`) to Admin accounts globally via `global_blocked_apps`.
- **Playtime budgets, breaks, and schedules:** Set per-user daily limits, session limits with cooldown breaks, allowed time windows (including overnight ranges) or a 24/7 toggle, plus one-off timers for the active game, scheduled account locks, and quick Terminate / Lock / `+15m` / `+30m` actions.
- **Monotonic clock tracking & USB kill-switch:** Playtime and cooldown timers track elapsed time using `CLOCK_MONOTONIC` (`ClockGuard`) and flush atomically to `/data/ps4guard/state.json`. Rest Mode suspend gaps are ignored instead of being billed as play time. Plugging in a FAT32/exFAT USB drive with an empty `disable_guard.flag` file in the root pauses enforcement and restores browser access right away.
- **PS4 on-screen notifications:** Reads the console language via `sceSystemServiceParamGetInt` (Arabic or English, with manual override), looks up game titles from `param.sfo`, batches multi-app policy edits with a 4-second cooldown, and uses the system icon URI (`cxml://psnotification/tex_icon_system`).
- **Local PIN auth:** The Admin PIN is hashed with Argon2id (Monocypher) plus a 128-bit random salt, rate-limited against brute force, and exchanged for short-lived Bearer tokens.

## Architecture

The core enforcement logic, JSON storage, auth manager, and HTTP router live in `ps4guard_core` behind an `ISystemHal` interface. On PS4 it links against `OrbisSystemHal`; on Linux hosts it builds against a mock HAL so the full test suite runs under ASan and UBSan without a console.

```text
+------------------------------------------------------------------------+
|                         PlayStation 4 (LAN)                            |
|                                                                        |
|  Boot: GoldHEN [AutoRun] (/data/GoldHEN/payloads.ini)                  |
|        + fallback PRX (/data/GoldHEN/plugins/ps4guard_boot.prx)        |
|                                 |                                      |
|                                 v                                      |
|  +-----------------------+       +----------------------------------+  |
|  | OrbisSystemHal        |<----->| GuardEngine (~1 Hz tick loop)    |  |
|  | - SceUserService      |       | - Multi-user budgets & cooldowns |  |
|  | - KERN_PROC_PROC scan |       | - Blacklist / Whitelist resolver |  |
|  | - sceKernelGetAppInfo |       | - Active-app & lock timers       |  |
|  | - lazy sceLncUtilKill |       | - ClockGuard (CLOCK_MONOTONIC)   |  |
|  | - param.sfo scanner   |       | - Diff-based PS4 notifications   |  |
|  +-----------------------+       +-----------------+----------------+  |
|                                                    |                   |
|  +-----------------------+       +-----------------v----------------+  |
|  | /data/ps4guard/       |<----->| HttpServer + ApiRouter (:8844)   |  |
|  | - auth.json (Argon2id)|       | - REST /api/v1/* (Bearer auth)   |  |
|  | - policy.json         |       | - Static PWA (/data/ps4guard/www)|  |
|  | - state.json (atomic) |       | - Path traversal guard           |  |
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

- **Lowered scheduling priority:** `elfldr` spawns payloads under `SCHED_RR`. On startup the daemon drops back to `SCHED_OTHER` and `nice(10)` so it does not compete with games or `SceShellUI`.
- **Throttled process scanning:** While a game is running, the daemon rechecks the cached PID with a single `sceKernelGetAppInfo` call and limits full `KERN_PROC_PROC` sysctl scans to every 3 seconds. It switches to 1-second scans only when a managed user is on the Home Screen launching an app, so blocked titles close on the splash screen.
- **User event draining and grace window:** Every tick drains `sceUserServiceGetEvent`. Whenever a login, logout, or account switch happens, a 5-second grace window pauses IPC and sysctl calls so `SceShellCore` finishes session teardown cleanly.
- **Lazy LncUtil init:** `sceLncUtilInitialize()` is never held open on boot; it is only called when an app actually needs to be terminated.

### Repository Layout

- `daemon/include/`, `daemon/src/`: C++17 core (`GuardEngine`, `ClockGuard`, `AuthManager`, `StateStore`, `HttpServer`, `ApiRouter`, `sfo_parser`) and `OrbisSystemHal` (`orbis_hal.cpp`).
- `daemon/ps4/main.cpp`: PS4 daemon entry point (priority drop, PID file, crash logging, shutdown handling).
- `daemon/tests/`: Host unit and HTTP API integration tests (ASan + UBSan).
- `plugin/`: GoldHEN fallback bootstrapper PRX (`ps4guard_boot.prx`).
- `companion/`: One-time setup PKG (`PSGD00001.pkg`) using `libSceVideoOut`, `libSceFreeType`, `qrcodegen`, Admin account check, `KERN_PROC_PROC` process stop, and uninstall.
- `web/`: Vanilla HTML/CSS/JS PWA (~130 KB total, English and Arabic, no frontend build step).
- `scripts/env.sh`: Local toolchain environment helper.

## Install

1. Copy `PSGD00001.pkg` to a USB drive or `/data/pkg/`, then install it via **GoldHEN -> Package Installer**.
2. Open **PS4Guard** from an Admin account on the PS4 and press **`X`** (Install & Start):
   - Copies the daemon, web files, and fallback PRX to `/data/ps4guard/`, `/data/payloads/ps4guard.elf`, and `/data/GoldHEN/plugins/`.
   - Adds `/user/data/payloads/ps4guard.elf = 1` under `[AutoRun]` in `/data/GoldHEN/payloads.ini` (and registers `[NPXS20001]` in `plugins.ini`) without modifying your existing entries.
   - Starts the daemon and shows a QR code with `http://<PS4-IP>:8844`.
3. Scan the QR code from a phone on the same Wi-Fi network and finish the 3-step setup (Admin PIN, Admin accounts, Managed accounts). You can also add the page to your phone's Home Screen as a PWA.

**Uninstall:** Open PS4Guard from an Admin account, press **`△`**, and confirm with **`X`**. This stops all running PS4Guard processes, restores browser access for managed users, removes only PS4Guard's lines from `payloads.ini` and `plugins.ini`, and deletes `/data/ps4guard/`, `/data/payloads/ps4guard.elf`, and `ps4guard_boot.prx`. After that, delete the app from the PS4 Home Screen.

**USB Kill-Switch:** Put an empty `disable_guard.flag` file on the root of a FAT32/exFAT USB drive and plug it into the PS4 to pause enforcement (and skip auto-start on boot).

## Building

### Host Build & Tests (Linux / WSL2)

```bash
# Needs clang, cmake, ninja, and dependencies in .env/deps/ (see .github/workflows/ci.yml)
source scripts/env.sh
cmake -S daemon -B daemon/build -G Ninja -DCMAKE_BUILD_TYPE=Debug -DPS4GUARD_ENABLE_SANITIZERS=ON
cmake --build daemon/build -j
ctest --test-dir daemon/build --output-on-failure -V

make -C companion host-test
node --check web/app.js
```

### PS4 Cross-Compilation (Daemon ELF + PRX + Companion PKG)

Requires `ps4-payload-sdk`, `OpenOrbis PS4 Toolchain`, `GoldHEN Plugins SDK`, and `ps4-payload-elfldr` set up under `.env/toolchain/` and exported via `scripts/env.sh`:

```bash
source scripts/env.sh

# 1. PS4 daemon ELF
cmake -S daemon -B daemon/build-ps4 -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="$PS4_PAYLOAD_SDK/cmake/toolchain-ps4.cmake" \
  -DPS4GUARD_DRY_RUN=OFF
cmake --build daemon/build-ps4 -j
strip --strip-unneeded -o daemon/build-ps4/ps4guard.stripped.elf daemon/build-ps4/ps4guard.elf

# 2. GoldHEN fallback PRX
make -C plugin clean all

# 3. Companion PKG -> companion/build/PSGD00001.pkg
make -C companion clean all
```

## API

All control endpoints live under `/api/v1`:

| Endpoint | Auth | Purpose |
| --- | --- | --- |
| `GET /api/v1/health` | Public | Daemon health and version |
| `GET /api/v1/auth/status` | Public | Setup completion and PIN rotation state |
| `GET /api/v1/setup/users` | Setup-only | Lists local PS4 accounts during initial setup (`403` once done) |
| `POST /api/v1/setup/complete` | Setup-only | Saves initial Admin PIN and account roles (`403` once done) |
| `POST /api/v1/auth/login` | Public | Verifies Argon2id PIN (with lockout) and returns a Bearer token |
| `POST /api/v1/auth/pin` | Bearer | Changes Admin PIN and revokes existing sessions |
| `GET /api/v1/status` | Bearer | Active user, foreground app, budgets, timers, and system language |
| `GET /api/v1/system/users` | Bearer | Local PS4 profiles, login state, and assigned roles |
| `GET /api/v1/system/apps` | Bearer | Installed games and homebrew parsed from `param.sfo` |
| `GET / PUT /api/v1/policy` | Bearer | Reads or atomically updates user policies, notifications, and `global_blocked_apps` |
| `POST /api/v1/users/:uid/bonus` | Bearer | Adds bonus seconds (and extends an active app timer) |
| `POST /api/v1/users/:uid/lock` | Bearer | Locks or unlocks a managed account |
| `POST /api/v1/users/:uid/app-timer` | Bearer | Sets or cancels a timer for the foreground app |
| `POST /api/v1/users/:uid/lock-timer` | Bearer | Schedules or cancels an account lock |
| `POST /api/v1/apps/terminate` | Bearer | Closes the foreground app |
| `POST /api/v1/time/sync` | Bearer | Syncs wall clock from the parent device |
| `POST /api/v1/notifications/test` | Bearer | Sends a test notification to the PS4 screen |
| `GET /api/v1/audit` | Bearer | Recent enforcement and admin activity |
| `POST /api/v1/system/shutdown` | Bearer | Flushes state and stops the daemon |

## License

PS4Guard is licensed under the **GNU General Public License v3.0 (GPL-3.0)**. See [LICENSE](LICENSE) for the full license text and [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) for third-party component attributions.

### Legal Disclaimer

PS4Guard is an independent open-source homebrew project intended for personal parental control and console management on user-owned PS4 hardware. PlayStation, PS4, and Sony Interactive Entertainment are registered trademarks of Sony Interactive Entertainment Inc. This project is not affiliated with or endorsed by Sony Interactive Entertainment Inc., and does not include or distribute any proprietary Sony SDKs, keys, or binaries.
