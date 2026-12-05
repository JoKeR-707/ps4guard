# PS4Guard

[![CI](https://github.com/JoKeR-707/ps4guard/actions/workflows/ci.yml/badge.svg)](https://github.com/JoKeR-707/ps4guard/actions/workflows/ci.yml)
[![License: GPL v3](https://img.shields.io/badge/License-GPLv3-blue.svg)](LICENSE)
[![Platform: PS4 GoldHEN](https://img.shields.io/badge/Platform-PS4%20(GoldHEN)-1d4ed8.svg)](#quick-start-ps4-users)
[![Ko-fi](https://img.shields.io/badge/Support-Ko--fi-ff5e5b.svg?logo=ko-fi&logoColor=white)](https://ko-fi.com/joker_707)

**PS4Guard** is a self-hosted C++17 parental control, playtime enforcement, and application filtering daemon for jailbroken PlayStation 4 consoles running GoldHEN. It runs silently in the background as an isolated process, starts automatically on boot via GoldHEN AutoRun, and exposes a local mobile-first Web/PWA dashboard on port `8844` with zero external cloud dependencies.

---

## Screenshots

### PS4 Companion App (`1920×1080` Native `VideoOut` + `libSceFreeType`)

![PS4Guard Companion Setup Screen](docs/screenshots/companion-screen.png)

### Mobile Web / PWA Control Panel (Dark Mode, English LTR & Arabic RTL)

| Live Dashboard & Timers | App Filter (Blacklist / Whitelist) | Playtime & 24/7 Schedule |
| :---: | :---: | :---: |
| ![PWA Dashboard](docs/screenshots/pwa-dashboard.png) | ![PWA Apps](docs/screenshots/pwa-apps.png) | ![PWA Schedule](docs/screenshots/pwa-schedule.png) |

#### Multi-User Roles & Smart PS4 Screen Notifications

![PWA Accounts & Notifications](docs/screenshots/pwa-accounts-notifications.png)

---

## Key Capabilities

- **One-Time Setup & Silent Boot Auto-Start:** Install `PSGD00001.pkg` once, press `X` from an Admin account, and scan the QR code. After setup, GoldHEN launches `ps4guard.elf` automatically on every reboot via `/data/GoldHEN/payloads.ini` (`[AutoRun]`) with a fallback GoldHEN bootstrapper plugin (`ps4guard_boot.prx`). No PC or reopening the PKG is required.
- **Zero-Hardcoding Multi-User Management:** Automatically discovers all local PS4 profiles (`/user/home` + `SceUserService`) with real console usernames. Assign accounts as **Admin** (always exempt), **Managed** (independent budgets, schedules, and filters), or **Unassigned** through the first-run onboarding wizard or the **Users** tab.
- **Blacklist / Whitelist & Native Browser Control:** Switch independently between Blacklist and Whitelist modes without losing either list. Blocks the PS4 Web Browser (`NPXS20102`) natively via `sceUserServiceSetParentalBrowser`, supports global Admin-only blocked titles (`global_blocked_apps`, including `PSGD00001`), and automatically exempts Admin profiles, `SceShellUI`, system `NPXS2xxxx` services, and `/system/vsh/app/*` daemons.
- **Playtime Budgets, Breaks, Curfew & Quick Timers:** Per-user daily total limit, per-session limit with mandatory break cooldown, 24/7 Full-Time toggle or daily allowed-hours schedule (supporting overnight ranges), one-off active-app countdown timers, scheduled account lock timers, and instant Terminate / Lock / `+15m` / `+30m` overrides.
- **Anti-Tamper Timekeeping & Hardware Safety:** Playtime and cooldown accounting is anchored to `CLOCK_MONOTONIC` (`ClockGuard`) and persisted atomically to `/data/ps4guard/state.json`. Large Rest Mode suspend jumps are never billed as gameplay. Includes an instant hardware **USB Kill-Switch** (`disable_guard.flag`).
- **Smart PS4 Screen Notifications:** Auto-detects PS4 system language (`sceSystemServiceParamGetInt`, Arabic/English with manual override), uses real game titles parsed from `param.sfo`, batches multi-app edits into a single notice with a 4-second anti-spam rate limit, and renders with the native system icon (`cxml://psnotification/tex_icon_system`).
- **Hardened Local Authentication:** Admin PIN is hashed with Argon2id (Monocypher) + 128-bit random salt, guarded by brute-force lockout, and exchanged for short-lived Bearer tokens over LAN.

---

## Architecture

PS4Guard strictly decouples portable enforcement and control-plane logic (`ps4guard_core`) from Orbis OS syscalls (`OrbisSystemHal`) so the full engine, storage codec, authentication manager, and HTTP router compile and run on Linux hosts under ASan + UBSan without a PS4 console.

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
|  | - state.json (atomic) |       | - Path traversal protection      |  |
|  +-----------------------+       +-----------------+----------------+  |
+----------------------------------------------------|-------------------+
                                                     | HTTP (Local Wi-Fi)
                                                     v
                                       +---------------------------+
                                       | Phone / Browser PWA       |
                                       | http://<PS4-IP>:8844      |
                                       +---------------------------+
```

### Stability & Low-Overhead Design on Orbis OS

- **Normal Priority:** Drops from `elfldr`'s real-time `SCHED_RR` back to `SCHED_OTHER` + `nice(10)` on boot so gameplay and `SceShellUI` are never preempted.
- **Adaptive Kernel Scanning:** During gameplay, revalidates the cached game PID with a single `sceKernelGetAppInfo` syscall and throttles full `KERN_PROC_PROC` walks to every 3 seconds. Switches to 1-second scanning only while a managed user is on the Home Screen launching a title so blocked apps terminate on the splash screen.
- **Event Draining & Grace Window:** Continuously drains `sceUserServiceGetEvent` and enforces a 5-second transition grace window on user login/logout/switch so `SceShellCore` completes session transitions with zero competing IPC.
- **Lazy LncUtil Initialization:** `sceLncUtilInitialize()` is never held open at boot and is only invoked when an application actually requires termination.

### Repository Layout

- `daemon/include/` & `daemon/src/` — Portable C++17 core (`GuardEngine`, `ClockGuard`, `AuthManager`, `StateStore`, `HttpServer`, `ApiRouter`, `sfo_parser`) and Orbis OS HAL (`orbis_hal.cpp`).
- `daemon/ps4/main.cpp` — PS4 daemon entry point (priority lowering, PID lifecycle, crash diagnostics, clean shutdown).
- `daemon/tests/` — Host unit and HTTP API integration test suites (ASan + UBSan).
- `plugin/` — GoldHEN fallback bootstrapper plugin (`ps4guard_boot.prx`).
- `companion/` — One-time PS4 Companion PKG (`PSGD00001.pkg`) using `libSceVideoOut`, `libSceFreeType`, `qrcodegen`, Admin account guard, `KERN_PROC_PROC` clean stop, and full uninstall.
- `web/` — Zero-dependency Vanilla HTML/CSS/JS PWA (~75 KB total, EN/AR).
- `scripts/env.sh` — Local toolchain environment helper.

---

## Quick Start (PS4 Users)

1. **Install the Companion PKG:** Copy `PSGD00001.pkg` to a USB drive (or `/data/pkg/`) and install it via **GoldHEN -> Package Installer**.
2. **Run One-Time Setup:** Launch **PS4Guard** from an Admin profile on your PS4 and press **`X` (Install & Start)**:
   - Installs daemon binaries, Web/PWA assets, and `ps4guard_boot.prx`.
   - Registers `/user/data/payloads/ps4guard.elf = 1` under `[AutoRun]` in `/data/GoldHEN/payloads.ini` (and `[NPXS20001]` in `plugins.ini`) while leaving all existing entries untouched.
   - Starts the service immediately and shows a **QR Code** + `http://<PS4-IP>:8844`.
3. **Complete Phone Setup:** Scan the QR code on a phone connected to the same Wi-Fi network and complete the 3-step onboarding wizard (set Admin PIN, pick Admin account(s), pick Managed account(s)). Optionally tap **Add to Home Screen** to install as a PWA.

From that point on, PS4Guard starts automatically in the background whenever GoldHEN loads.

- **Full Uninstall:** Open PS4Guard from an Admin account, press **`△`**, and confirm with **`X`**. This stops all running PS4Guard processes, restores native web browser access for managed accounts, removes only PS4Guard's entries from `payloads.ini` and `plugins.ini`, and deletes `/data/ps4guard/`, `/data/payloads/ps4guard.elf`, and `ps4guard_boot.prx`. Then delete the app from the PS4 Home Screen.
- **USB Emergency Kill-Switch:** Place an empty file named `disable_guard.flag` in the root of any FAT32/exFAT USB drive and plug it into the PS4 to immediately pause enforcement and restore browser access (and skip startup on boot).

---

## Building from Source (Developers)

### Host Build & Tests (Linux / WSL2)

```bash
# Requires clang, cmake, ninja, and pinned dependencies in .env/deps/ (see .github/workflows/ci.yml)
source scripts/env.sh
cmake -S daemon -B daemon/build -G Ninja -DCMAKE_BUILD_TYPE=Debug -DPS4GUARD_ENABLE_SANITIZERS=ON
cmake --build daemon/build -j
ctest --test-dir daemon/build --output-on-failure -V

make -C companion host-test
node --check web/app.js
```

### Full PS4 Cross-Compilation (Daemon ELF + Boot PRX + Companion PKG)

Requires `ps4-payload-sdk`, `OpenOrbis PS4 Toolchain`, `GoldHEN Plugins SDK`, and `ps4-payload-elfldr` configured via `scripts/env.sh`:

```bash
source scripts/env.sh

# 1. Build PS4 daemon ELF
cmake -S daemon -B daemon/build-ps4 -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="$PS4_PAYLOAD_SDK/cmake/toolchain-ps4.cmake" \
  -DPS4GUARD_DRY_RUN=OFF
cmake --build daemon/build-ps4 -j
strip --strip-unneeded -o daemon/build-ps4/ps4guard.stripped.elf daemon/build-ps4/ps4guard.elf

# 2. Build GoldHEN fallback bootstrapper PRX
make -C plugin clean all

# 3. Build Companion PKG -> companion/build/PSGD00001.pkg
make -C companion clean all
```

---

## REST API Overview (`/api/v1`)

| Endpoint | Auth | Purpose |
| --- | --- | --- |
| `GET /api/v1/health` | Public | Daemon liveness & version |
| `GET /api/v1/auth/status` | Public | Setup completion & PIN rotation status |
| `GET /api/v1/setup/users` | Setup-only | Discovers local PS4 profiles during onboarding (`403` after setup) |
| `POST /api/v1/setup/complete` | Setup-only | Sets initial Admin PIN and account roles (`403` after setup) |
| `POST /api/v1/auth/login` | Public | Verifies Argon2id PIN (with lockout) and issues Bearer token |
| `POST /api/v1/auth/pin` | Bearer | Rotates Admin PIN and revokes prior sessions |
| `GET /api/v1/status` | Bearer | Live console state, real PS4 usernames, active app, timers, budgets |
| `GET /api/v1/system/users` | Bearer | All local PS4 accounts with login state and assigned roles |
| `GET /api/v1/system/apps` | Bearer | Installed games & homebrew parsed read-only from `param.sfo` |
| `GET / PUT /api/v1/policy` | Bearer | Read or atomically update multi-user policy, notifications, and `global_blocked_apps` |
| `POST /api/v1/users/:uid/bonus` | Bearer | Grant bonus playtime seconds (also extends active app timer) |
| `POST /api/v1/users/:uid/lock` | Bearer | Immediately lock or unlock a managed account |
| `POST /api/v1/users/:uid/app-timer` | Bearer | Set or cancel a countdown timer for the foreground application |
| `POST /api/v1/users/:uid/lock-timer` | Bearer | Schedule or cancel an automatic account lock |
| `POST /api/v1/apps/terminate` | Bearer | Terminate the current foreground application immediately |
| `POST /api/v1/time/sync` | Bearer | Sync authoritative wall clock from parent device |
| `POST /api/v1/notifications/test` | Bearer | Send a live test notification to the PS4 screen |
| `GET /api/v1/audit` | Bearer | Recent enforcement and administration audit log |
| `POST /api/v1/system/shutdown` | Bearer | Flush runtime state and stop the daemon cleanly |

---

## License & Third-Party Notices

PS4Guard is free software released under the **GNU General Public License v3.0 (GPL-3.0)**. See [LICENSE](LICENSE) for the full license text and [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) for attributions and licenses of all third-party libraries and toolchains.

## Legal Disclaimer

PS4Guard is an independent open-source homebrew project intended solely for legitimate parental control and personal console administration on user-owned PlayStation 4 hardware. **PlayStation**, **PS4**, and **Sony Interactive Entertainment** are registered trademarks of Sony Interactive Entertainment Inc. This project is not affiliated with, endorsed by, or sponsored by Sony Interactive Entertainment Inc., and does not include or distribute any proprietary Sony SDKs, keys, or copyrighted binaries.
