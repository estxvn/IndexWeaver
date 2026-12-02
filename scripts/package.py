"""Build and verify a candidate package from the CMake install tree."""

import argparse
import hashlib
import json
from pathlib import Path
import re
import struct
import subprocess
import time
import zipfile

from download_runtime import sha256


PLATFORMS = {"windows-x86": "Index.dll", "linux-x86": "Index.so"}
REQUIRED_FILES = {
    "build-info.json", "include/omp_index.inc", "LICENSE", "README.md",
    "docs/omp-index-v2-audit.md", "docs/omp-index-v2-design.md",
    "licenses/open.mp-sdk/LICENSE.md", "licenses/compiler/license.txt", "licenses/glm/copying.txt",
    "licenses/robin-hood-hashing/LICENSE", "licenses/span-lite/LICENSE.txt",
    "licenses/string-view-lite/LICENSE.txt",
}


def require_x86(blob, platform):
    if platform == "windows-x86":
        if len(blob) >= 64 and blob[:2] == b"MZ":
            offset = struct.unpack_from("<I", blob, 60)[0]
            if blob[offset:offset + 6] == b"PE\0\0\x4c\x01":
                return
    elif len(blob) >= 20 and blob[:7] == b"\x7fELF\x01\x01\x01" and blob[18:20] == b"\x03\x00":
        return
    raise ValueError(f"Expected an x86 executable image for {platform}")


def verify_contents(read, names, platform):
    component = f"components/{PLATFORMS[platform]}"
    missing = (REQUIRED_FILES | {component}) - names
    if missing:
        raise ValueError(f"Missing package inputs: {', '.join(sorted(missing))}")
    binaries = {name for name in names if name.lower().startswith("components/")
                and name.lower().endswith((".dll", ".so"))}
    if binaries != {component}:
        raise ValueError(f"Unexpected package components: {', '.join(sorted(binaries - {component}))}")
    require_x86(read(component), platform)
    build = json.loads(read("build-info.json"))
    if build["project"] != "omp-index" or any(
        not re.fullmatch("[0-9a-f]{40}", revision) for revision in build["dependencies"].values()
    ):
        raise ValueError("Invalid build identity or dependency pins")
    include = read("include/omp_index.inc").decode("utf-8")
    version = re.escape(build["version"])
    if not re.search(rf'(?m)^#define\s+IDX_INCLUDE_VERSION\s+"{version}"\s*$', include):
        raise ValueError("Pawn include version differs from the build")
    return build


def git(*args):
    root = Path(__file__).resolve().parents[1]
    return subprocess.check_output(["git", *args], cwd=root, text=True).strip()


def build_zip(stage, platform, output):
    paths = {path.relative_to(stage).as_posix(): path for path in stage.rglob("*") if path.is_file()}
    paths.pop("manifest.json", None)
    build = verify_contents(lambda path: paths[path].read_bytes(), set(paths), platform)
    commit = git("rev-parse", "HEAD")
    dirty = bool(git("status", "--porcelain=v1", "--untracked-files=normal"))
    if build.get("source_commit") and (build["source_commit"] != commit or dirty):
        raise ValueError("A stamped candidate must be packaged from its exact clean source commit")
    manifest = build | {
        "platform": platform,
        "commit": commit,
        "worktree_dirty": dirty,
        "files": {name: sha256(path) for name, path in sorted(paths.items())},
    }
    output.mkdir(parents=True, exist_ok=True)
    name = f"omp-index-{build['version']}-{platform}.zip"
    destination = output / name
    stamp = time.gmtime(max(int(git("show", "-s", "--format=%ct", commit)), 315532800))[:6]
    with zipfile.ZipFile(destination, "w") as archive:
        for path in sorted(set(paths) | {"manifest.json"}):
            info = zipfile.ZipInfo(path, stamp)
            info.external_attr = 0o100644 << 16
            data = paths[path].read_bytes() if path in paths else (json.dumps(manifest, indent=2) + "\n").encode()
            archive.writestr(info, data, compress_type=zipfile.ZIP_DEFLATED, compresslevel=9)
    destination.with_suffix(".zip.sha256").write_text(f"{sha256(destination)}  {name}\n", encoding="ascii")
    verify_zip(destination, platform)
    print(destination)


def verify_zip(path, platform):
    checksum = path.with_suffix(".zip.sha256").read_text(encoding="ascii").split()
    if checksum != [sha256(path), path.name]:
        raise ValueError("Archive SHA-256 sidecar mismatch")
    with zipfile.ZipFile(path) as archive:
        names = archive.namelist()
        if len(set(names)) != len(names):
            raise ValueError("Duplicate archive member")
        build = verify_contents(archive.read, set(names), platform)
        manifest = json.loads(archive.read("manifest.json"))
        if any(manifest[key] != value for key, value in build.items()) or manifest["platform"] != platform:
            raise ValueError("Manifest identity mismatch")
        if not re.fullmatch("[0-9a-f]{40}", manifest["commit"]):
            raise ValueError("Invalid source commit")
        files = manifest["files"]
        if set(files) != set(names) - {"manifest.json"} or any(
            hashlib.sha256(archive.read(name)).hexdigest() != digest for name, digest in files.items()
        ):
            raise ValueError("Package payload SHA-256 manifest mismatch")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    subparsers = parser.add_subparsers(dest="action", required=True)
    create = subparsers.add_parser("build")
    create.add_argument("--stage", type=Path, required=True)
    create.add_argument("--out", type=Path, required=True)
    verify = subparsers.add_parser("verify")
    verify.add_argument("--archive", type=Path, required=True)
    for command in (create, verify):
        command.add_argument("--platform", choices=PLATFORMS, required=True)
    args = parser.parse_args()
    if args.action == "build":
        build_zip(args.stage, args.platform, args.out)
    else:
        verify_zip(args.archive, args.platform)
        print(f"Verified {args.archive}")


if __name__ == "__main__":
    main()
