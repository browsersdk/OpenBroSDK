#!/usr/bin/env bash
# build-linux.sh — Configure and build OrbitBridge on Linux using CMake presets.
# Usage: ./scripts/build-linux.sh [Debug|Release] [target]

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "${SCRIPT_DIR}/.." && pwd)"
BUILD_TYPE="${1:-Debug}"
BUILD_TARGET="${2:-}"
DEFAULT_VCPKG_ROOT="${HOME}/source/vcpkg"

usage() {
  cat <<EOF
Usage: ./scripts/build-linux.sh [Debug|Release] [target]

Examples:
  ./scripts/build-linux.sh
  ./scripts/build-linux.sh Release
  ./scripts/build-linux.sh Debug brostu
EOF
}

if [[ "${BUILD_TYPE}" == "-h" || "${BUILD_TYPE}" == "--help" ]]; then
  usage
  exit 0
fi

case "${BUILD_TYPE}" in
  Debug)
    PRESET="linux-debug"
    ;;
  Release)
    PRESET="linux-release"
    ;;
  *)
    echo "[build-linux] Error: unsupported build type '${BUILD_TYPE}'. Use Debug or Release." >&2
    exit 1
    ;;
esac

if [[ -z "${VCPKG_ROOT:-}" ]]; then
  if [[ -d "${DEFAULT_VCPKG_ROOT}" ]]; then
    export VCPKG_ROOT="${DEFAULT_VCPKG_ROOT}"
    echo "[build-linux] VCPKG_ROOT was not set. Defaulting to ${VCPKG_ROOT}"
  else
    echo "[build-linux] Error: VCPKG_ROOT is not set." >&2
    echo "[build-linux] Run ./scripts/linux-ubuntu.sh first or export VCPKG_ROOT before building." >&2
    exit 1
  fi
fi

echo "[build-linux] REPO_ROOT  = ${REPO_ROOT}"
echo "[build-linux] BUILD_TYPE = ${BUILD_TYPE}"
echo "[build-linux] PRESET     = ${PRESET}"
echo "[build-linux] VCPKG_ROOT = ${VCPKG_ROOT}"
if [[ -n "${BUILD_TARGET}" ]]; then
  echo "[build-linux] TARGET     = ${BUILD_TARGET}"
fi

cd "${REPO_ROOT}"
cmake --preset "${PRESET}"
if [[ -n "${BUILD_TARGET}" ]]; then
  cmake --build --preset "${PRESET}" --target "${BUILD_TARGET}"
else
  cmake --build --preset "${PRESET}"
fi
