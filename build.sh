#!/usr/bin/env bash
# =============================================================================
#  BatDownloader - compilación en Linux
#
#  Uso:   ./build.sh [release|debug] [--clean] [--install-deps] [--no-tools] [--test]
#
#    --install-deps   instala con sudo las dependencias que falten
#                     (apt, dnf, pacman o zypper)
#    --clean          borra build/linux antes de compilar
#    --no-tools       no descarga yt-dlp ni gallery-dl
#    --test           ejecuta las pruebas al terminar
#
#  Variables opcionales:
#    QT_DIR   carpeta de una instalación de Qt 6 con WebEngine (p. ej. ~/Qt/6.8.3/gcc_64)
# =============================================================================
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BUILD_DIR="$ROOT/build/linux"
CONFIG=Release
CLEAN=0
INSTALL_DEPS=0
NO_TOOLS=0
RUN_TESTS=0

for arg in "$@"; do
    case "${arg,,}" in
        release) CONFIG=Release ;;
        debug) CONFIG=Debug ;;
        --clean) CLEAN=1 ;;
        --install-deps) INSTALL_DEPS=1 ;;
        --no-tools) NO_TOOLS=1 ;;
        --test) RUN_TESTS=1 ;;
        -h|--help) sed -n '2,15p' "$0"; exit 0 ;;
        *) echo "Argumento desconocido: $arg" >&2; exit 2 ;;
    esac
done

bold() { printf '\033[1m%s\033[0m\n' "$*"; }
err()  { printf '\033[31mERROR:\033[0m %s\n' "$*" >&2; }
warn() { printf '\033[33mAVISO:\033[0m %s\n' "$*" >&2; }
have() { command -v "$1" >/dev/null 2>&1; }

bold "==== BatDownloader: compilación $CONFIG para Linux ===="

# -----------------------------------------------------------------------------
# 1) Dependencias
# -----------------------------------------------------------------------------
bold "[1/5] Comprobando dependencias..."

has_qt6() {
    [[ -n "${QT_DIR:-}" && -d "${QT_DIR}/lib/cmake/Qt6WebEngineWidgets" ]] && return 0
    have pkg-config && pkg-config --exists Qt6Widgets Qt6Network Qt6WebEngineWidgets 2>/dev/null && return 0
    for d in /usr/lib/cmake /usr/lib/*/cmake /usr/lib64/cmake /usr/local/lib/cmake; do
        [[ -f "$d/Qt6/Qt6Config.cmake" && -d "$d/Qt6WebEngineWidgets" && -d "$d/Qt6Network" ]] && return 0
    done
    return 1
}

pm=""
if have apt-get; then
    pm=apt
    required=(build-essential cmake ninja-build pkg-config qt6-base-dev qt6-webengine-dev libgl-dev curl)
    optional=(ffmpeg 7zip)
    optional_alt=(p7zip-full)
    pkg_install() { sudo apt-get update && sudo apt-get install -y "$@"; }
elif have dnf; then
    pm=dnf
    required=(gcc-c++ cmake ninja-build pkgconf-pkg-config qt6-qtbase-devel qt6-qtwebengine-devel curl)
    optional=(ffmpeg 7zip)
    optional_alt=(p7zip p7zip-plugins)
    pkg_install() { sudo dnf install -y "$@"; }
elif have pacman; then
    pm=pacman
    required=(base-devel cmake ninja pkgconf qt6-base qt6-webengine curl)
    optional=(ffmpeg 7zip)
    optional_alt=(p7zip)
    pkg_install() { sudo pacman -S --needed --noconfirm "$@"; }
elif have zypper; then
    pm=zypper
    required=(gcc-c++ cmake ninja pkg-config qt6-base-devel qt6-webengine-devel curl)
    optional=(ffmpeg 7zip)
    optional_alt=(p7zip-full)
    pkg_install() { sudo zypper install -y "$@"; }
fi

missing=()
have cmake || missing+=(cmake)
{ have c++ || have g++ || have clang++; } || missing+=(compilador)
has_qt6 || missing+=("qt6 + qt6-webengine")

if ((${#missing[@]})); then
    err "faltan dependencias: ${missing[*]}"
    if [[ -z "$pm" ]]; then
        echo "Instala con el gestor de paquetes de tu distribución: CMake, un compilador C++17 y Qt 6"
        echo "(Widgets, Network y WebEngine, paquetes de desarrollo). Opcional: ffmpeg y 7-Zip."
        exit 1
    fi
    if ((INSTALL_DEPS)); then
        bold "Instalando dependencias con $pm..."
        pkg_install "${required[@]}"
        has_qt6 || { err "sigue faltando Qt 6 con WebEngine"; exit 1; }
    else
        echo "Instálalas con:  ./build.sh --install-deps"
        echo "(paquetes: ${required[*]})"
        exit 1
    fi
fi
# ffmpeg y 7-Zip: opcionales (unir vídeo/audio y extraer archivos)
if ((INSTALL_DEPS)) && [[ -n "$pm" ]]; then
    if ! have ffmpeg; then pkg_install ffmpeg || warn "no se pudo instalar ffmpeg"; fi
    if ! have 7z && ! have 7zz; then
        pkg_install 7zip || pkg_install "${optional_alt[@]}" || warn "no se pudo instalar 7-Zip"
    fi
fi
have ffmpeg || warn "falta ffmpeg: yt-dlp no podrá unir vídeo y audio (./build.sh --install-deps)"
{ have 7z || have 7zz || have 7za; } || warn "falta 7-Zip: no se podrán extraer archivos (./build.sh --install-deps)"
echo "      CMake $(cmake --version | head -n1 | awk '{print $3}')"

# -----------------------------------------------------------------------------
# 2) Configurar
# -----------------------------------------------------------------------------
bold "[2/5] Configurando..."
if ((CLEAN)) && [[ -d "$BUILD_DIR" ]]; then
    echo "      Limpiando $BUILD_DIR"
    rm -rf "$BUILD_DIR"
fi
generator=()
if [[ ! -f "$BUILD_DIR/CMakeCache.txt" ]]; then
    if have ninja; then generator=(-G Ninja); else generator=(-G "Unix Makefiles"); fi
fi
cmake_args=(-S "$ROOT" -B "$BUILD_DIR" "${generator[@]}" -DCMAKE_BUILD_TYPE="$CONFIG")
[[ -n "${QT_DIR:-}" ]] && cmake_args+=(-DCMAKE_PREFIX_PATH="$QT_DIR")
cmake "${cmake_args[@]}"

# -----------------------------------------------------------------------------
# 3) Compilar
# -----------------------------------------------------------------------------
bold "[3/5] Compilando..."
jobs="$(nproc 2>/dev/null || echo 2)"
cmake --build "$BUILD_DIR" --parallel "$jobs"
if ((RUN_TESTS)); then
    echo "      Ejecutando las pruebas..."
    "$BUILD_DIR/batdownloader_tests"
fi

# -----------------------------------------------------------------------------
# 4) Herramientas externas
# -----------------------------------------------------------------------------
bold "[4/5] Herramientas externas..."
if ((NO_TOOLS)); then
    echo "      Omitido (--no-tools)"
else
    bash "$ROOT/scripts/fetch-tools.sh" "$BUILD_DIR/tools"
fi

# -----------------------------------------------------------------------------
# 5) Registrar en el escritorio (solo para el usuario actual)
# -----------------------------------------------------------------------------
bold "[5/5] Registrando icono y lanzador..."
DATA_HOME="${XDG_DATA_HOME:-$HOME/.local/share}"
ICON_DIR="$DATA_HOME/icons/hicolor/256x256/apps"
APPS_DIR="$DATA_HOME/applications"
mkdir -p "$ICON_DIR" "$APPS_DIR"
cp "$ROOT/assets/logo.png" "$ICON_DIR/batdownloader.png"
sed "s|^Exec=.*|Exec=\"$BUILD_DIR/BatDownloader\" %U|" "$ROOT/assets/batdownloader.desktop" > "$APPS_DIR/batdownloader.desktop"
have update-desktop-database && update-desktop-database "$APPS_DIR" >/dev/null 2>&1 || true
have gtk-update-icon-cache && gtk-update-icon-cache -q -t "$DATA_HOME/icons/hicolor" >/dev/null 2>&1 || true
echo "      $APPS_DIR/batdownloader.desktop"

bold "==== Listo: $BUILD_DIR/BatDownloader ===="
echo "     Ejecútalo con ./run.sh"
exit 0
