#!/usr/bin/env bash
# Build an app-only stock userspace probe. No device access or SD flashing.
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "${SCRIPT_DIR}/.." && pwd)"
case "${1:---build}" in
    --build) ;;
    --help|-h)
        echo 'Usage: scripts/build-rg40xxh-stock-probe.sh [--build]'
        echo 'Builds an ARM64 Ubuntu 22.04 offscreen app probe, not an SD image.'
        exit 0 ;;
    *) echo 'Unknown option (see --help).' >&2; exit 2 ;;
esac
command -v docker >/dev/null || { echo 'Docker is required.' >&2; exit 1; }
OUTPUT="${RG40XXH_STOCK_PROBE_OUTPUT_DIR:-${REPO_ROOT}/out/rg40xxh/stock-probe}"
mkdir -p "$OUTPUT"
OUTPUT_ABS="$(cd "$OUTPUT" && pwd)"
builder=tater-tube-rg40xxh-stock-builder:ubuntu22.04
docker build --tag "$builder" --file "$REPO_ROOT/packaging/rg40xxh/Dockerfile.stock" \
    "$REPO_ROOT/packaging/rg40xxh"
docker volume create tater-tube-rg40xxh-release-work >/dev/null
docker run --rm --init \
    --env "RG40XXH_OUTPUT_UID=$(id -u)" --env "RG40XXH_OUTPUT_GID=$(id -g)" \
    --mount type=volume,source=tater-tube-rg40xxh-release-work,target=/work \
    --mount "type=bind,source=${REPO_ROOT},target=/src,readonly" \
    --mount "type=bind,source=${OUTPUT_ABS},target=/output" \
    --entrypoint python3 "$builder" /src/packaging/rg40xxh/assemble-stock-probe.py \
    --source /src --work /work/stock-probe --output /output
