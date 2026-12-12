#!/usr/bin/env bash
set -euo pipefail

if [[ "$(id -u)" = 0 ]]; then
    # The named Docker volume supplies a Linux filesystem, including on macOS.
    # ROCKNIX itself must be built by an unprivileged user.
    chown docker:docker /work
    runuser -u docker -- bash /input/build-in-container.sh "$@"
    if [[ "${1:-}" != --check ]]; then
        # Copy only this build's artifacts and preserve host ownership. Never
        # change the owner of the host's output directory to the container UID.
        while read -r _checksum name; do
            cp "/work/export/${name}" "/output/${name}"
            chown "${RG40XXH_OUTPUT_UID}:${RG40XXH_OUTPUT_GID}" "/output/${name}"
        done </work/export/SHA256SUMS.txt
        for name in build-info.json SHA256SUMS.txt; do
            cp "/work/export/${name}" "/output/${name}"
            chown "${RG40XXH_OUTPUT_UID}:${RG40XXH_OUTPUT_GID}" "/output/${name}"
        done
    fi
    exit 0
fi

cd /input
sha256sum --check SHA256SUMS.sources
cd /work
# Replace our generated package completely so a deleted app file cannot survive
# in the persistent build volume. Keep the upstream toolchain/build caches.
rm -rf /work/rocknix/projects/ROCKNIX/packages/apps/tater-tube
tar --no-same-owner -xzf /input/rocknix-source.tar.gz
cd /work/rocknix
if [[ ! -d .git ]]; then
    git init --quiet
    git remote add origin https://github.com/ROCKNIX/distribution.git
    git symbolic-ref HEAD refs/heads/tater-tube-rg40xxh
fi
CUSTOM_GIT_HASH="$(python3 -c 'import json; print(json.load(open("/input/build-info.json"))["rocknix_revision"])')"
export CUSTOM_GIT_HASH
export PROJECT=ROCKNIX DEVICE=H700 ARCH=aarch64
export EMULATION_DEVICE=no ENABLE_32BIT=no BASE_ONLY=false
export CONCURRENCY_MAKE_LEVEL="${RG40XXH_JOBS:-4}"
export CONCURRENCY_LOAD="${RG40XXH_JOBS:-4}"

if [[ "${1:-}" = --check ]]; then
    ./scripts/checkdeps
    # Resolve the real upstream options/package recipe without compiling.
    # Upstream configuration expects unset optional variables to expand empty.
    set +u
    # shellcheck source=/dev/null
    . config/options tater-tube
    set -u
    test "$PKG_NAME" = tater-tube
    test "$TARGET_ARCH" = aarch64
    test "$ADDITIONAL_PACKAGES" = tater-tube
    case " $PKG_DEPENDS_TARGET " in *" qt6 "*) ;; *) exit 1 ;; esac
    set +u
    # shellcheck source=/dev/null
    . config/options image
    set -u
    case " $PKG_DEPENDS_TARGET " in *" tater-tube "*) ;; *) exit 1 ;; esac
    # Validate the real host flags, rather than just compiler availability.
    read -r -a host_flags <<<"$HOST_CFLAGS $HOST_LDFLAGS"
    printf 'int main(void) { return 0; }\n' | \
        "$LOCAL_CC" "${host_flags[@]}" -x c -o /work/host-compiler-smoke -
    /work/host-compiler-smoke
    printf 'ROCKNIX H700 package configuration validated.\n'
    exit 0
fi

./scripts/build_distro
shopt -s nullglob
images=(target/ROCKNIX-H700.aarch64-*.img.gz)
if [[ ${#images[@]} != 1 ]]; then
    printf 'Expected one selected-memory image; found %d.\n' "${#images[@]}" >&2
    exit 1
fi
profile=$(python3 -c 'import json; m=json.load(open("/input/build-info.json")); print(m["application_version"]+"-"+m["memory"].lower()+"-"+m["panel"])')
name="Tater-Tube-${profile}-rg40xxh-experimental.img.gz"
mkdir -p /work/export
cp "${images[0]}" "/work/export/${name}"
cp /input/build-info.json /work/export/build-info.json
cp /input/rocknix-source.tar.gz /work/export/rocknix-source.tar.gz
cd /work/export
sha256sum "$name" rocknix-source.tar.gz > SHA256SUMS.txt
echo "Experimental image: /output/${name}"
