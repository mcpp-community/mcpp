#!/usr/bin/env python3
"""Generate and validate the immutable mcpp GitHub release manifest.

Schema 2 (design 2026-12-18 §5.6): a release is two forms of the ok images,
named by `form`:

    bundle  mcpp-<version>-openkal-bundle.tar.gz   the images of `arches` and the
                                                   runner of each of `hosts`
                                                   (`<os>-<arch>`), read from the
                                                   archive itself
    okb     mcpp-<version>.okb                     the images as one ok package

Schema 1 named one archive per platform and architecture; releases up to
2026.12.18.1 carry it.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import re
import sys
import tarfile
from pathlib import Path
from typing import Any, NoReturn


SCHEMA_VERSION = 2
COMMIT_RE = re.compile(r"(?:[0-9a-fA-F]{40}|[0-9a-fA-F]{64})\Z")
VERSION_RE = re.compile(r"[0-9][0-9A-Za-z.+-]*\Z")
# A versioned asset of each form; the bundle's versionless alias is not one.
FORM_RES = {
    "bundle": re.compile(r"^mcpp-(?P<version>[0-9][0-9A-Za-z.+-]*)-openkal-bundle\.tar\.gz$"),
    "okb": re.compile(r"^mcpp-(?P<version>[0-9][0-9A-Za-z.+-]*)\.okb$"),
}
SIDECAR_RE = re.compile(r"^(?P<sha256>[0-9a-fA-F]{64})[ \t]+\*?(?P<name>\S+)$")


class ManifestError(RuntimeError):
    """A release violates the public manifest contract."""


def fail(message: str) -> NoReturn:
    raise ManifestError(message)


def load_release(path: Path) -> dict[str, Any]:
    try:
        release = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, UnicodeError, json.JSONDecodeError) as exc:
        fail(f"cannot read release JSON {path}: {exc}")
    if not isinstance(release, dict):
        fail("release JSON root must be an object")
    return release


def release_asset_names(release: dict[str, Any]) -> set[str]:
    raw_assets = release.get("assets")
    if not isinstance(raw_assets, list):
        fail("release JSON assets must be an array")

    names: set[str] = set()
    for index, raw_asset in enumerate(raw_assets):
        if not isinstance(raw_asset, dict):
            fail(f"release asset #{index} must be an object")
        name = raw_asset.get("name")
        if not isinstance(name, str) or not name:
            fail(f"release asset #{index} has no valid name")
        if name in names:
            fail(f"duplicate release asset name: {name}")
        names.add(name)
    return names


def sha256_file(path: Path) -> str:
    digest = hashlib.sha256()
    try:
        with path.open("rb") as stream:
            for chunk in iter(lambda: stream.read(1024 * 1024), b""):
                digest.update(chunk)
    except OSError as exc:
        fail(f"cannot read release asset {path}: {exc}")
    return digest.hexdigest()


def read_sidecar(path: Path, primary_name: str) -> str:
    try:
        lines = [
            line.strip()
            for line in path.read_text(encoding="utf-8").splitlines()
            if line.strip()
        ]
    except (OSError, UnicodeError) as exc:
        fail(f"cannot read sidecar {path}: {exc}")
    if len(lines) != 1:
        fail(f"sidecar must contain exactly one checksum record: {path.name}")
    match = SIDECAR_RE.fullmatch(lines[0])
    if match is None:
        fail(f"invalid SHA256 sidecar syntax: {path.name}")
    if match.group("name") != primary_name:
        fail(
            f"sidecar filename target mismatch: {path.name} names "
            f"{match.group('name')!r}, expected {primary_name!r}"
        )
    return match.group("sha256").lower()


def primary_asset_names(version: str) -> dict[str, str]:
    """The asset of each form a release of `version` publishes."""
    return {
        "bundle": f"mcpp-{version}-openkal-bundle.tar.gz",
        "okb": f"mcpp-{version}.okb",
    }


def required_primary_assets(version: str) -> set[str]:
    return set(primary_asset_names(version).values())


def bundle_contents(path: Path) -> tuple[list[str], list[str]]:
    """The hosts with a runner and the architectures with an image, as the bundle holds them:
    `<wrapper>/libexec/okrun/<host>/okrun[.exe]` and `<wrapper>/lib/<arch>/mcpp.oke`."""
    hosts: set[str] = set()
    arches: set[str] = set()
    try:
        with tarfile.open(path, "r:gz") as archive:
            for member in archive:
                parts = member.name.split("/")
                if not member.isfile():
                    continue
                if len(parts) == 5 and parts[1:3] == ["libexec", "okrun"] and parts[4] in ("okrun", "okrun.exe"):
                    hosts.add(parts[3])
                elif len(parts) == 4 and parts[1] == "lib" and parts[3] == "mcpp.oke":
                    arches.add(parts[2])
    except (OSError, tarfile.TarError) as exc:
        fail(f"cannot read the bundle {path.name}: {exc}")
    if not hosts or not arches:
        fail(f"the bundle {path.name} holds no runner or no image")
    return sorted(hosts), sorted(arches)


def generate_manifest(
    *,
    release: dict[str, Any],
    assets_dir: Path,
    version: str,
    tag: str,
    commit: str,
) -> dict[str, Any]:
    if VERSION_RE.fullmatch(version) is None:
        fail(f"invalid version: {version!r}")
    if tag != f"v{version}":
        fail(f"tag/version mismatch: expected v{version!s}, got {tag!r}")
    if COMMIT_RE.fullmatch(commit) is None:
        fail("commit must be a full 40- or 64-hex object ID")
    if release.get("tag_name") != tag:
        fail(
            f"release tag mismatch: release has {release.get('tag_name')!r}, "
            f"expected {tag!r}"
        )
    if release.get("draft") is not False:
        fail("release must have draft=false")
    if release.get("prerelease") is not False:
        fail("release must have prerelease=false")

    names = release_asset_names(release)
    for name in sorted(names):
        for form, pattern in FORM_RES.items():
            match = pattern.fullmatch(name)
            if match is not None and match.group("version") != version:
                fail(
                    f"asset version mismatch: {name!r} has "
                    f"{match.group('version')!r}, expected {version!r}"
                )

    expected = primary_asset_names(version)
    missing = sorted(name for name in expected.values() if name not in names)
    if missing:
        fail(f"missing required primary asset(s): {', '.join(missing)}")

    manifest_assets: list[dict[str, Any]] = []
    for form, name in expected.items():
        sidecar_name = f"{name}.sha256"
        if sidecar_name not in names:
            fail(f"missing sidecar release asset: {sidecar_name}")
        primary_path = assets_dir / name
        sidecar_path = assets_dir / sidecar_name
        if not primary_path.is_file():
            fail(f"missing downloaded primary asset: {primary_path}")
        if not sidecar_path.is_file():
            fail(f"missing downloaded sidecar: {sidecar_path}")

        expected_digest = read_sidecar(sidecar_path, name)
        actual_digest = sha256_file(primary_path)
        if actual_digest != expected_digest:
            fail(
                f"SHA256 mismatch for {name}: sidecar has {expected_digest}, "
                f"payload has {actual_digest}"
            )
        asset: dict[str, Any] = {"form": form, "name": name, "sha256": actual_digest}
        if form == "bundle":
            asset["hosts"], asset["arches"] = bundle_contents(primary_path)
        manifest_assets.append(asset)

    return {
        "schema": SCHEMA_VERSION,
        "version": version,
        "tag": tag,
        "commit": commit.lower(),
        "assets": manifest_assets,
    }


def parse_args(argv: list[str] | None = None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--release-json", required=True, type=Path)
    parser.add_argument("--assets-dir", required=True, type=Path)
    parser.add_argument("--version", required=True)
    parser.add_argument("--tag", required=True)
    parser.add_argument("--commit", required=True)
    parser.add_argument("--output", required=True, type=Path)
    return parser.parse_args(argv)


def main(argv: list[str] | None = None) -> int:
    args = parse_args(argv)
    try:
        release = load_release(args.release_json)
        manifest = generate_manifest(
            release=release,
            assets_dir=args.assets_dir,
            version=args.version,
            tag=args.tag,
            commit=args.commit,
        )
        rendered = json.dumps(manifest, indent=2, ensure_ascii=False) + "\n"
        args.output.parent.mkdir(parents=True, exist_ok=True)
        args.output.write_text(rendered, encoding="utf-8")
    except (ManifestError, OSError) as exc:
        print(f"release manifest error: {exc}", file=sys.stderr)
        return 2
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
