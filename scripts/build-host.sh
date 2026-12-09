#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
BUILD_DIR="${ROOT}/build/host"

cmake -S "${ROOT}" -B "${BUILD_DIR}" \
    -DCMAKE_BUILD_TYPE=Debug \
    -DESTAGIGRAM_BUILD_CORE=ON \
    -DESTAGIGRAM_BUILD_ENGINE=ON \
    -DESTAGIGRAM_BUILD_UI=OFF \
    -DESTAGIGRAM_BUILD_TESTS=ON \
    -DESTAGIGRAM_ENABLE_TDLIB=OFF

cmake --build "${BUILD_DIR}" --parallel "$(nproc)"
ctest --test-dir "${BUILD_DIR}" --output-on-failure
