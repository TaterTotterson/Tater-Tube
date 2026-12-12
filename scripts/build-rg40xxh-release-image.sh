#!/usr/bin/env bash
# Build a test image from the checksum-pinned official ROCKNIX release.
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "${SCRIPT_DIR}/.." && pwd)"
case "${1:---build}" in
    --build) ;;
    --help|-h)
        echo 'Usage: scripts/build-rg40xxh-release-image.sh [--build]'
        echo 'Requires Docker, Git, Python 3 and curl; currently ARM64 build hosts only.'
        echo 'Builds the pinned DDR4/original-panel test image; never flashes or publishes.'
        exit 0 ;;
    *) echo 'Unknown option (see --help).' >&2; exit 2 ;;
esac
for tool in docker git python3 curl; do
    command -v "$tool" >/dev/null || { echo "Missing dependency: $tool" >&2; exit 1; }
done
CACHE="${REPO_ROOT}/.cache/rg40xxh-release"
OUTPUT="${RG40XXH_RELEASE_OUTPUT_DIR:-${REPO_ROOT}/out/rg40xxh/images/release}"
mkdir -p "$CACHE" "$OUTPUT"
read -r image url checksum < <(python3 - "$REPO_ROOT" <<'PY'
import json, pathlib, sys
lock = json.loads((pathlib.Path(sys.argv[1]) / 'packaging/rg40xxh/release.lock.json').read_text())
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
    sys.exit('Official image checksum mismatch; inspect the cached download before retrying.')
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
    --entrypoint python3 "$builder" /src/packaging/rg40xxh/assemble-release-image.py \
    --source /src --base-image "/base/$image" --work /work --output /output
