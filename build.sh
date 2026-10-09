#!/usr/bin/env bash
#
# Build DesktopPet (Qt 6 + MinGW-w64 + CMake/Ninja).
#
#   ./build.sh              configure and build
#   ./build.sh --deploy     also copy the Qt runtime next to the executable
#   ./build.sh --clean      wipe the build directory first
#   ./build.sh --run        launch the pet when the build finishes
#
# Tool locations can be overridden with environment variables:
#
#   QT_ROOT    Qt kit to build against   (default: D:/lib/Qt/6.11.1/mingw_64)
#   MINGW_BIN  MinGW 13 bin directory    (default: D:/lib/Qt/Tools/mingw1310_64/bin)
#   CMAKE_BIN  cmake executable          (default: from PATH, else C:/CMakev4.3/bin/cmake.exe)
#   NINJA_BIN  ninja executable          (default: from PATH, else E:/MinGW/w64devkit/bin/ninja.exe)
#
# ---------------------------------------------------------------------------
# Why this script builds through a junction
# ---------------------------------------------------------------------------
# CMake's automatic-moc step (`cmake -E cmake_autogen`) passes paths to moc.exe
# through the Windows ANSI code page.  When the project directory contains
# non-ASCII characters -- this one is called 桌宠 -- that mangles the path and
# moc dies with:
#
#     moc: Cannot create E:/demo/<gibberish>/build/.../moc_X.cpp
#
# Ninja and GCC handle UTF-8 paths correctly, so the cure is simply to reach the
# same files through an ASCII path.  We create a directory junction, which needs
# no administrator rights and copies nothing.  If your checkout already lives on
# an ASCII path, this step is skipped automatically.

set -euo pipefail

PROJECT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BUILD_DIR="${PROJECT_DIR}/build"

QT_ROOT="${QT_ROOT:-D:/lib/Qt/6.11.1/mingw_64}"
MINGW_BIN="${MINGW_BIN:-D:/lib/Qt/Tools/mingw1310_64/bin}"

WANT_DEPLOY=0
WANT_CLEAN=0
WANT_RUN=0
for arg in "$@"; do
    case "$arg" in
        --deploy) WANT_DEPLOY=1 ;;
        --clean)  WANT_CLEAN=1 ;;
        --run)    WANT_RUN=1 ;;
        -h|--help) sed -n '2,30p' "${BASH_SOURCE[0]}"; exit 0 ;;
        *) echo "unknown option: $arg" >&2; exit 2 ;;
    esac
done

# --- locate the tools -------------------------------------------------------

find_tool() {
    # $1 = env override, $2 = fallback path, $3 = name on PATH
    if [[ -n "${1:-}" ]]; then
        echo "$1"
    elif command -v "$3" >/dev/null 2>&1; then
        command -v "$3"
    else
        echo "$2"
    fi
}

CMAKE_BIN="$(find_tool "${CMAKE_BIN:-}" "C:/CMakev4.3/bin/cmake.exe" cmake)"
NINJA_BIN="$(find_tool "${NINJA_BIN:-}" "E:/MinGW/w64devkit/bin/ninja.exe" ninja)"

for tool in "$CMAKE_BIN" "${MINGW_BIN}/g++.exe" "${QT_ROOT}/lib/cmake/Qt6/Qt6Config.cmake"; do
    if [[ ! -e "$tool" ]]; then
        echo "error: not found: $tool" >&2
        echo "       override QT_ROOT / MINGW_BIN / CMAKE_BIN to point at your install." >&2
        exit 1
    fi
done
if [[ ! -x "$NINJA_BIN" && ! -e "$NINJA_BIN" ]]; then
    echo "error: ninja not found at $NINJA_BIN (set NINJA_BIN)" >&2
    exit 1
fi

# The absolute g++.exe path gets the compiler driver started, but its child
# processes still load MinGW runtime DLLs from the toolchain's bin directory.
# Add the MSYS spelling so the script also works in a plain Git Bash session.
MINGW_PATH="$(cygpath -u "$MINGW_BIN" 2>/dev/null || echo "$MINGW_BIN")"
export PATH="$MINGW_PATH:$PATH"

# --- pick an ASCII path to build through ------------------------------------

SOURCE_DIR="$PROJECT_DIR"
if [[ "$PROJECT_DIR" == *[!\ -~]* ]]; then
    LINK_DIR="$(dirname "$PROJECT_DIR")/desktop-pet"
    if [[ ! -d "$LINK_DIR" ]]; then
        echo "==> creating junction: $LINK_DIR -> $PROJECT_DIR"
        # mklink /J takes <link> <target>, in that order.
        win_link="$(cygpath -w "$LINK_DIR" 2>/dev/null || echo "$LINK_DIR")"
        win_target="$(cygpath -w "$PROJECT_DIR" 2>/dev/null || echo "$PROJECT_DIR")"
        cmd //c mklink //J "$win_link" "$win_target" >/dev/null
    fi
    SOURCE_DIR="$LINK_DIR"
    BUILD_DIR="$LINK_DIR/build"
    echo "==> non-ASCII project path detected; building through $SOURCE_DIR"
fi

if [[ "$WANT_CLEAN" == "1" ]]; then
    echo "==> removing $BUILD_DIR"
    rm -rf "$BUILD_DIR" 2>/dev/null || cmd //c rmdir //s //q "$(cygpath -w "$BUILD_DIR" 2>/dev/null || echo "$BUILD_DIR")" || true
fi

# --- configure --------------------------------------------------------------
#
# Note the `cd` followed by *relative* `-S . -B build`.  Handing the junction
# path to CMake as an absolute -B argument makes it canonicalise the path back
# to the real (non-ASCII) directory, and the moc failure returns immediately.
# Relative paths anchored inside the junction keep every path ASCII, which is
# exactly what the manual invocation in the README does.

cd "$SOURCE_DIR"

echo "==> configuring"
"$CMAKE_BIN" -S . -B build -G Ninja \
    -DCMAKE_MAKE_PROGRAM="$NINJA_BIN" \
    -DCMAKE_PREFIX_PATH="$QT_ROOT" \
    -DCMAKE_CXX_COMPILER="${MINGW_BIN}/g++.exe" \
    -DCMAKE_BUILD_TYPE=Release \
    -DPET_DEPLOY_QT=$([[ "$WANT_DEPLOY" == "1" ]] && echo ON || echo OFF)

# --- build ------------------------------------------------------------------

echo "==> building"
"$CMAKE_BIN" --build build

EXE="${SOURCE_DIR}/build/bin/DesktopPet.exe"
echo "==> built: $EXE"

# --- optional runtime deployment -------------------------------------------

if [[ "$WANT_DEPLOY" == "1" ]]; then
    echo "==> deploying Qt runtime"
    "${QT_ROOT}/bin/windeployqt.exe" --no-translations --no-system-d3d-compiler \
        --no-opengl-sw --no-compiler-runtime "$EXE"
fi

if [[ "$WANT_RUN" == "1" ]]; then
    echo "==> launching"
    ( cd "$(dirname "$EXE")" && cmd //c start "" "$(basename "$EXE")" )
fi
