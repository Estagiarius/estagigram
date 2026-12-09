#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
IMAGE="${BB10_BUILDER_IMAGE:-ghcr.io/zsavajji/bb10-cxx20:latest}"
ENABLE_TDLIB="${ENABLE_TDLIB:-OFF}"
API_ID="${ESTAGIGRAM_API_ID:-0}"
API_HASH="${ESTAGIGRAM_API_HASH:-}"
USE_TEST_DC="${ESTAGIGRAM_USE_TEST_DC:-0}"

mkdir -p "${ROOT}/build/bb10/ui" "${ROOT}/build/bb10/engine"

docker run --rm \
    --user "$(id -u):$(id -g)" \
    -v "${ROOT}:/src" \
    -w /src \
    -e "HOME=/tmp" \
    -e "ENABLE_TDLIB=${ENABLE_TDLIB}" \
    -e "ESTAGIGRAM_API_ID=${API_ID}" \
    -e "ESTAGIGRAM_API_HASH=${API_HASH}" \
    -e "ESTAGIGRAM_USE_TEST_DC=${USE_TEST_DC}" \
    "${IMAGE}" bash -euo pipefail -c '
        PREFIX_ARG=""
        if [[ -d /src/build/bb10/prefix/lib ]]; then
            PREFIX_ARG="-DESTAGIGRAM_BB10_PREFIX=/src/build/bb10/prefix"
        fi

        echo "=== [1/2] Cross-compilando estagigramd (C++20 / QNX armle-v7) ==="
        cmake -S /src -B /src/build/bb10/engine-build \
            -DCMAKE_TOOLCHAIN_FILE=/opt/bb10-cxx20/share/bb10-cxx20.cmake \
            -DCMAKE_BUILD_TYPE=Release \
            -DESTAGIGRAM_BUILD_CORE=ON \
            -DESTAGIGRAM_BUILD_ENGINE=ON \
            -DESTAGIGRAM_BUILD_UI=OFF \
            -DESTAGIGRAM_BUILD_TESTS=OFF \
            -DESTAGIGRAM_ENABLE_TDLIB="${ENABLE_TDLIB}" \
            ${PREFIX_ARG}
        cmake --build /src/build/bb10/engine-build --parallel "$(nproc)"
        cp /src/build/bb10/engine-build/engine/estagigramd /src/build/bb10/engine/estagigramd
        /opt/bb10-toolchain/bin/arm-unknown-nto-qnx6.5.0eabi-strip --strip-unneeded /src/build/bb10/engine/estagigramd || true

        echo "=== [2/2] Cross-compilando libestagigram.so (Cascades / Qt 4.8 armle-v7) ==="
        cmake -S /src -B /src/build/bb10/ui-build \
            -DCMAKE_TOOLCHAIN_FILE=/opt/bb10-toolchain.cmake \
            -DCMAKE_BUILD_TYPE=Release \
            -DESTAGIGRAM_BUILD_CORE=OFF \
            -DESTAGIGRAM_BUILD_ENGINE=OFF \
            -DESTAGIGRAM_BUILD_UI=ON \
            -DESTAGIGRAM_BUILD_TESTS=OFF
        cmake --build /src/build/bb10/ui-build --parallel "$(nproc)"
        cp /src/build/bb10/ui-build/ui/libestagigram.so /src/build/bb10/ui/libestagigram.so
        /opt/bb10-toolchain/bin/arm-unknown-nto-qnx6.5.0eabi-strip --strip-unneeded /src/build/bb10/ui/libestagigram.so || true
    '

ls -lh "${ROOT}/build/bb10/engine/estagigramd" "${ROOT}/build/bb10/ui/libestagigram.so"
