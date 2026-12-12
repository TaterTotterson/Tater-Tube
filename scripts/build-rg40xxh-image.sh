#!/usr/bin/env bash
# Prepare or build the experimental RG40XX H image; does not flash any device.
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "${SCRIPT_DIR}/.." && pwd)"
UPSTREAM="${RG40XXH_ROCKNIX_DIR:-${REPO_ROOT}/.cache/rocknix-rg40xxh}"
OUTPUT="${RG40XXH_OUTPUT_DIR:-${REPO_ROOT}/out/rg40xxh}"
MODE="${1:---prepare-only}"

case "$MODE" in
    --prepare-only|--check|--build) ;;
    --help|-h)
        cat <<'EOF'
Usage: scripts/build-rg40xxh-image.sh [--prepare-only|--check|--build]

Default: prepare a pinned source snapshot without Docker or compiling an OS.
--check validates the upstream package configuration inside its build container.
--build compiles the OS and app in a persistent Linux Docker volume.

Options: RG40XXH_MEMORY=DDR4|DDR3, RG40XXH_PANEL=standard|v2,
         RG40XXH_JOBS=4, RG40XXH_OUTPUT_DIR, RG40XXH_ROCKNIX_DIR.
EOF
        exit 0 ;;
    *) echo "Unknown argument: $MODE (see --help)" >&2; exit 2 ;;
esac

for tool in git python3; do
    command -v "$tool" >/dev/null || { echo "Missing dependency: $tool" >&2; exit 1; }
done
read -r revision repository < <(python3 - "$REPO_ROOT" <<'PY'
import json, pathlib, sys
lock = json.loads((pathlib.Path(sys.argv[1]) / 'packaging/rg40xxh/rocknix.lock.json').read_text())
print(lock['revision'], lock['repository'])
PY
)
if [[ ! -d "$UPSTREAM/.git" ]]; then
    [[ ! -e "$UPSTREAM" ]] || { echo "Not an empty checkout path: $UPSTREAM" >&2; exit 1; }
    mkdir -p "$(dirname "$UPSTREAM")"
    git init "$UPSTREAM"
    git -C "$UPSTREAM" remote add origin "$repository"
    git -C "$UPSTREAM" fetch --depth 1 origin "$revision"
    git -C "$UPSTREAM" checkout --detach "$revision"
fi
python3 "$SCRIPT_DIR/prepare-rg40xxh-build.py" --source "$REPO_ROOT" \
    --upstream "$UPSTREAM" --output "$OUTPUT/input" \
    --memory "${RG40XXH_MEMORY:-DDR4}" --panel "${RG40XXH_PANEL:-standard}"
[[ "$MODE" != --prepare-only ]] || exit 0

command -v docker >/dev/null || { echo 'Install Docker to validate or build the OS.' >&2; exit 1; }
docker info >/dev/null
# Diagnose a full Docker VM before apt reports misleading signature failures.
# The base image is also needed by the upstream Dockerfile itself.
minimum_gb="${RG40XXH_MIN_FREE_GB:-4}"
[[ "$MODE" != --build ]] || minimum_gb="${RG40XXH_MIN_FREE_GB:-64}"
[[ "$minimum_gb" =~ ^[0-9]+$ ]] || { echo 'RG40XXH_MIN_FREE_GB must be an integer.' >&2; exit 2; }
docker run --rm --read-only --entrypoint /bin/sh ubuntu:jammy -c '
    free_kb=$(df -Pk / | awk "NR == 2 {print \$4}")
    if [ "$free_kb" -lt "$1" ]; then
        echo "Insufficient free space in Docker: ${free_kb} KiB available; at least $1 KiB required." >&2
        echo "Free Docker space or expand its disk before retrying. No existing Docker data was removed." >&2
        exit 1
    fi
' sh "$((minimum_gb * 1024 * 1024))"
builder="tater-tube-rg40xxh-builder:${revision:0:12}"
if ! docker image inspect "$builder" >/dev/null 2>&1; then
    docker build --tag "$builder" --file "$UPSTREAM/Dockerfile" "$UPSTREAM"
fi
volume="tater-tube-rg40xxh-${revision:0:12}"
docker volume create "$volume" >/dev/null
mkdir -p "$OUTPUT/images"
INPUT_ABS="$(cd "$OUTPUT/input" && pwd)"
IMAGES_ABS="$(cd "$OUTPUT/images" && pwd)"
docker_args=(run --rm --init --user 0 \
    --mount "type=volume,source=${volume},target=/work" \
    --mount "type=bind,source=${INPUT_ABS},target=/input,readonly" \
    --mount "type=bind,source=${IMAGES_ABS},target=/output" \
    --env "RG40XXH_JOBS=${RG40XXH_JOBS:-4}" \
    --env "RG40XXH_OUTPUT_UID=$(id -u)" --env "RG40XXH_OUTPUT_GID=$(id -g)")
if [[ "$MODE" = --build ]]; then
    docker "${docker_args[@]}" "$builder" bash /input/build-in-container.sh
else
    docker "${docker_args[@]}" "$builder" bash /input/build-in-container.sh --check
fi
