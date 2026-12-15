#!/usr/bin/env bash
# Build a flashable image in ordinary files. Never accesses an SD device.
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "${SCRIPT_DIR}/.." && pwd)"
DEVICE=${MUOS_DEVICE:-rg40xxh}
RUNTIMES_ONLY=0
while [[ $# -gt 0 ]]; do
    case "$1" in
        --build) shift ;;
        --device) DEVICE=${2:?Specify a muOS device ID}; shift 2 ;;
        --runtimes-only) RUNTIMES_ONLY=1; shift ;;
        --help|-h)
            echo 'Usage: scripts/build-muos-image.sh [--device DEVICE] [--runtimes-only]'
            echo 'Build a pinned muOS image, complete app and matching OTA package.'
            echo 'Devices are listed in packaging/muos/devices.json (built-in Wi-Fi only).'
            echo 'Requires ARM64 Docker, internet initially and at least 50 GiB free.'
            echo 'Only ordinary image files are accessed; never an SD device.'
            exit 0 ;;
        *) echo "Unknown option: $1 (see --help)." >&2; exit 2 ;;
    esac
done
DEVICE=$(python3 "$REPO_ROOT/packaging/muos/profiles.py" --device "$DEVICE" | python3 -c 'import json,sys;print(json.load(sys.stdin)["id"])')
command -v docker >/dev/null || { echo 'Docker is required.' >&2; exit 1; }
ensure_image() {
    docker image inspect "$1" >/dev/null 2>&1 ||
        docker build --platform linux/arm64 -t "$1" -f "$REPO_ROOT/$2" "$REPO_ROOT/$3"
}
ensure_image tater-tube-rg40xxh-release-builder:debian13 packaging/rg40xxh/Dockerfile.release packaging/rg40xxh
ensure_image tater-tube-rg40xxh-stock-builder:ubuntu22.04 packaging/rg40xxh/Dockerfile.stock packaging/rg40xxh
ensure_image tater-tube-muos-player-builder:debian13 packaging/muos/Dockerfile.player packaging/muos
ensure_image tater-tube-muos-image-builder:debian13 packaging/muos/Dockerfile.image packaging/muos
if [[ -z ${MUOS_FEATURES_DIR:-} ]]; then
    ensure_image tater-tube-muos-runtimes-builder:debian13 packaging/muos/Dockerfile.runtimes packaging/muos
    ensure_image tater-tube-muos-ports-builder:debian13 packaging/muos/Dockerfile.ports packaging/muos
fi

CACHE="$REPO_ROOT/.cache/muos-$DEVICE"
if [[ "$DEVICE" = rg40xxh ]]; then
    OUTPUT="$REPO_ROOT/out/muos"
else
    OUTPUT="$REPO_ROOT/out/muos/devices/$DEVICE"
fi
FEATURES=${MUOS_FEATURES_DIR:-$OUTPUT/features/runtime}
mkdir -p "$CACHE" "$OUTPUT/playback" "$OUTPUT/app-complete" "$OUTPUT/features" "$OUTPUT/images-complete" "$OUTPUT/ports"
docker volume create tater-tube-rg40xxh-release-work >/dev/null
COMMON=(--rm --init --platform linux/arm64
    --env "RG40XXH_OUTPUT_UID=$(id -u)" --env "RG40XXH_OUTPUT_GID=$(id -g)"
    --mount "type=bind,source=$REPO_ROOT,target=/src,readonly")
BASE_ARGS=()
BASE_MOUNTS=()
BASE_ARCHIVE=${MUOS_BASE_ARCHIVE:-}
if [[ -z "$BASE_ARCHIVE" ]]; then
    BASE_FILE=$(python3 "$REPO_ROOT/packaging/muos/profiles.py" --device "$DEVICE" | python3 -c 'import json,sys;print(json.load(sys.stdin)["base"]["filename"])')
    SHARED_BASES=${MUOS_BASE_DOWNLOAD_DIR:-$REPO_ROOT/.cache/muos-multidevice/base-downloads}
    if [[ -f "$SHARED_BASES/$BASE_FILE" && ! -e "$SHARED_BASES/$BASE_FILE.aria2" ]]; then
        BASE_ARCHIVE="$SHARED_BASES/$BASE_FILE"
    fi
fi
if [[ -n "$BASE_ARCHIVE" ]]; then
    BASE_ARCHIVE=$(cd "$(dirname "$BASE_ARCHIVE")" && pwd)/$(basename "$BASE_ARCHIVE")
    BASE_MOUNTS=(--mount "type=bind,source=$BASE_ARCHIVE,target=/base-archive.img.gz,readonly")
    BASE_ARGS=(--archive /base-archive.img.gz)
fi
docker run "${COMMON[@]}" "${BASE_MOUNTS[@]}" --mount "type=bind,source=$CACHE,target=/cache" \
    --entrypoint python3 tater-tube-muos-image-builder:debian13 \
    /src/packaging/muos/prepare-base.py --source /src --cache /cache --device "$DEVICE" "${BASE_ARGS[@]}"
if [[ -z ${MUOS_FEATURES_DIR:-} ]]; then
    python3 "$REPO_ROOT/packaging/muos/prepare-runtimes.py" --source "$REPO_ROOT" --cache "$CACHE/runtimes"
    python3 "$REPO_ROOT/packaging/muos/prepare-ports.py" --source "$REPO_ROOT" --cache "$CACHE"
fi
docker run "${COMMON[@]}" \
    --mount type=volume,source=tater-tube-rg40xxh-release-work,target=/work \
    --mount "type=bind,source=$CACHE,target=/cache,readonly" \
    --mount "type=bind,source=$OUTPUT/playback,target=/output" \
    --entrypoint python3.10 tater-tube-muos-player-builder:debian13 \
    /src/packaging/muos/build-player.py --source /src --cache /cache \
    --work /work/muos-player-"$DEVICE" --output /output
if [[ -z ${MUOS_FEATURES_DIR:-} ]]; then
docker run "${COMMON[@]}" --network none \
    --env GIT_CONFIG_COUNT=1 --env GIT_CONFIG_KEY_0=safe.directory --env 'GIT_CONFIG_VALUE_0=*' \
    --mount type=volume,source=tater-tube-rg40xxh-release-work,target=/work \
    --mount "type=bind,source=$CACHE,target=/cache,readonly" \
    --mount "type=bind,source=$OUTPUT/features,target=/output" \
    --entrypoint python3 tater-tube-muos-runtimes-builder:debian13 \
    /src/packaging/muos/build-runtimes.py --source /src --cache /cache/runtimes \
    --work /work/muos-features --output /output/runtime
docker run "${COMMON[@]}" \
    --env GIT_CONFIG_COUNT=1 --env GIT_CONFIG_KEY_0=safe.directory --env 'GIT_CONFIG_VALUE_0=*' \
    --mount type=volume,source=tater-tube-rg40xxh-release-work,target=/work \
    --mount "type=bind,source=$CACHE,target=/cache,readonly" \
    --mount "type=bind,source=$OUTPUT/ports,target=/engines" \
    --mount "type=bind,source=$OUTPUT/features/runtime,target=/output" \
    --entrypoint python3 tater-tube-muos-ports-builder:debian13 \
    /src/packaging/muos/build-ports.py --source /src --cache /cache \
    --work /work/muos-ports --engines /engines --output /output
fi
[[ -f "$FEATURES/SHA256SUMS" ]] || { echo 'Missing verified handheld feature runtimes.' >&2; exit 1; }
if [[ "$RUNTIMES_ONLY" = 1 ]]; then
    exit 0
fi
docker run "${COMMON[@]}" \
    --mount type=volume,source=tater-tube-rg40xxh-release-work,target=/work \
    --mount "type=bind,source=$OUTPUT/playback/runtime,target=/player,readonly" \
    --mount "type=bind,source=$FEATURES,target=/features,readonly" \
    --mount "type=bind,source=$OUTPUT/app-complete,target=/output" \
    --entrypoint python3 tater-tube-rg40xxh-release-builder:debian13 \
    /src/packaging/muos/build-app.py --source /src --work /work/muos-release-"$DEVICE" \
    --output /output --release --player /player --features /features --device "$DEVICE" --repository "${GITHUB_REPOSITORY:-TaterTotterson/Tater-Tube-Retro}"
RELEASE_ARGS=()
if [[ -n ${MUOS_RELEASE_TAG:-} ]]; then
    RELEASE_ARGS=(--release-tag "$MUOS_RELEASE_TAG")
fi
python3 "$REPO_ROOT/packaging/muos/build-ota.py" \
    --application "$OUTPUT/app-complete/Tater-Tube-$DEVICE-muos.muxapp" \
    --source-archive "$OUTPUT/app-complete/tater-tube-source.tar.gz" \
    --output "$OUTPUT/ota" --repository "${GITHUB_REPOSITORY:-TaterTotterson/Tater-Tube-Retro}" \
    "${RELEASE_ARGS[@]}"
docker run "${COMMON[@]}" --privileged --network none --mount "type=bind,source=$CACHE,target=/cache" \
    --mount "type=bind,source=$OUTPUT/app-complete,target=/app,readonly" \
    --mount "type=bind,source=$OUTPUT/images-complete,target=/output" \
    --entrypoint python3 tater-tube-muos-image-builder:debian13 \
    /src/packaging/muos/assemble-image.py --source /src --base /cache/base.img \
    --application /app/Tater-Tube-"$DEVICE"-muos.muxapp --work /cache/image-work-complete --output /output --boot-mode tater --filesystem-writer kernel --device "$DEVICE" --base-layout /cache/base-layout.json \
    "${RELEASE_ARGS[@]}"
