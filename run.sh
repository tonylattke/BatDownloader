#!/usr/bin/env bash
# =============================================================================
#  BatDownloader - ejecutar en Linux
#  Uso:   ./run.sh [enlaces...]
#  Compila primero si el ejecutable no existe o si el código cambió.
# =============================================================================
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
EXE="$ROOT/build/linux/BatDownloader"

needs_build=0
if [[ ! -x "$EXE" ]]; then
    needs_build=1
elif [[ -n "$(find "$ROOT/src" "$ROOT/assets" "$ROOT/CMakeLists.txt" -newer "$EXE" -print -quit 2>/dev/null)" ]]; then
    needs_build=1
fi

if ((needs_build)); then
    # La primera compilación descarga también las herramientas; las siguientes no
    if [[ -x "$EXE" ]]; then bash "$ROOT/build.sh" --no-tools; else bash "$ROOT/build.sh"; fi
fi

exec "$EXE" "$@"
