#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
IMAGE="${BB10_BUILDER_IMAGE:-ghcr.io/zsavajji/bb10-cxx20:latest}"
OUT_BAR="${ROOT}/build/bb10/com.estagiarius.estagigram.bar"

if [[ ! -f "${ROOT}/build/bb10/engine/estagigramd" || ! -f "${ROOT}/build/bb10/ui/libestagigram.so" ]]; then
    echo "Binarios ARMv7 ausentes. Execute ./scripts/build-bb10.sh primeiro." >&2
    exit 1
fi

docker run --rm --user "$(id -u):$(id -g)" -e "HOME=/tmp" -v "${ROOT}:/src" -w /src "${IMAGE}" bash -euo pipefail -c '
    blackberry-nativepackager \
        -package /src/build/bb10/com.estagiarius.estagigram.bar \
        -configuration Device-Release \
        -devMode \
        /src/bar-descriptor.xml
'

sha256sum "${OUT_BAR}" > "${OUT_BAR}.sha256"
ls -lh "${OUT_BAR}"
cat "${OUT_BAR}.sha256"
