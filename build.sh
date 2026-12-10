#!/usr/bin/env bash
#
# Developer build for bcauth on Linux and macOS.
#
# Usage: ./build.sh [extra-cmake-configure-args...]
#
# Environment variables:
#   QT_PATH      Qt kit to build against (default: newest 6.x kit under ~/Qt)
#   QT_VERSION   Qt version to use when QT_PATH is unset, e.g. 6.12.1
#   CMAKE        CMake executable (default: Qt's bundled CMake, else cmake)
#   GENERATOR    CMake generator (default: Ninja, else Unix Makefiles)
#   BUILD_DIR    Build directory (default: ./build)
#   BUILD_TYPE   CMake build type (default: Debug)

set -e

PROJECT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

if [ "${1:-}" = "-h" ] || [ "${1:-}" = "--help" ]; then
    cat <<EOF
Usage: $0 [extra-cmake-configure-args...]

Builds bcauth with the newest Qt6 kit found under \$HOME/Qt (override with
QT_PATH / QT_VERSION). Extra arguments are passed to the CMake configure step.

Environment variables:
  QT_PATH      Qt kit to build against (default: newest 6.x kit under ~/Qt)
  QT_VERSION   Qt version to use when QT_PATH is unset, e.g. 6.12.1
  CMAKE        CMake executable (default: Qt's bundled CMake, else cmake)
  GENERATOR    CMake generator (default: Ninja, else Unix Makefiles)
  BUILD_DIR    Build directory (default: ./build)
  BUILD_TYPE   CMake build type (default: Debug)
EOF
    exit 0
fi

case "$(uname -s)" in
    Linux)  QT_HOST_DIR=gcc_64 ;;
    Darwin) QT_HOST_DIR=macos ;;
    *)
        echo "build.sh: unsupported platform $(uname -s); expected Linux or macOS" >&2
        exit 1
        ;;
esac

QT_ROOT="${QT_ROOT:-$HOME/Qt}"

if [ -n "${QT_PATH:-}" ]; then
    QT_INSTALL_ROOT="$(cd "$(dirname "$(dirname "$QT_PATH")")" && pwd)"
else
    QT_INSTALL_ROOT="$QT_ROOT"
    if [ -z "${QT_VERSION:-}" ]; then
        QT_VERSION="$(for d in "$QT_ROOT"/6.*; do
            if [ -f "$d/$QT_HOST_DIR/lib/cmake/Qt6/Qt6Config.cmake" ]; then
                basename "$d"
            fi
        done | sort -V | tail -n 1)"
        if [ -z "$QT_VERSION" ]; then
            echo "build.sh: no Qt6 $QT_HOST_DIR kit found under $QT_ROOT" >&2
            echo "          Install Qt6 or set QT_PATH to your Qt installation." >&2
            exit 1
        fi
    fi
    QT_PATH="$QT_ROOT/$QT_VERSION/$QT_HOST_DIR"
fi

if [ ! -f "$QT_PATH/lib/cmake/Qt6/Qt6Config.cmake" ]; then
    echo "build.sh: Qt6 kit not found at $QT_PATH" >&2
    exit 1
fi

# Qt's installer ships CMake under Tools/CMake/bin on Linux and inside a .app
# bundle on macOS. Fall back to qt-cmake or whatever CMake is on PATH.
CMAKE="${CMAKE:-}"
if [ -z "$CMAKE" ]; then
    for candidate in \
        "$QT_INSTALL_ROOT/Tools/CMake/bin/cmake" \
        "$QT_INSTALL_ROOT/Tools/CMake/CMake.app/Contents/bin/cmake" \
        "$QT_PATH/bin/qt-cmake"; do
        if [ -x "$candidate" ]; then
            CMAKE="$candidate"
            break
        fi
    done
fi
CMAKE="${CMAKE:-cmake}"

if ! command -v "$CMAKE" >/dev/null 2>&1; then
    echo "build.sh: cmake not found ($CMAKE)" >&2
    exit 1
fi

# Make Qt's own tools (including Ninja, when installed via the Maintenance
# Tool) discoverable without requiring a special shell environment.
if [ -x "$QT_INSTALL_ROOT/Tools/Ninja/ninja" ]; then
    export PATH="$QT_INSTALL_ROOT/Tools/Ninja:$PATH"
fi
export PATH="$QT_PATH/bin:$PATH"

GENERATOR="${GENERATOR:-}"
if [ -z "$GENERATOR" ]; then
    if command -v ninja >/dev/null 2>&1; then
        GENERATOR=Ninja
    elif command -v make >/dev/null 2>&1; then
        GENERATOR="Unix Makefiles"
    else
        echo "build.sh: neither ninja nor make is available" >&2
        exit 1
    fi
fi

BUILD_DIR="${BUILD_DIR:-$PROJECT_DIR/build}"
BUILD_TYPE="${BUILD_TYPE:-Debug}"

echo "Qt path:    $QT_PATH"
echo "CMake:      $CMAKE"
echo "Generator:  $GENERATOR"
echo "Build dir:  $BUILD_DIR"
echo "Build type: $BUILD_TYPE"

"$CMAKE" -S "$PROJECT_DIR" -B "$BUILD_DIR" -G "$GENERATOR" \
    -DCMAKE_BUILD_TYPE="$BUILD_TYPE" \
    -DCMAKE_PREFIX_PATH="$QT_PATH" \
    "$@"

"$CMAKE" --build "$BUILD_DIR" --config "$BUILD_TYPE" --parallel
