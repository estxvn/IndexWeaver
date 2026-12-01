"""Download the pinned official open.mp distribution."""

import argparse
import hashlib
from pathlib import Path
import urllib.request


VERSION = "v1.6.7.3218"
RUNTIMES = {
    "windows-x86": (
        "open.mp-win-x86.zip",
        "db44b6cedc78e79fa4c7470ec81186ad9e880ad34529ae78fddfea70ec603223",
    ),
    "linux-x86": (
        "open.mp-linux-x86.tar.gz",
        "0f7bfe70bb68ea780fe24a910b69412046e53d10feb65a9d4a9de8ff1f7f1329",
    ),
}


def sha256(path):
    with path.open("rb") as source:
        return hashlib.file_digest(source, "sha256").hexdigest()


def check(path, platform):
    digest = sha256(path)
    if digest != RUNTIMES[platform][1]:
        raise ValueError(f"{path} does not match the pinned official {VERSION} {platform} asset")
    return digest


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--platform", choices=RUNTIMES, required=True)
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    name, expected = RUNTIMES[args.platform]
    url = f"https://github.com/openmultiplayer/open.mp/releases/download/{VERSION}/{name}"
    with urllib.request.urlopen(url, timeout=120) as response:
        payload = response.read(128 * 1024 * 1024 + 1)
    if len(payload) > 128 * 1024 * 1024 or hashlib.sha256(payload).hexdigest() != expected:
        raise SystemExit("Official runtime download failed size or SHA-256 verification")
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_bytes(payload)
    print(f"Verified {VERSION} {name} {expected}")


if __name__ == "__main__":
    main()
