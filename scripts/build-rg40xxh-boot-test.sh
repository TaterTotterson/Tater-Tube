#!/usr/bin/env bash
# Prepare a plain official DDR3 ROCKNIX boot test. Never flashes physical media.
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "${SCRIPT_DIR}/.." && pwd)"
case "${1:---build}" in
    --build) ;;
    --help|-h)
        echo 'Usage: scripts/build-rg40xxh-boot-test.sh [--build]'
        echo 'Prepares a plain DDR3 RG40XX H image; Tater Tube is not included.'
        echo 'RG40XXH_PANEL=standard (default) or v2 selects the panel.'
        exit 0 ;;
    *) echo 'Unknown option (see --help).' >&2; exit 2 ;;
esac
PANEL="${RG40XXH_PANEL:-standard}"
case "$PANEL" in standard|v2) ;; *) echo 'Panel must be standard or v2.' >&2; exit 2 ;; esac
for tool in docker python3 curl; do
    command -v "$tool" >/dev/null || { echo "Missing dependency: $tool" >&2; exit 1; }
done
CACHE="${REPO_ROOT}/.cache/rg40xxh-release"
OUTPUT="${RG40XXH_BOOT_TEST_OUTPUT_DIR:-${REPO_ROOT}/out/rg40xxh/boot-baseline}"
mkdir -p "$CACHE" "$OUTPUT"
read -r image url checksum < <(python3 - "$REPO_ROOT" <<'PY'
import json, pathlib, sys
lock = json.loads((pathlib.Path(sys.argv[1]) / 'packaging/rg40xxh/boot-test.lock.json').read_text())
print(lock['image'], lock['url'], lock['sha256'])
PY
)
if [[ ! -f "$CACHE/$image" ]]; then
    curl -fL --retry 3 --continue-at - --output "$CACHE/${image}.partial" "$url"
    mv "$CACHE/${image}.partial" "$CACHE/$image"
fi
python3 - "$CACHE/$image" "$checksum" <<'PY'
import hashlib, sys
with open(sys.argv[1], 'rb') as stream:
    digest = hashlib.sha256()
    for block in iter(lambda: stream.read(1024 * 1024), b''):
        digest.update(block)
if digest.hexdigest() != sys.argv[2]:
    sys.exit('Official DDR3 image checksum mismatch; inspect the cached download.')
PY
builder=tater-tube-rg40xxh-release-builder:debian13
docker build --tag "$builder" --file "$REPO_ROOT/packaging/rg40xxh/Dockerfile.release" \
    "$REPO_ROOT/packaging/rg40xxh"
docker volume create tater-tube-rg40xxh-release-work >/dev/null
OUTPUT_ABS="$(cd "$OUTPUT" && pwd)"
docker run --rm --init \
    --env "RG40XXH_OUTPUT_UID=$(id -u)" --env "RG40XXH_OUTPUT_GID=$(id -g)" \
    --mount type=volume,source=tater-tube-rg40xxh-release-work,target=/work \
    --mount "type=bind,source=${REPO_ROOT},target=/src,readonly" \
    --mount "type=bind,source=${CACHE},target=/base,readonly" \
    --mount "type=bind,source=${OUTPUT_ABS},target=/output" \
    --entrypoint python3 "$builder" /src/packaging/rg40xxh/assemble-boot-test.py \
    --source /src --base-image "/base/$image" --work /work/boot-baseline \
    --output /output --panel "$PANEL"
