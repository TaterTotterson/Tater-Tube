#!/usr/bin/env bash
# The publisher adds the per-platform manifests and one shared checksum file.
set -euo pipefail
RELEASE_VERSION="$1"
release_dir="$2"
steam_output="${STEAM_OUTPUT_DIR:-out/steam}"
[[ "$RELEASE_VERSION" =~ ^v[0-9]+\.[0-9]+\.[0-9]+(-[A-Za-z0-9.-]+)?$ ]]
test -x "$steam_output/depot/usr/bin/tater-tube"
mkdir -p "$release_dir"
test -z "$(ls -A "$release_dir")" || { echo "Choose an empty release directory." >&2; exit 1; }
release_root="Tater-Tube-Steam-${RELEASE_VERSION}-linux-x86_64"
archive="${release_root}.tar.zst"
artwork_root="Tater-Tube-Steam-Artwork"
artwork_archive="${artwork_root}.tar.gz"
source_date_epoch="${SOURCE_DATE_EPOCH:-$(git show -s --format=%ct HEAD)}"
mkdir -p "${release_dir}/${artwork_root}"

install -m 0755 scripts/install-steam-deck.sh \
  "${release_dir}/install-steam-deck.sh"
install -m 0755 packaging/steam-deck/Install-Tater-Tube.desktop \
  "${release_dir}/Install-Tater-Tube.desktop"
install -m 0644 assets/steam/library/generated/library-header.png \
  "${release_dir}/${artwork_root}/wide-grid.png"
install -m 0644 assets/steam/library/generated/library-capsule.png \
  "${release_dir}/${artwork_root}/portrait-grid.png"
install -m 0644 assets/steam/library/generated/library-hero.png \
  "${release_dir}/${artwork_root}/hero.png"
install -m 0644 assets/steam/library/generated/library-logo.png \
  "${release_dir}/${artwork_root}/logo.png"
install -m 0644 assets/steam/library/generated/shortcut-icon.png \
  "${release_dir}/${artwork_root}/icon.png"

tar \
  --sort=name \
  --mtime="@${source_date_epoch}" \
  --owner=0 \
  --group=0 \
  --numeric-owner \
  -czf "${release_dir}/${artwork_archive}" \
  -C "${release_dir}" "${artwork_root}"
rm -rf "${release_dir:?}/${artwork_root}"

tar \
  --sort=name \
  --mtime="@${source_date_epoch}" \
  --owner=0 \
  --group=0 \
  --numeric-owner \
  --transform="s,^depot,${release_root}," \
  -I 'zstd -10 -T0' \
  -cf "${release_dir}/${archive}" \
  -C "${steam_output}" depot

zstd --test "$release_dir/$archive"
tar --zstd -tf "$release_dir/$archive" >/dev/null
tar -tzf "$release_dir/$artwork_archive" >/dev/null
