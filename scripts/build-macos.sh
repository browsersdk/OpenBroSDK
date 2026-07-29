#!/usr/bin/env bash
# build-macos.sh - Configure and build the project for macOS using Ninja.
# Usage: ./scripts/build-macos.sh [Debug|Release]  (default: Debug)
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "$0")/.." && pwd)"
BUILD_TYPE="${1:-Debug}"
BUILD_DIR="${ROOT_DIR}/out"
MACOS_ARCHS="${MACOS_ARCHS:-arm64}"
if [[ -z "${MACOSX_DEPLOYMENT_TARGET:-}" ]]; then
  if [[ "${MACOS_ARCHS}" == *"x86_64"* && "${MACOS_ARCHS}" != *"arm64"* ]]; then
    MACOSX_DEPLOYMENT_TARGET="10.15"
  else
    MACOSX_DEPLOYMENT_TARGET="11.0"
  fi
fi
MACOS_SYSROOT="${MACOS_SYSROOT:-$(xcrun --sdk macosx --show-sdk-path)}"
VCPKG_OVERLAY_TRIPLETS="${VCPKG_OVERLAY_TRIPLETS:-${ROOT_DIR}/build/vcpkg-triplets}"
if [[ -z "${VCPKG_TARGET_TRIPLET:-}" ]]; then
  if [[ "${MACOS_ARCHS}" == *"x86_64"* && "${MACOS_ARCHS}" != *"arm64"* ]]; then
    VCPKG_TARGET_TRIPLET="x64-osx-macos1015"
  else
    VCPKG_TARGET_TRIPLET="arm64-osx-macos11"
  fi
fi

CMAKE_ARGS=(
  -S "${ROOT_DIR}"
  -B "${BUILD_DIR}"
  -G "Ninja"
  -DCMAKE_BUILD_TYPE="${BUILD_TYPE}"
  -DCMAKE_OSX_ARCHITECTURES="${MACOS_ARCHS}"
  -DCMAKE_OSX_DEPLOYMENT_TARGET="${MACOSX_DEPLOYMENT_TARGET}"
  -DCMAKE_OSX_SYSROOT="${MACOS_SYSROOT}"
  -DVCPKG_TARGET_TRIPLET="${VCPKG_TARGET_TRIPLET}"
  -DVCPKG_OVERLAY_TRIPLETS="${VCPKG_OVERLAY_TRIPLETS}"
)

if [[ -n "${CMAKE_TOOLCHAIN_FILE:-}" ]]; then
  CMAKE_ARGS+=(-DCMAKE_TOOLCHAIN_FILE="${CMAKE_TOOLCHAIN_FILE}")
elif [[ -n "${VCPKG_ROOT:-}" ]]; then
  CMAKE_ARGS+=(-DCMAKE_TOOLCHAIN_FILE="${VCPKG_ROOT}/scripts/buildsystems/vcpkg.cmake")
fi

echo "[build-macos] ROOT_DIR  = ${ROOT_DIR}"
echo "[build-macos] BUILD_DIR = ${BUILD_DIR}"
echo "[build-macos] BUILD_TYPE= ${BUILD_TYPE}"
echo "[build-macos] ARCHS     = ${MACOS_ARCHS}"
echo "[build-macos] DEPLOY    = ${MACOSX_DEPLOYMENT_TARGET}"
echo "[build-macos] SYSROOT   = ${MACOS_SYSROOT}"
echo "[build-macos] TRIPLET   = ${VCPKG_TARGET_TRIPLET}"
echo "[build-macos] OVERLAYS  = ${VCPKG_OVERLAY_TRIPLETS}"

cmake "${CMAKE_ARGS[@]}"

cmake --build "${BUILD_DIR}"
