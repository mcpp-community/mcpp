#!/usr/bin/env python3
"""Build the `mcpp-bin` PyPI wheels from one published mcpp release.

A release is two forms of mcpp's ok images (design 2026-12-18 §5.6); a wheel is
cut from its openkal bundle, one per host the bundle carries a runner for:

    mcpp_bin/__init__.py                      launcher (the `mcpp` console script)
    mcpp_bin/libexec/okrun/<host>/okrun[.exe] this host's runner
    mcpp_bin/lib/<arch>/mcpp.oke              the image of this host's architecture

The launcher starts the runner with the image, as the bundle's own launcher does,
and pins MCPP_HOME to the per-user home, for the reason tools/aur/README.md
gives: mcpp takes a home from the directory it was unpacked into, and
site-packages is not a place a per-user home may be written into.

INPUT IS THE RELEASE MANIFEST, NOT THE ASSET LISTING. `mcpp-release.json`
(schema 2) is the release workflow's statement of which assets are complete and
which hosts the bundle runs on (docs/92). A wheel is built only for a host it
names, and only from a bundle whose sha256 matches it.

The wheels are written by hand with the standard library. A wheel is a zip
with three metadata files, and a build backend would add a dependency without
adding anything this script needs.

Usage:
  build_wheels.py --tag v2026.12.20.1 --out dist/
  build_wheels.py --release-dir DIR --out dist/     # offline, from local files
"""
from __future__ import annotations

import argparse
import base64
import hashlib
import io
import json
import shutil
import struct
import sys
import tarfile
import tempfile
import urllib.request
import zipfile
from pathlib import Path

REPO = "mcpp-community/mcpp"
DIST_NAME = "mcpp-bin"
WHEEL_NAME = "mcpp_bin"
SUMMARY = "Modern C++ module-first build tool (prebuilt mcpp)"

# A host of the bundle (`<os>-<arch>`, as its runners are named) -> its wheel platform tag.
# The Linux runners are fully static, so one wheel serves glibc and musl installers; the
# glibc floor is the lowest manylinux tag pip on the architecture accepts. A macOS tag takes
# the floor the runner states (LC_BUILD_VERSION), in `{minos}`.
PLATFORM_TAGS = {
    "linux-x86_64": "manylinux_2_17_x86_64.manylinux2014_x86_64.musllinux_1_1_x86_64",
    "linux-aarch64": "manylinux_2_17_aarch64.manylinux2014_aarch64.musllinux_1_1_aarch64",
    "macos-aarch64": "macosx_{minos}_arm64",
    "macos-x86_64": "macosx_{minos}_x86_64",
    "windows-x86_64": "win_amd64",
}

LAUNCHER = '''\
"""mcpp launcher installed by the `mcpp-bin` PyPI package.

mcpp is an ok image; this host's runner starts it. mcpp writes its home --
registry, caches and downloaded toolchains -- into MCPP_HOME. The package
directory is shared and may be read-only, so the launcher pins the per-user home
that install.sh uses. A value the user already exported is kept.
"""
import os
import subprocess
import sys
from pathlib import Path

__version__ = "{version}"

_HERE = Path(__file__).resolve().parent
_EXE = ".exe" if os.name == "nt" else ""


def runner() -> Path:
    return _HERE / "libexec" / "okrun" / "{host}" / ("okrun" + _EXE)


def image() -> Path:
    return _HERE / "lib" / "{arch}" / "mcpp.oke"


def main() -> None:
    os.environ.setdefault("MCPP_HOME", str(Path.home() / ".mcpp"))
    # The name mcpp is told it was started by: this command's, as the bundle's launcher
    # passes its own.
    argv = [str(runner()), "--argv0=" + sys.argv[0], str(image()), *sys.argv[1:]]
    if os.name == "nt":
        # No exec on Windows: wait for the child and forward its status.
        # Ctrl+C reaches the child through the shared console; the launcher
        # only has to outlive it.
        try:
            rc = subprocess.call(argv)
        except KeyboardInterrupt:
            rc = 130
        sys.exit(rc)
    os.execv(argv[0], argv)


if __name__ == "__main__":
    main()
'''

MAIN = "from mcpp_bin import main\n\nmain()\n"


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def fetch(url: str, dest: Path) -> None:
    for attempt in range(4):
        try:
            with urllib.request.urlopen(url, timeout=120) as r, dest.open("wb") as f:
                shutil.copyfileobj(r, f)
            return
        except OSError as e:
            if attempt == 3:
                raise
            print(f"retry {attempt + 1}: {url}: {e}", file=sys.stderr)


def bundle_members(bundle: Path) -> dict[str, tuple[bytes, bool]]:
    """{path under the bundle's root: (bytes, executable)} for the runners, the images and
    LICENSE."""
    out: dict[str, tuple[bytes, bool]] = {}
    with tarfile.open(bundle, "r:gz") as t:
        for m in t.getmembers():
            rel = m.name.split("/", 1)[-1] if "/" in m.name else ""
            parts = rel.split("/")
            wanted = (rel == "LICENSE"
                      or (len(parts) == 4 and parts[:2] == ["libexec", "okrun"])
                      or (len(parts) == 3 and parts[0] == "lib" and parts[2] == "mcpp.oke"))
            if wanted and m.isfile():
                out[rel] = (t.extractfile(m).read(), bool(m.mode & 0o111))
    if "LICENSE" not in out:
        raise SystemExit(f"{bundle.name}: the bundle has no LICENSE")
    return out


def macho_minos(data: bytes) -> str:
    """The macOS floor a Mach-O program states (LC_BUILD_VERSION), as a wheel tag spells it."""
    if len(data) < 32 or struct.unpack_from("<I", data, 0)[0] != 0xFEEDFACF:
        raise SystemExit("a macOS runner is not a 64-bit Mach-O program")
    ncmds = struct.unpack_from("<I", data, 16)[0]
    off = 32
    for _ in range(ncmds):
        cmd, size = struct.unpack_from("<II", data, off)
        if cmd == 0x32:  # LC_BUILD_VERSION: platform, minos (xxxx.yy.zz)
            minos = struct.unpack_from("<I", data, off + 12)[0]
            return f"{minos >> 16}_{(minos >> 8) & 0xFF}"
        off += size
    raise SystemExit("a macOS runner states no LC_BUILD_VERSION")


def host_members(host: str, members: dict[str, tuple[bytes, bool]]) -> tuple[str, dict[str, tuple[bytes, bool]]]:
    """The wheel platform tag of `host` and what its wheel carries."""
    system, arch = host.split("-", 1)
    exe = ".exe" if system == "windows" else ""
    runner, image = f"libexec/okrun/{host}/okrun{exe}", f"lib/{arch}/mcpp.oke"
    for need in (runner, image):
        if need not in members:
            raise SystemExit(f"the bundle has no {need}")
    tag = PLATFORM_TAGS[host]
    if "{minos}" in tag:
        tag = tag.format(minos=macho_minos(members[runner][0]))
    return tag, {rel: members[rel] for rel in (runner, image, "LICENSE")}


def record_hash(data: bytes) -> str:
    digest = hashlib.sha256(data).digest()
    return "sha256=" + base64.urlsafe_b64encode(digest).rstrip(b"=").decode()


def metadata(version: str, readme: str) -> str:
    return "\n".join([
        "Metadata-Version: 2.1",
        f"Name: {DIST_NAME}",
        f"Version: {version}",
        f"Summary: {SUMMARY}",
        f"Home-page: https://github.com/{REPO}",
        "License: Apache-2.0",
        f"Project-URL: Source, https://github.com/{REPO}",
        f"Project-URL: Documentation, https://github.com/{REPO}/tree/main/docs",
        f"Project-URL: Changelog, https://github.com/{REPO}/blob/main/CHANGELOG.md",
        "Classifier: License :: OSI Approved :: Apache Software License",
        "Classifier: Programming Language :: C++",
        "Classifier: Topic :: Software Development :: Build Tools",
        "Classifier: Operating System :: POSIX :: Linux",
        "Classifier: Operating System :: MacOS",
        "Classifier: Operating System :: Microsoft :: Windows",
        "Requires-Python: >=3.8",
        "Description-Content-Type: text/markdown",
        "",
        readme,
    ])


def build_wheel(version: str, host: str, platform_tag: str, members: dict[str, tuple[bytes, bool]],
                readme: str, out_dir: Path) -> Path:
    tag = f"py3-none-{platform_tag}"
    dist_info = f"{WHEEL_NAME}-{version}.dist-info"
    files: list[tuple[str, bytes, bool]] = [
        (f"{WHEEL_NAME}/__init__.py",
         LAUNCHER.format(version=version, host=host, arch=host.split("-", 1)[1]).encode(), False),
        (f"{WHEEL_NAME}/__main__.py", MAIN.encode(), False),
    ]
    for rel, (data, _) in sorted(members.items()):
        if rel == "LICENSE":
            files.append((f"{dist_info}/LICENSE", data, False))
        else:
            # The runner starts; the image is read by it, and is marked as the bundle marks it.
            files.append((f"{WHEEL_NAME}/{rel}", data, True))
    files += [
        (f"{dist_info}/METADATA", metadata(version, readme).encode(), False),
        (f"{dist_info}/WHEEL", (
            "Wheel-Version: 1.0\n"
            "Generator: mcpp tools/pypi/build_wheels.py\n"
            "Root-Is-Purelib: false\n"
            + "".join(f"Tag: py3-none-{p}\n" for p in platform_tag.split("."))
        ).encode(), False),
        (f"{dist_info}/entry_points.txt",
         b"[console_scripts]\nmcpp = mcpp_bin:main\n", False),
    ]
    record_name = f"{dist_info}/RECORD"
    record = io.StringIO()
    for name, data, _ in files:
        record.write(f"{name},{record_hash(data)},{len(data)}\n")
    record.write(f"{record_name},,\n")
    files.append((record_name, record.getvalue().encode(), False))

    out_dir.mkdir(parents=True, exist_ok=True)
    path = out_dir / f"{WHEEL_NAME}-{version}-{tag}.whl"
    with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as z:
        for name, data, is_exec in files:
            info = zipfile.ZipInfo(name, date_time=(2020, 1, 1, 0, 0, 0))
            info.compress_type = zipfile.ZIP_DEFLATED
            # pip applies the executable bits it finds in the entry's mode.
            info.external_attr = ((0o755 if is_exec else 0o644) | 0o100000) << 16
            z.writestr(info, data)
    return path


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    src = ap.add_mutually_exclusive_group(required=True)
    src.add_argument("--tag", help="release tag, e.g. v2026.12.20.1")
    src.add_argument("--release-dir", type=Path,
                     help="directory holding mcpp-release.json and its bundle")
    ap.add_argument("--out", type=Path, required=True)
    ap.add_argument("--readme", type=Path,
                    default=Path(__file__).with_name("README.pypi.md"))
    args = ap.parse_args(argv)

    with tempfile.TemporaryDirectory() as tmp:
        rel_dir = args.release_dir or Path(tmp)
        base = f"https://github.com/{REPO}/releases/download/{args.tag}"
        manifest_path = rel_dir / "mcpp-release.json"
        if args.tag:
            fetch(f"{base}/mcpp-release.json", manifest_path)
        manifest = json.loads(manifest_path.read_text())
        version = manifest["version"]
        if args.tag and manifest.get("tag") != args.tag:
            raise SystemExit(f"manifest names {manifest.get('tag')}, expected {args.tag}")
        readme = args.readme.read_text().replace("{version}", version)

        if manifest.get("schema") != 2:
            raise SystemExit(f"expected release manifest schema 2, got {manifest.get('schema')!r}")
        bundle_row = next((a for a in manifest["assets"] if a.get("form") == "bundle"), None)
        if bundle_row is None:
            raise SystemExit("the manifest names no bundle")
        bundle = rel_dir / bundle_row["name"]
        if args.tag:
            fetch(f"{base}/{bundle_row['name']}", bundle)
        got = sha256_file(bundle)
        if got != bundle_row["sha256"]:
            raise SystemExit(f"{bundle_row['name']}: sha256 {got} != manifest {bundle_row['sha256']}")
        members = bundle_members(bundle)

        missing = sorted(set(PLATFORM_TAGS) - set(bundle_row["hosts"]))
        if missing:
            raise SystemExit(f"the bundle carries no runner for {missing}")
        for host in bundle_row["hosts"]:
            if host not in PLATFORM_TAGS:
                print(f"skip {host}: no wheel platform for it")
                continue
            tag, carried = host_members(host, members)
            wheel = build_wheel(version, host, tag, carried, readme, args.out)
            print(f"built {wheel.name} ({wheel.stat().st_size} bytes)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
