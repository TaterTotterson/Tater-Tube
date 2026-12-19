#!/usr/bin/env bash
# Build the app/OTA artifacts in ordinary files. No SD card or device access.
set -euo pipefail
root=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
device=${MUOS_DEVICE:-rg40xxh}
while [[ $# -gt 0 ]]; do
    case "$1" in
        --device) device=${2:?Specify a handheld build ID}; shift 2 ;;
        --help|-h) echo 'Usage: scripts/build-muos-ota.sh [--device DEVICE]'; exit 0 ;;
        *) echo "Unknown option: $1" >&2; exit 2 ;;
    esac
done
device=$(python3 "$root/packaging/muos/profiles.py" --device "$device" | python3 -c 'import json,sys;print(json.load(sys.stdin)["id"])')
base_output=$root/out/muos
[[ "$device" = rg40xxh ]] || base_output=$root/out/muos/devices/$device
repository=${MUOS_OTA_REPOSITORY:-${GITHUB_REPOSITORY:-TaterTotterson/Tater-Tube-Retro}}
builder=${MUOS_SDK_IMAGE:-tater-tube-muos-image-builder:debian13}
output=${MUOS_OTA_OUTPUT_DIR:-$base_output/ota}
app_output=${MUOS_APP_OUTPUT_DIR:-$base_output/app-ota}
player=${MUOS_PLAYER_DIR:-$base_output/playback/runtime}
features=${MUOS_FEATURES_DIR:-$base_output/features/runtime}
mkdir -p "$output" "$app_output"
if [[ -n ${MUOS_OTA_RUNTIME_PACKAGE:-} ]]; then
    : "${MUOS_OTA_RUNTIME_SHA256:?Set the SHA-256 of the complete previous handheld OTA package}"
    python3 "$root/packaging/muos/prepare-ota-runtimes.py" \
        --package "$MUOS_OTA_RUNTIME_PACKAGE" --sha256 "$MUOS_OTA_RUNTIME_SHA256" \
        --output "$base_output/ota-reused-runtimes" --target "$device-muos2606-aarch64" --firmware-build db2a3bd0
    player=$base_output/ota-reused-runtimes/player
    features=$base_output/ota-reused-runtimes/features
fi
[[ -f "$player/bin/mpv.bin" && -f "$features/SHA256SUMS" ]] || { echo 'Complete handheld native runtimes are required.' >&2; exit 1; }
if ! docker image inspect "$builder" >/dev/null 2>&1; then
    base=tater-tube-rg40xxh-release-builder:debian13
    docker image inspect "$base" >/dev/null 2>&1 || \
        docker build --platform linux/arm64 -t "$base" -f "$root/packaging/rg40xxh/Dockerfile.release" "$root/packaging/rg40xxh"
    docker build --platform linux/arm64 -t "$builder" -f "$root/packaging/muos/Dockerfile.image" "$root/packaging/muos"
fi
docker volume create tater-tube-rg40xxh-release-work >/dev/null
docker run --rm --init --platform linux/arm64 --network none \
    --env QT_QPA_PLATFORM=offscreen --env QT_QUICK_BACKEND=software --env QSG_RENDER_LOOP=basic \
    --env "RG40XXH_OUTPUT_UID=$(id -u)" --env "RG40XXH_OUTPUT_GID=$(id -g)" \
    --mount type=volume,source=tater-tube-rg40xxh-release-work,target=/work \
    --mount "type=bind,source=$root,target=/src,readonly" \
    --mount "type=bind,source=$(cd "$player" && pwd),target=/player,readonly" \
    --mount "type=bind,source=$(cd "$features" && pwd),target=/features,readonly" \
    --mount "type=bind,source=$(cd "$app_output" && pwd),target=/output" \
    --entrypoint python3 "$builder" /src/packaging/muos/build-app.py \
    --source /src --work /work/muos-app-"$device" --output /output --release --player /player --features /features --device "$device" --repository "$repository"
RELEASE_ARGS=()
[[ -z ${MUOS_RELEASE_TAG:-} ]] || RELEASE_ARGS=(--release-tag "$MUOS_RELEASE_TAG")
python3 "$root/packaging/muos/build-ota.py" --application "$app_output/Tater-Tube-$device-muos.muxapp" \
    --output "$output" --source-archive "$app_output/tater-tube-source.tar.gz" \
    --repository "$repository" "${RELEASE_ARGS[@]}"
