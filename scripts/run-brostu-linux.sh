#!/usr/bin/env bash
# Launch brostu from a host Linux runtime, even when the parent shell was
# started by a Snap-packaged IDE.

set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_TYPE="Debug"

usage() {
  cat <<EOF
Usage: ./scripts/run-brostu-linux.sh [Debug|Release] [-- app-args...]

Examples:
  ./scripts/run-brostu-linux.sh
  ./scripts/run-brostu-linux.sh Release
EOF
}

if [[ "${1:-}" == "-h" || "${1:-}" == "--help" ]]; then
  usage
  exit 0
fi

if [[ "${1:-}" == "Debug" || "${1:-}" == "Release" ]]; then
  BUILD_TYPE="$1"
  shift
fi

if [[ "${1:-}" == "--" ]]; then
  shift
fi

TARGET_BIN="${ROOT_DIR}/bin/${BUILD_TYPE}/brostu"

if [[ ! -x "${TARGET_BIN}" ]]; then
  echo "[run-brostu-linux] target binary not executable: ${TARGET_BIN}" >&2
  echo "[run-brostu-linux] build it first: ./scripts/build-linux.sh ${BUILD_TYPE} brostu" >&2
  exit 1
fi

filter_snap_ld_library_path() {
  local original="${LD_LIBRARY_PATH:-}"
  local entries=()
  local filtered=()
  local entry

  if [[ -z "${original}" ]]; then
    return 0
  fi

  IFS=':' read -r -a entries <<< "${original}"
  for entry in "${entries[@]}"; do
    [[ -z "${entry}" ]] && continue
    case "${entry}" in
      /snap/*|/var/lib/snapd/snap/*)
        ;;
      *)
        filtered+=("${entry}")
        ;;
    esac
  done

  local IFS=':'
  printf '%s' "${filtered[*]}"
}

CLEAN_LD_LIBRARY_PATH="$(filter_snap_ld_library_path)"
if [[ -n "${CLEAN_LD_LIBRARY_PATH}" ]]; then
  export LD_LIBRARY_PATH="${CLEAN_LD_LIBRARY_PATH}"
else
  unset LD_LIBRARY_PATH
fi

unset SNAP SNAP_ARCH SNAP_COMMON SNAP_COOKIE SNAP_DATA SNAP_INSTANCE_KEY \
  SNAP_INSTANCE_NAME SNAP_LIBRARY_PATH SNAP_NAME SNAP_REVISION \
  SNAP_USER_COMMON SNAP_USER_DATA

exec "${TARGET_BIN}" "$@"
