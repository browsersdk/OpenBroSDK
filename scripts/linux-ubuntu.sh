#!/usr/bin/env bash
# linux-ubuntu.sh — Install Ubuntu/Debian build dependencies for OrbitBridge.
#
# Usage:
#   ./scripts/linux-ubuntu.sh
#   ./scripts/linux-ubuntu.sh --vcpkg-root /path/to/vcpkg
#   ./scripts/linux-ubuntu.sh --dry-run

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "${SCRIPT_DIR}/.." && pwd)"

DEFAULT_VCPKG_ROOT="${VCPKG_ROOT:-${HOME}/source/vcpkg}"
VCPKG_ROOT_PATH="${DEFAULT_VCPKG_ROOT}"
DRY_RUN=0
SKIP_SYSTEM_PACKAGES=0

usage() {
  cat <<EOF
Usage: ./scripts/linux-ubuntu.sh [options]

Install the Ubuntu/Debian toolchain and project dependencies required to build
OrbitBridge on Linux. The script can also clone/bootstrap vcpkg so that
`cmake --preset linux-debug` can auto-sync manifest dependencies into
`${REPO_ROOT}/out/vcpkg_installed`.

Options:
  --vcpkg-root PATH        Install or reuse vcpkg from PATH.
  --skip-system-packages   Skip apt package installation.
  --dry-run                Print commands without executing them.
  -h, --help               Show this help message.

Examples:
  ./scripts/linux-ubuntu.sh
  ./scripts/linux-ubuntu.sh --vcpkg-root /home/user/source/vcpkg
EOF
}

log() {
  echo "[linux-ubuntu] $*"
}

die() {
  echo "[linux-ubuntu] Error: $*" >&2
  exit 1
}

run_cmd() {
  log "+ $*"
  if [[ "${DRY_RUN}" -eq 0 ]]; then
    "$@"
  fi
}

require_command() {
  local command_name="$1"
  command -v "${command_name}" >/dev/null 2>&1 || die "Required command not found: ${command_name}"
}

ensure_supported_platform() {
  [[ -f /etc/os-release ]] || die "/etc/os-release not found. This script supports Ubuntu/Debian with apt-get."
  # shellcheck disable=SC1091
  source /etc/os-release
  if [[ "${ID:-}" != "ubuntu" && "${ID:-}" != "debian" && "${ID_LIKE:-}" != *"debian"* ]]; then
    die "Unsupported distribution '${ID:-unknown}'. This script supports Ubuntu/Debian with apt-get."
  fi
  require_command apt-get
}

install_system_packages() {
  local sudo_cmd=()
  local packages=(
    build-essential
    clang
    clang-tools
    cmake
    ninja-build
    pkg-config
    git
    curl
    zip
    unzip
    tar
    ca-certificates
    python3
    python3-venv
    perl
    bison
    autoconf
    autoconf-archive
    automake
    libtool
    libtool-bin
    libgtk-3-dev
    libgtk2.0-dev
    libgl1-mesa-dev
    libglu1-mesa-dev
    libx11-dev
    libxi-dev
    libxrandr-dev
    libxinerama-dev
    libxcursor-dev
    libxxf86vm-dev
  )

  if [[ "${SKIP_SYSTEM_PACKAGES}" -eq 1 ]]; then
    log "Skipping apt package installation."
    return
  fi

  if [[ "${EUID}" -ne 0 ]]; then
    require_command sudo
    sudo_cmd=(sudo)
  fi

  run_cmd "${sudo_cmd[@]}" apt-get update
  run_cmd env DEBIAN_FRONTEND=noninteractive "${sudo_cmd[@]}" apt-get install -y "${packages[@]}"
}

install_or_bootstrap_vcpkg() {
  local cloned_now=0

  mkdir -p "$(dirname "${VCPKG_ROOT_PATH}")"

  if [[ ! -d "${VCPKG_ROOT_PATH}/.git" && ! -x "${VCPKG_ROOT_PATH}/vcpkg" ]]; then
    run_cmd git clone https://github.com/microsoft/vcpkg "${VCPKG_ROOT_PATH}"
    cloned_now=1
  else
    log "Using existing vcpkg root: ${VCPKG_ROOT_PATH}"
  fi

  if [[ ! -f "${VCPKG_ROOT_PATH}/bootstrap-vcpkg.sh" ]]; then
    if [[ "${DRY_RUN}" -eq 1 && "${cloned_now}" -eq 1 ]]; then
      log "bootstrap-vcpkg.sh will be provided by the clone step during real execution."
    else
      die "bootstrap-vcpkg.sh not found under ${VCPKG_ROOT_PATH}"
    fi
  fi

  if [[ ! -x "${VCPKG_ROOT_PATH}/vcpkg" ]]; then
    run_cmd "${VCPKG_ROOT_PATH}/bootstrap-vcpkg.sh" -disableMetrics
  else
    log "vcpkg executable already exists: ${VCPKG_ROOT_PATH}/vcpkg"
  fi
}

print_next_steps() {
  echo
  log "Setup finished."
  echo
  echo "Export VCPKG_ROOT in your shell before configuring CMake:"
  echo "  export VCPKG_ROOT=\"${VCPKG_ROOT_PATH}\""
  echo
  echo "If you previously configured out/ in vcpkg classic mode, remove out/ once before reconfiguring."
  echo "Then let CMake trigger the manifest install into out/vcpkg_installed:"
  echo
  echo "  cmake --preset linux-debug"
  echo "  cmake --build --preset linux-debug -j\"\$(nproc)\""
}

while [[ $# -gt 0 ]]; do
  case "$1" in
    --vcpkg-root)
      [[ $# -ge 2 ]] || die "Missing value for --vcpkg-root"
      VCPKG_ROOT_PATH="$2"
      shift 2
      ;;
    --skip-system-packages)
      SKIP_SYSTEM_PACKAGES=1
      shift
      ;;
    --dry-run)
      DRY_RUN=1
      shift
      ;;
    -h|--help)
      usage
      exit 0
      ;;
    *)
      die "Unknown option: $1"
      ;;
  esac
done

ensure_supported_platform

log "REPO_ROOT   = ${REPO_ROOT}"
log "VCPKG_ROOT  = ${VCPKG_ROOT_PATH}"

install_system_packages
install_or_bootstrap_vcpkg
print_next_steps