#!/usr/bin/env bash
# =============================================================================
#  BatDownloader - descarga yt-dlp y gallery-dl para Linux
#  Uso:  scripts/fetch-tools.sh <destino> [--update]
#  ffmpeg y 7-Zip se instalan con el gestor de paquetes (build.sh --install-deps).
# =============================================================================
set -euo pipefail

DEST="${1:?Uso: fetch-tools.sh <destino> [--update]}"
UPDATE=0
[[ "${2:-}" == "--update" ]] && UPDATE=1
mkdir -p "$DEST"

fetch() {
    local url="$1" out="$2"
    if [[ -x "$out" && $UPDATE -eq 0 ]]; then
        echo "      $(basename "$out") ya está"
        return 0
    fi
    echo "      Descargando $url"
    if curl -fsSL --retry 2 -o "$out.tmp" "$url"; then
        mv "$out.tmp" "$out"
        chmod +x "$out"
    else
        rm -f "$out.tmp"
        echo "AVISO: no se pudo descargar $(basename "$out"); elígelo en Opciones › Herramientas externas" >&2
    fi
}

if ! command -v curl >/dev/null 2>&1; then
    echo "AVISO: falta curl; no se descargan yt-dlp ni gallery-dl" >&2
    exit 0
fi
fetch https://github.com/yt-dlp/yt-dlp/releases/latest/download/yt-dlp_linux "$DEST/yt-dlp"
fetch https://github.com/gdl-org/builds/releases/latest/download/gallery-dl_linux "$DEST/gallery-dl"
exit 0
