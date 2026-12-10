#!/usr/bin/env bash
# Compila dependencias estaticas ARMv7 (OpenSSL 3.5.7, libogg, libopus, libwebp, TDLib v1.8.71)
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
TD_REF="${TD_REF:-v1.8.71}"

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

    exec docker run --rm \
        --user "$(id -u):$(id -g)" \
        -e "HOME=/tmp" \
        -v "${ROOT}:/src" \
        -w /src \
        -e "JOBS=${JOBS}" \
        "${IMAGE}" \
        bash /src/scripts/build-deps-bb10.sh --in-container
fi

PREFIX="/src/build/bb10/prefix"
WORK="/src/build/bb10/deps-work"
BINUTILS="/opt/bb10-toolchain/bin/arm-unknown-nto-qnx6.5.0eabi"
SDK_TARGET="/opt/bb10-sdk/target/qnx6"
mkdir -p "${PREFIX}/lib" "${PREFIX}/include" "${WORK}"

# 1. OpenSSL 3.x estatico seguro para QNX ARMv7 (no-asm + NO_SECURE_MEMORY + NO_SYSLOG)
if [[ ! -f "${PREFIX}/lib/libssl.a" ]]; then
    echo "=== [Deps 1/5] Compilando OpenSSL ${OPENSSL_VERSION} (armle-v7) ==="
    rm -rf "${WORK}/openssl"
    mkdir -p "${WORK}/openssl"
    tar -xzf "/src/third_party/downloads/openssl-${OPENSSL_VERSION}.tar.gz" -C "${WORK}/openssl" --strip-components=1
    pushd "${WORK}/openssl" >/dev/null
    CC=bb10-clang AR="${BINUTILS}-ar" RANLIB="${BINUTILS}-ranlib" \
        ./Configure linux-armv4 no-shared no-tests no-dso no-engine no-async no-asm \
        -DOPENSSL_NO_SECURE_MEMORY -DNO_SYSLOG -O2 -fvisibility=hidden \
        --prefix="${PREFIX}" --openssldir=/etc/ssl
    make -j"${JOBS}" build_generated
    make -j"${JOBS}" libcrypto.a libssl.a
    cp libcrypto.a libssl.a "${PREFIX}/lib/"
    rm -rf "${PREFIX}/include/openssl"
    cp -RL include/openssl "${PREFIX}/include/"
    popd >/dev/null
fi

# 2. libogg + libopus estaticos
if [[ ! -f "${PREFIX}/lib/libogg.a" ]]; then
    echo "=== [Deps 2/5] Compilando libogg ${OGG_VERSION} (armle-v7) ==="
    rm -rf "${WORK}/libogg"
    mkdir -p "${WORK}/libogg"
    tar -xzf "/src/third_party/downloads/libogg-${OGG_VERSION}.tar.gz" -C "${WORK}/libogg" --strip-components=1
    pushd "${WORK}/libogg" >/dev/null
    ./configure --host=arm-unknown-nto-qnx6.5.0eabi CC=bb10-clang CFLAGS="-O2" --enable-static --disable-shared --prefix="${PREFIX}"
    make -j"${JOBS}" && make install
    popd >/dev/null
fi

if [[ ! -f "${PREFIX}/lib/libopus.a" ]]; then
    echo "=== [Deps 3/5] Compilando libopus ${OPUS_VERSION} (armle-v7) ==="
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
    echo "=== [Deps 4/5] Compilando libwebp ${WEBP_VERSION} (armle-v7) ==="
    rm -rf "${WORK}/libwebp" "${WORK}/libwebp-build"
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

# 4. TDLib v1.8.71 (patch QNX + 2 passos: host prepare_cross_compiling -> QNX armle-v7 tdjson_static)
if [[ ! -f "${PREFIX}/lib/libtdjson_static.a" ]]; then
    echo "=== [Deps 5/5] Aplicando patch QNX e compilando TDLib ${TD_REF} (armle-v7) ==="
    python3 - <<'PY'
from pathlib import Path

plat = Path("/src/third_party/td/tdutils/td/utils/port/platform.h")
p_txt = plat.read_text()
if "TD_QNX" not in p_txt:
    target = "#elif defined(__unix__)  // all unices not caught above"
    assert target in p_txt, "platform.h target anchor not found"
    p_txt = p_txt.replace(target, "#elif defined(__QNXNTO__)\n  #define TD_QNX 1\n" + target, 1)
    plat.write_text(p_txt)

cfg = Path("/src/third_party/td/tdutils/td/utils/port/config.h")
c_txt = cfg.read_text()
if "TD_QNX" not in c_txt:
    target = "#else\n  #error \"Poll's implementation is not defined\""
    assert target in c_txt, "config.h target anchor not found"
    c_txt = c_txt.replace(target, "#elif TD_QNX\n  #define TD_POLL_POLL 1\n  #define TD_EVENTFD_BSD 1\n" + target, 1)
    cfg.write_text(c_txt)

pth = Path("/src/third_party/td/tdutils/td/utils/port/path.cpp")
pth_txt = pth.read_text()
if "TD_QNX" not in pth_txt:
    target = "Result<bool> walk_path_dir(string &path, FileFd fd, const WalkFunction &func) {\n"
    assert target in pth_txt, "path.cpp target anchor not found"
    pth_txt = pth_txt.replace(target, target + "#if TD_QNX\n  fd.close();\n  return walk_path_dir(path, func);\n#else\n", 1)
    end_target = "  native_fd.release();\n  return walk_path_dir(path, subdir, func);\n}\n"
    assert end_target in pth_txt, "path.cpp end anchor not found"
    pth_txt = pth_txt.replace(end_target, "  native_fd.release();\n  return walk_path_dir(path, subdir, func);\n#endif\n}\n", 1)
    pth.write_text(pth_txt)

sig = Path("/src/third_party/td/tdutils/td/utils/port/signals.cpp")
s_txt = sig.read_text()
if "TD_QNX" not in s_txt:
    old_guard = "#if TD_PORT_POSIX && !TD_DARWIN_TV_OS && !TD_DARWIN_WATCH_OS"
    assert old_guard in s_txt, "signals.cpp guard anchor not found"
    s_txt = s_txt.replace(old_guard, "#if TD_PORT_POSIX && !TD_DARWIN_TV_OS && !TD_DARWIN_WATCH_OS && !TD_QNX")
    old_flags = "  act.sa_flags = SA_RESTART | SA_ONSTACK;"
    assert old_flags in s_txt, "signals.cpp sa_flags anchor not found"
    s_txt = s_txt.replace(old_flags, "#if TD_QNX\n  act.sa_flags = 0;\n#else\n  act.sa_flags = SA_RESTART | SA_ONSTACK;\n#endif", 1)
    sig.write_text(s_txt)

st = Path("/src/third_party/td/tdutils/td/utils/port/Stat.cpp")
st_txt = st.read_text()
if "TD_QNX" not in st_txt:
    warn_line = '    T().warning("Platform lacks support of precise access/modification file times, comment this line to continue");'
    assert warn_line in st_txt, "Stat.cpp warning line not found"
    st_txt = st_txt.replace(warn_line, "#if !TD_QNX\n" + warn_line + "\n#endif", 1)
    st.write_text(st_txt)
PY

    CC=clang CXX=clang++ cmake -S /src/third_party/td -B "${WORK}/td-gen" -DCMAKE_BUILD_TYPE=Release
    cmake --build "${WORK}/td-gen" --target prepare_cross_compiling --parallel "${JOBS}"

    cmake -S /src/third_party/td -B "${WORK}/td-bb10" \
        -DCMAKE_TOOLCHAIN_FILE=/opt/bb10-cxx20/share/bb10-cxx20.cmake \
        -DCMAKE_FIND_ROOT_PATH="${PREFIX};${SDK_TARGET};${SDK_TARGET}/armle-v7;/opt/bb10-cxx20" \
        -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_INSTALL_PREFIX="${PREFIX}" \
        -DTD_INSTALL_STATIC_LIBRARIES=ON \
        -DTD_INSTALL_SHARED_LIBRARIES=OFF \
        -DOPENSSL_FOUND=1 \
        -DOPENSSL_INCLUDE_DIR="${PREFIX}/include" \
        -DOPENSSL_CRYPTO_LIBRARY="${PREFIX}/lib/libcrypto.a" \
        -DOPENSSL_SSL_LIBRARY="${PREFIX}/lib/libssl.a" \
        -DZLIB_FOUND=1 \
        -DZLIB_LIBRARIES="${SDK_TARGET}/armle-v7/usr/lib/libz.so" \
        -DZLIB_INCLUDE_DIR="${SDK_TARGET}/usr/include" \
        -DCMAKE_C_STANDARD_LIBRARIES="-lsocket" \
        -DCMAKE_CXX_STANDARD_LIBRARIES="-lsocket"

    if ! cmake --build "${WORK}/td-bb10" --target tdjson_static --parallel "${JOBS}"; then
        echo "Retrying tdjson_static build with --parallel 1 (low-RAM fallback)..."
        cmake --build "${WORK}/td-bb10" --target tdjson_static --parallel 1
    fi

    cmake --install "${WORK}/td-bb10" --prefix "${PREFIX}" || true
    find "${WORK}/td-bb10" -name 'lib*.a' -not -path '*/CMakeFiles/*' -exec cp -f {} "${PREFIX}/lib/" \;
    mkdir -p "${PREFIX}/include/td/telegram"
    cp -f /src/third_party/td/td/telegram/td_json_client.h "${PREFIX}/include/td/telegram/"
    if [[ -f "${WORK}/td-bb10/td/telegram/tdjson_export.h" ]]; then
        cp -f "${WORK}/td-bb10/td/telegram/tdjson_export.h" "${PREFIX}/include/td/telegram/"
    fi
fi

echo "Dependencias ARMv7 construidas em ${PREFIX}"
ls -lh "${PREFIX}/lib/"lib*.a
