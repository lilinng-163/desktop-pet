#!/usr/bin/env bash
#
# Build DesktopPet's Windows installer.
#
#   ./package.sh              build, deploy the Qt runtime, then compile the setup
#   ./package.sh --no-build   package whatever is already in build/bin
#   ./package.sh --install    also install it, silently, to E:\DesktopPet
#
# Output: build/DesktopPet-Setup-<version>.exe
#
# ---------------------------------------------------------------------------
# What the installer is
# ---------------------------------------------------------------------------
# A single-file NSIS setup.  It installs the executable, the Qt runtime and the
# Qt plugin folders -- all of which are required, the program will not start
# without platforms/qwindows.dll -- plus Start Menu and desktop shortcuts, an
# entry in Add/Remove Programs, and an uninstaller.
#
# Note the ordering constraint in the .nsi: SetCompressor has to appear before
# anything that emits code, and the file has to be saved as UTF-8 *with* a BOM
# or NSIS reads it as ANSI and rejects the Chinese strings.

set -euo pipefail

PROJECT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BUILD_DIR="${PROJECT_DIR}/build"
PAYLOAD="${BUILD_DIR}/bin"
VERSION="1.0.0"
OUTFILE="${BUILD_DIR}/DesktopPet-Setup-${VERSION}.exe"

MAKENSIS="${MAKENSIS:-/e/MinGW/w64devkit/bin/makensis}"
APPICON="${PROJECT_DIR}/resources/desktop-pet.ico"
INSTALL_DIR="${INSTALL_DIR:-E:\\DesktopPet}"

DO_BUILD=1
DO_INSTALL=0
for arg in "$@"; do
    case "$arg" in
        --no-build) DO_BUILD=0 ;;
        --install)  DO_INSTALL=1 ;;
        *) echo "unknown option: $arg" >&2; exit 2 ;;
    esac
done

if [[ "$DO_BUILD" == "1" ]]; then
    echo "==> building and deploying"
    "${PROJECT_DIR}/build.sh" --deploy
fi

if [[ ! -f "${PAYLOAD}/DesktopPet.exe" ]]; then
    echo "error: no payload at ${PAYLOAD}" >&2
    echo "       run without --no-build first." >&2
    exit 1
fi

if [[ ! -x "$MAKENSIS" && ! -f "$MAKENSIS" ]]; then
    echo "error: makensis not found at $MAKENSIS (set MAKENSIS)" >&2
    exit 1
fi

# NSIS wants Windows-style paths for -D values.
win_payload="$(cygpath -w "$PAYLOAD" 2>/dev/null || echo "$PAYLOAD")"
win_out="$(cygpath -w "$OUTFILE" 2>/dev/null || echo "$OUTFILE")"
win_icon="$(cygpath -w "$APPICON" 2>/dev/null || echo "$APPICON")"

echo "==> compiling installer"
"$MAKENSIS" -DPAYLOAD="$win_payload" -DOUTFILE="$win_out" -DAPPICON="$win_icon" \
    "${PROJECT_DIR}/installer/DesktopPet.nsi"

echo "==> built: $OUTFILE"
ls -la "$OUTFILE"

if [[ "$DO_INSTALL" == "1" ]]; then
    echo "==> installing to ${INSTALL_DIR} (a UAC prompt will appear)"
    # bash cannot raise a UAC prompt on its own: running an elevated binary
    # directly just returns EACCES.  Start-Process -Verb RunAs is what gets the
    # consent dialog.
    powershell -NoProfile -Command \
        "Start-Process -FilePath '${win_out}' -ArgumentList '/S','/D=${INSTALL_DIR}' -Verb RunAs -Wait" \
        || { echo "error: install failed" >&2; exit 1; }
    echo "==> installed to ${INSTALL_DIR}"
fi
