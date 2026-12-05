#!/usr/bin/env bash
# Source this file from the repository root: `source scripts/env.sh`
# Keeps PS4Guard dependencies and PS4 cross-compilation toolchain isolated from host globals.

if [[ "${BASH_SOURCE[0]}" == "${0}" ]]; then
  echo "Usage: source scripts/env.sh" >&2
  exit 1
fi

export PS4GUARD_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
export PS4GUARD_DEPS_INCLUDE="${PS4GUARD_ROOT}/.env/deps/include"
export PS4GUARD_TOOLCHAIN_DIR="${PS4GUARD_ROOT}/.env/toolchain"

if [[ -d "${PS4GUARD_TOOLCHAIN_DIR}/ps4-payload-sdk/ps4-payload-sdk" ]]; then
  export PS4_PAYLOAD_SDK="${PS4GUARD_TOOLCHAIN_DIR}/ps4-payload-sdk/ps4-payload-sdk"
fi

if [[ -d "${PS4GUARD_TOOLCHAIN_DIR}/openorbis/OpenOrbis/PS4Toolchain" ]]; then
  export OO_PS4_TOOLCHAIN="${PS4GUARD_TOOLCHAIN_DIR}/openorbis/OpenOrbis/PS4Toolchain"
  export DOTNET_SYSTEM_GLOBALIZATION_INVARIANT=1
fi

if [[ -d "${PS4GUARD_TOOLCHAIN_DIR}/libssl11" ]]; then
  export LD_LIBRARY_PATH="${PS4GUARD_TOOLCHAIN_DIR}/libssl11${LD_LIBRARY_PATH:+:${LD_LIBRARY_PATH}}"
fi

if [[ -d "${PS4GUARD_TOOLCHAIN_DIR}/goldhen-plugins-sdk" ]]; then
  export GOLDHEN_SDK="${PS4GUARD_TOOLCHAIN_DIR}/goldhen-plugins-sdk"
fi

echo "[PS4Guard env active] root=${PS4GUARD_ROOT} sdk=${PS4_PAYLOAD_SDK:-NOT_INSTALLED} oo=${OO_PS4_TOOLCHAIN:-NOT_INSTALLED}"