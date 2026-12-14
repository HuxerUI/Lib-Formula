#!/usr/bin/env bash
set -euo pipefail

if [ $# -lt 1 ]; then
  echo "Usage: $0 <cmake-ios-simulator-build-dir> [simulator-udid-or-booted]" >&2
  exit 2
fi

BUILD_DIR="$1"
SIMULATOR="${2:-booted}"
EXECUTED=0

for NAME in formula_contract_tests formula_ui_tests; do
  BIN=""
  if [ -x "${BUILD_DIR}/tests/${NAME}" ]; then
    BIN="${BUILD_DIR}/tests/${NAME}"
  elif [ -x "${BUILD_DIR}/${NAME}" ]; then
    BIN="${BUILD_DIR}/${NAME}"
  elif [ -x "${BUILD_DIR}/tests/${NAME}.app/${NAME}" ]; then
    BIN="${BUILD_DIR}/tests/${NAME}.app/${NAME}"
  fi
  if [ -n "${BIN}" ]; then
    echo "Running ${NAME} on iOS Simulator (${SIMULATOR})..."
    xcrun simctl spawn "${SIMULATOR}" "${BIN}"
    EXECUTED=$((EXECUTED + 1))
  fi
done

if [ "${EXECUTED}" -eq 0 ]; then
  echo "No iOS Simulator test binaries found under ${BUILD_DIR}" >&2
  exit 1
fi
