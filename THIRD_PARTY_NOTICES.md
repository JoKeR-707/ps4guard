# Third-Party Notices

PS4Guard is licensed under the **GNU General Public License v3.0 (GPL-3.0)** (see [LICENSE](LICENSE)) and incorporates or builds against the following open-source components:

| Component | Author / Project | License | Role in PS4Guard |
| --- | --- | --- | --- |
| **ps4-payload-elfldr** (`elfldr.bin`) | John Törnblom (`ps4-payload-dev`) | GNU GPLv3+ | Spawns `ps4guard.elf` in an isolated external process on PS4 |
| **ps4-payload-sdk** | John Törnblom (`ps4-payload-dev`) | GNU GPLv3+ | Cross-compilation toolchain & Orbis syscall/library bindings for the daemon ELF |
| **OpenOrbis PS4 Toolchain** | OpenOrbis Team | GNU GPLv3 / MIT | Cross-compilation toolchain, `create-fself`, `create-gp4`, and `PkgTool.Core` for the Companion PKG & PRX |
| **GoldHEN Plugins SDK** | SiSTR0, ctn123, OSM-Made, jocover, bucanero, OpenOrbis Team | MIT / GPL-compatible | Sandbox escape (`sys_sdk_jailbreak` / `sys_sdk_unjailbreak`) and PRX CRT in the Companion app & boot plugin |
| **QR Code generator library (`qrcodegen`)** | Project Nayuki | MIT License | On-device QR code matrix generation in `companion/third_party/qrcodegen/` |
| **nlohmann/json** | Niels Lohmann | MIT License | JSON serialization and strict schema validation for `policy.json`, `state.json`, `auth.json`, and REST API payloads |
| **Monocypher** | Loup Vaillant | CC0-1.0 / BSD-2-Clause | Constant-time Argon2id PIN hashing and BLAKE2b primitives |
| **Gontserrat (`Gontserrat-Regular.ttf`)** | Julieta Ulanovsky / OpenOrbis font sample | SIL Open Font License 1.1 (OFL-1.1) | Anti-aliased UI typography rendered via `libSceFreeType` in the Companion PKG |

---

## License Texts (Embedded MIT Components)

### QR Code generator library (C) — MIT License
Copyright (c) Project Nayuki. (MIT License)
https://www.nayuki.io/page/qr-code-generator-library

Permission is hereby granted, free of charge, to any person obtaining a copy of
this software and associated documentation files (the "Software"), to deal in
the Software without restriction, including without limitation the rights to
use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of
the Software, and to permit persons to whom the Software is furnished to do so,
subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
