#!/usr/bin/env bash
# Build an application test archive, without device access or SD flashing.
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "${SCRIPT_DIR}/.." && pwd)"
case "${1:---build}" in
    --build) ;;
    --help|-h)
        echo 'Usage: scripts/build-muos-app-test.sh [--build]'
        echo 'Requires the ARM64 SDK built with packaging/rg40xxh/Dockerfile.release.'
        echo 'Builds a 20-second RG40XX H / muOS 2606.0 menu test, not an SD image.'
        exit 0 ;;
    *) echo 'Unknown option (see --help).' >&2; exit 2 ;;
esac
builder="${MUOS_SDK_IMAGE:-tater-tube-rg40xxh-release-builder:debian13}"
command -v docker >/dev/null || { echo 'Docker is required.' >&2; exit 1; }
docker image inspect "$builder" >/dev/null
OUTPUT="${MUOS_APP_OUTPUT_DIR:-${REPO_ROOT}/out/muos/app-test}"
mkdir -p "$OUTPUT"
OUTPUT_ABS="$(cd "$OUTPUT" && pwd)"
docker volume create tater-tube-rg40xxh-release-work >/dev/null
docker run --rm --init \
    --env "RG40XXH_OUTPUT_UID=$(id -u)" --env "RG40XXH_OUTPUT_GID=$(id -g)" \
    --mount type=volume,source=tater-tube-rg40xxh-release-work,target=/work \
    --mount "type=bind,source=${REPO_ROOT},target=/src,readonly" \
    --mount "type=bind,source=${OUTPUT_ABS},target=/output" \
    --entrypoint python3 "$builder" /src/packaging/muos/build-app.py \
    --source /src --work /work/muos-app --output /output
