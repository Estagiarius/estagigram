#!/usr/bin/env bash
# Compila dependencias estaticas ARMv7 (OpenSSL 3, libogg, libopus, libwebp, TDLib)
# em build/bb10/prefix usando a imagem Docker estendida de docker/Dockerfile.bb10 (Fase 5).
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
IMAGE="${ESTAGIGRAM_DEPS_IMAGE:-estagigram-bb10-deps:local}"
JOBS="${JOBS:-2}"

OPENSSL_VERSION="3.5.7"
OGG_VERSION="1.3.5"
OPUS_VERSION="1.5.2"
WEBP_VERSION="1.4.0"
TD_REPO="https://github.com/tdlib/td.git"
TD_REF="${TD_REF:-v1.8.0}"

if [[ "${1:-}" != "--in-container" ]]; then
    docker build -t "${IMAGE}" -f "${ROOT}/docker/Dockerfile.bb10" "${ROOT}/docker"
    mkdir -p "${ROOT}/third_party/downloads" "${ROOT}/build/bb10/prefix"

    fetch() {
        local url="$1" dest="$2"
        if [[ ! -f "${dest}" ]]; then
            echo "Baixando ${url}..."
            curl -fsSL --retry 3 -o "${dest}" "${url}"
        fi
    }

    fetch "https://github.com/openssl/openssl/releases/download/openssl-${OPENSSL_VERSION}/openssl-${OPENSSL_VERSION}.tar.gz" \
          "${ROOT}/third_party/downloads/openssl-${OPENSSL_VERSION}.tar.gz"
    fetch "https://downloads.xiph.org/releases/ogg/libogg-${OGG_VERSION}.tar.gz" \
          "${ROOT}/third_party/downloads/libogg-${OGG_VERSION}.tar.gz"
    fetch "https://downloads.xiph.org/releases/opus/opus-${OPUS_VERSION}.tar.gz" \
          "${ROOT}/third_party/downloads/opus-${OPUS_VERSION}.tar.gz"
    fetch "https://storage.googleapis.com/downloads.webmproject.org/releases/webp/libwebp-${WEBP_VERSION}.tar.gz" \
          "${ROOT}/third_party/downloads/libwebp-${WEBP_VERSION}.tar.gz"

    if [[ ! -d "${ROOT}/third_party/td/.git" ]]; then
        git clone --depth 1 --branch "${TD_REF}" "${TD_REPO}" "${ROOT}/third_party/td"
    fi

    exec docker run --rm -v "${ROOT}:/src" -w /src -e "JOBS=${JOBS}" "${IMAGE}" \
        bash /src/scripts/build-deps-bb10.sh --in-container
fi

PREFIX="/src/build/bb10/prefix"
WORK="/src/build/bb10/deps-work"
BINUTILS="/opt/bb10-toolchain/bin/arm-unknown-nto-qnx6.5.0eabi"
SDK_TARGET="/opt/bb10-sdk/target/qnx6"
mkdir -p "${PREFIX}/lib" "${PREFIX}/include" "${WORK}"

# 1. OpenSSL 3.x estatico com ocultacao de simbolos
if [[ ! -f "${PREFIX}/lib/libssl.a" ]]; then
    rm -rf "${WORK}/openssl"
    mkdir -p "${WORK}/openssl"
    tar -xzf "/src/third_party/downloads/openssl-${OPENSSL_VERSION}.tar.gz" -C "${WORK}/openssl" --strip-components=1
    pushd "${WORK}/openssl" >/dev/null
    CC=bb10-clang AR="${BINUTILS}-ar" RANLIB="${BINUTILS}-ranlib" \
        ./Configure linux-armv4 no-shared no-tests no-dso no-engine no-async -DNO_SYSLOG -O2 -fvisibility=hidden --prefix="${PREFIX}" --openssldir=/etc/ssl
    make -j"${JOBS}" build_generated
    make -j"${JOBS}" libcrypto.a libssl.a
    cp libcrypto.a libssl.a "${PREFIX}/lib/"
    rm -rf "${PREFIX}/include/openssl"
    cp -RL include/openssl "${PREFIX}/include/"
    popd >/dev/null
fi

# 2. libogg + libopus estaticos
if [[ ! -f "${PREFIX}/lib/libogg.a" ]]; then
    rm -rf "${WORK}/libogg"
    mkdir -p "${WORK}/libogg"
    tar -xzf "/src/third_party/downloads/libogg-${OGG_VERSION}.tar.gz" -C "${WORK}/libogg" --strip-components=1
    pushd "${WORK}/libogg" >/dev/null
    ./configure --host=arm-unknown-nto-qnx6.5.0eabi CC=bb10-clang CFLAGS="-O2" --enable-static --disable-shared --prefix="${PREFIX}"
    make -j"${JOBS}" && make install
    popd >/dev/null
fi

if [[ ! -f "${PREFIX}/lib/libopus.a" ]]; then
    rm -rf "${WORK}/opus"
    mkdir -p "${WORK}/opus"
    tar -xzf "/src/third_party/downloads/opus-${OPUS_VERSION}.tar.gz" -C "${WORK}/opus" --strip-components=1
    pushd "${WORK}/opus" >/dev/null
    ./configure --host=arm-unknown-nto-qnx6.5.0eabi CC=bb10-clang CFLAGS="-O2 -mfpu=neon" \
        --enable-static --disable-shared --disable-rtcd --enable-fixed-point --disable-doc --disable-extra-programs --prefix="${PREFIX}"
    make -j"${JOBS}" && make install
    popd >/dev/null
fi

# 3. libwebp estatico (decoder)
if [[ ! -f "${PREFIX}/lib/libwebp.a" ]]; then
    rm -rf "${WORK}/libwebp"
    mkdir -p "${WORK}/libwebp"
    tar -xzf "/src/third_party/downloads/libwebp-${WEBP_VERSION}.tar.gz" -C "${WORK}/libwebp" --strip-components=1
    cmake -S "${WORK}/libwebp" -B "${WORK}/libwebp-build" \
        -DCMAKE_TOOLCHAIN_FILE=/opt/bb10-cxx20/share/bb10-cxx20.cmake \
        -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_INSTALL_PREFIX="${PREFIX}" \
        -DBUILD_SHARED_LIBS=OFF \
        -DWEBP_BUILD_ANIM_UTILS=OFF -DWEBP_BUILD_CWEBP=OFF -DWEBP_BUILD_DWEBP=OFF \
        -DWEBP_BUILD_GIF2WEBP=OFF -DWEBP_BUILD_IMG2WEBP=OFF -DWEBP_BUILD_VWEBP=OFF \
        -DWEBP_BUILD_WEBPINFO=OFF -DWEBP_BUILD_WEBPMUX=OFF -DWEBP_BUILD_EXTRAS=OFF
    cmake --build "${WORK}/libwebp-build" --parallel "${JOBS}"
    cmake --install "${WORK}/libwebp-build"
fi

# 4. TDLib (2 passos: host prepare_cross_compiling -> QNX armle-v7 tdjson_static)
if [[ ! -f "${PREFIX}/lib/libtdjson_static.a" ]]; then
    CC=clang CXX=clang++ cmake -S /src/third_party/td -B "${WORK}/td-gen" -DCMAKE_BUILD_TYPE=Release
    cmake --build "${WORK}/td-gen" --target prepare_cross_compiling --parallel "${JOBS}"

    cmake -S /src/third_party/td -B "${WORK}/td-bb10" \
        -DCMAKE_TOOLCHAIN_FILE=/opt/bb10-cxx20/share/bb10-cxx20.cmake \
        -DCMAKE_BUILD_TYPE=Release \
        -DTD_INSTALL_STATIC_LIBRARIES=ON \
        -DTD_INSTALL_SHARED_LIBRARIES=OFF \
        -DOPENSSL_FOUND=1 \
        -DOPENSSL_INCLUDE_DIR="${PREFIX}/include" \
        -DOPENSSL_CRYPTO_LIBRARY="${PREFIX}/lib/libcrypto.a" \
        -DOPENSSL_SSL_LIBRARY="${PREFIX}/lib/libssl.a" \
        -DZLIB_FOUND=1 \
        -DZLIB_LIBRARIES="${SDK_TARGET}/armle-v7/usr/lib/libz.so" \
        -DZLIB_INCLUDE_DIR="${SDK_TARGET}/usr/include"
    cmake --build "${WORK}/td-bb10" --target tdjson_static --parallel "${JOBS}"
    cmake --install "${WORK}/td-bb10" --prefix "${PREFIX}" || true
    find "${WORK}/td-bb10" -name 'lib*.a' -not -path '*/CMakeFiles/*' -exec cp {} "${PREFIX}/lib/" \;
    mkdir -p "${PREFIX}/include/td/telegram"
    cp /src/third_party/td/td/telegram/td_json_client.h "${PREFIX}/include/td/telegram/"
fi

echo "Dependencias ARMv7 construidas em ${PREFIX}"
