#!/usr/bin/env python3
"""Prepare a pinned ROCKNIX checkout and a snapshot of the local application.

This edits only the dedicated checkout, never this repo's Pi image configuration.
The generated archive is the complete input to the Linux-container build.
"""
import argparse
import gzip
import hashlib
import json
from pathlib import Path
import re
import shutil
import subprocess
import tarfile
import xml.etree.ElementTree as ET


SOURCE_ROOTS = {"src", "views", "modules", "assets", "scripts", "tests", "packaging"}
SOURCE_FILES = {"CMakeLists.txt", "Main.qml", "LICENSE", "update-manifest.json",
                "README.md", "BUILDING.md", "INSTALL.md", "RG40XXH.md", "HANDHELDS.md", "CHANGELOG.md", "TRADEMARKS.md"}
PACKAGE_PATH = Path("projects/ROCKNIX/packages/apps/tater-tube")
MANAGED_PATHS = {"projects/ROCKNIX/devices/H700/options", "projects/ROCKNIX/config.xml",
                 "projects/ROCKNIX/packages/virtual/image/package.mk", "config/optimize"}


def git(root, *args):
    return subprocess.check_output(["git", "-C", str(root), *args])


def patch_device_xml(text, memory, panel):
    tree = ET.fromstring(text)
    h700 = tree.find("H700")
    if h700 is None:
        raise ValueError("Pinned ROCKNIX source is missing its H700 configuration")
    dtb = "sun50i-h700-anbernic-rg40xx-h" + ("-v2-panel" if panel == "v2" else "")
    selected = h700.find(memory)
    if selected is None or not any(node.text == dtb for node in selected.findall("file")):
        raise ValueError(f"Upstream does not support {memory}/{dtb}")
    for child in list(h700):
        if child is not selected:
            h700.remove(child)
    selected.set("fdt", f"device_trees/{dtb}.dtb")
    selected.set("fdt_type", "fdt")
    return ET.tostring(tree, encoding="unicode") + "\n"


def prepare(source, upstream, output, memory="DDR4", panel="standard"):
    source, upstream, output = (Path(p).resolve() for p in (source, upstream, output))
    lock = json.loads((source / "packaging/rg40xxh/rocknix.lock.json").read_text())
    revision = lock["revision"]
    if git(upstream, "rev-parse", "HEAD").decode().strip() != revision:
        raise ValueError(f"ROCKNIX must be checked out at {revision}")
    # A repeated prepare is allowed, but unrelated upstream edits must survive.
    changed = git(upstream, "diff", "--name-only", "HEAD").decode().splitlines()
    if any(name not in MANAGED_PATHS for name in changed):
        raise ValueError("Dedicated ROCKNIX checkout has unrelated tracked changes")
    untracked = git(upstream, "ls-files", "--others", "--exclude-standard").decode().splitlines()
    if any(not name.startswith(str(PACKAGE_PATH) + "/") for name in untracked):
        raise ValueError("Dedicated ROCKNIX checkout has unrelated untracked files")

    package = upstream / PACKAGE_PATH
    if package.exists():
        shutil.rmtree(package)
    snapshot = package / "sources"
    snapshot.mkdir(parents=True)
    names = git(source, "ls-files", "-z", "--cached", "--others", "--exclude-standard").split(b"\0")
    digest = hashlib.sha256()
    for raw in sorted(set(names)):
        if not raw:
            continue
        relative = Path(raw.decode())
        if relative.parts[0] not in SOURCE_ROOTS and str(relative) not in SOURCE_FILES:
            continue
        path = source / relative
        if not path.exists():  # include local deletions in the snapshot
            continue
        if path.is_symlink():
            raise ValueError(f"Application source contains a symlink: {relative}")
        content = path.read_bytes()
        executable = bool(path.stat().st_mode & 0o111)
        digest.update(str(relative).encode() + b"\0" + bytes([executable]) + hashlib.sha256(content).digest())
        destination = snapshot / relative
        destination.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(path, destination)
        destination.chmod(0o755 if executable else 0o644)
    snapshot_hash = digest.hexdigest()
    version = re.search(r"project\(TaterTube VERSION ([\d.]+)", (snapshot / "CMakeLists.txt").read_text())[1]
    metadata = {
        "application_version": version,
        "application_revision": git(source, "rev-parse", "HEAD").decode().strip(),
        "application_source_sha256": snapshot_hash,
        "rocknix_revision": revision,
        "device": "rg40xxh", "memory": memory, "panel": panel,
        "hardware_tested": False, "status": lock["status"],
    }
    (package / "package.mk").write_text(
        (source / "packaging/rg40xxh/package.mk.in").read_text().replace("@SNAPSHOT@", snapshot_hash[:16]))
    shutil.copytree(source / "packaging/rg40xxh/files", package / "files")
    for path in (package / "files/usr").rglob("*"):
        if path.is_file():
            path.chmod(0o755)
    (package / "build-info.json").write_text(json.dumps(metadata, indent=2) + "\n")

    options_path = "projects/ROCKNIX/devices/H700/options"
    options = git(upstream, "show", f"HEAD:{options_path}").decode()
    if 'ADDITIONAL_PACKAGES=""' not in options:
        raise ValueError("Upstream H700 package selection changed; review integration")
    (upstream / options_path).write_text(options.replace('ADDITIONAL_PACKAGES=""', 'ADDITIONAL_PACKAGES="tater-tube"'))
    image_path = "projects/ROCKNIX/packages/virtual/image/package.mk"
    image = git(upstream, "show", f"HEAD:{image_path}").decode()
    (upstream / image_path).write_text(image + '\n# Tater Tube RG40XX H image integration\nPKG_DEPENDS_TARGET+=" tater-tube"\n')
    xml_path = "projects/ROCKNIX/config.xml"
    (upstream / xml_path).write_text(patch_device_xml(
        git(upstream, "show", f"HEAD:{xml_path}").decode(), memory, panel))
    # The pinned source hardcodes x86 host compiler flags despite providing an
    # ARM64 Dockerfile. Keep host tools native on Apple Silicon/Linux ARM hosts.
    optimize_path = "config/optimize"
    optimize = git(upstream, "show", f"HEAD:{optimize_path}").decode()
    original = 'HOST_CFLAGS="-march=x86-64 -mtune=generic -O2 -DNDEBUG -Wall -pipe -I$TOOLCHAIN/include"'
    if optimize.count(original) != 1:
        raise ValueError("Upstream host compiler flags changed; review integration")
    native_arm = original.replace("-march=x86-64", "-march=armv8-a")
    (upstream / optimize_path).write_text(optimize.replace(original,
        'case "$(uname -m)" in\n'
        f'  aarch64|arm64) {native_arm} ;;\n'
        f'  *) {original} ;;\n'
        'esac'))

    output.mkdir(parents=True, exist_ok=True)
    (output / "build-info.json").write_text(json.dumps(metadata, indent=2) + "\n")
    archive = output / "rocknix-source.tar.gz"
    # Use the Git inventory to avoid including build caches, downloaded sources,
    # credentials or a .git directory in the container input.
    files = git(upstream, "ls-files", "-z", "--cached", "--others", "--exclude-standard").split(b"\0")
    with archive.open("wb") as raw_archive, gzip.GzipFile(filename="", mode="wb", fileobj=raw_archive, mtime=0) as compressed:
        with tarfile.open(fileobj=compressed, mode="w|") as tar:
            for raw in sorted(set(files)):
                if not raw:
                    continue
                path = upstream / raw.decode()
                info = tar.gettarinfo(str(path), "rocknix/" + raw.decode())
                info.uid = info.gid = info.mtime = 0
                info.uname = info.gname = ""
                if path.is_file() and not path.is_symlink():
                    with path.open("rb") as stream:
                        tar.addfile(info, stream)
                else:
                    tar.addfile(info)
    (output / "SHA256SUMS.sources").write_text(hashlib.sha256(archive.read_bytes()).hexdigest() + "  " + archive.name + "\n")
    shutil.copyfile(source / "packaging/rg40xxh/build-in-container.sh", output / "build-in-container.sh")
    print(json.dumps(metadata, indent=2))
    print(f"Prepared container input: {archive}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path, default=Path(__file__).resolve().parents[1])
    parser.add_argument("--upstream", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--memory", choices=("DDR3", "DDR4"), default="DDR4")
    parser.add_argument("--panel", choices=("standard", "v2"), default="standard")
    args = parser.parse_args()
    try:
        prepare(args.source, args.upstream, args.output, args.memory, args.panel)
    except (ValueError, subprocess.CalledProcessError) as error:
        parser.exit(1, f"Preparation failed: {error}\n")


if __name__ == "__main__":
    main()
