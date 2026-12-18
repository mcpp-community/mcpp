#!/usr/bin/env python3
"""Contract tests for tools/pypi/build_wheels.py.

Offline: a synthetic release (a schema 2 manifest and a bundle of the real
layout) is built into wheels, and each wheel is read back the way pip reads it.
"""
import base64
import hashlib
import io
import json
import struct
import subprocess
import sys
import tarfile
import tempfile
import unittest
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
BUILDER = ROOT / "tools" / "pypi" / "build_wheels.py"
VERSION = "2026.1.2.3"
BUNDLE = f"mcpp-{VERSION}-openkal-bundle.tar.gz"
HOSTS = ["linux-aarch64", "linux-x86_64", "macos-aarch64", "macos-x86_64", "windows-x86_64"]


def macho(minos_major: int) -> bytes:
    """A Mach-O header with one LC_BUILD_VERSION, which is all the builder reads of a runner."""
    header = struct.pack("<IiiIIIII", 0xFEEDFACF, 0, 0, 2, 1, 24, 0, 0)
    return header + struct.pack("<IIIIII", 0x32, 24, 1, minos_major << 16, minos_major << 16, 0)


def make_bundle(path: Path, hosts: list[str] = HOSTS) -> None:
    root = path.name.removesuffix(".tar.gz")
    files = {
        f"{root}/bin/mcpp": (b"#!/bin/sh\n", 0o755),
        f"{root}/bin/mcpp.exe": (b"MZ", 0o755),
        f"{root}/LICENSE": (b"Apache-2.0", 0o644),
        f"{root}/README.md": (b"readme", 0o644),
        f"{root}/lib/x86_64/mcpp.oke": (b"IMAGE-x86_64", 0o755),
        f"{root}/lib/aarch64/mcpp.oke": (b"IMAGE-aarch64", 0o755),
    }
    for host in hosts:
        exe = ".exe" if host.startswith("windows") else ""
        data = macho(14) if host.startswith("macos") else f"RUNNER-{host}".encode()
        files[f"{root}/libexec/okrun/{host}/okrun{exe}"] = (data, 0o755)
    with tarfile.open(path, "w:gz") as t:
        for name, (data, mode) in files.items():
            info = tarfile.TarInfo(name)
            info.size, info.mode = len(data), mode
            t.addfile(info, io.BytesIO(data))


def make_release(d: Path, corrupt: bool = False, hosts: list[str] = HOSTS) -> None:
    make_bundle(d / BUNDLE, hosts)
    digest = "0" * 64 if corrupt else hashlib.sha256((d / BUNDLE).read_bytes()).hexdigest()
    assets = [{"form": "bundle", "name": BUNDLE, "sha256": digest, "hosts": hosts, "arches": ["aarch64", "x86_64"]},
              {"form": "okb", "name": f"mcpp-{VERSION}.okb", "sha256": "1" * 64}]
    (d / "mcpp-release.json").write_text(json.dumps(
        {"schema": 2, "version": VERSION, "tag": f"v{VERSION}", "assets": assets}))


def build(rel: Path, out: Path) -> subprocess.CompletedProcess:
    return subprocess.run([sys.executable, str(BUILDER), "--release-dir", str(rel),
                           "--out", str(out)], capture_output=True, text=True)


class WheelContract(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.rel = Path(self.tmp.name) / "rel"
        self.out = Path(self.tmp.name) / "dist"
        self.rel.mkdir()

    def tearDown(self):
        self.tmp.cleanup()

    def test_one_wheel_per_host_of_the_bundle_with_its_platform_tag(self):
        make_release(self.rel)
        r = build(self.rel, self.out)
        self.assertEqual(r.returncode, 0, r.stderr)
        tags = sorted(p.name.split("-", 2)[2].removesuffix(".whl") for p in self.out.glob("*.whl"))
        self.assertEqual(tags, sorted([
            "py3-none-manylinux_2_17_aarch64.manylinux2014_aarch64.musllinux_1_1_aarch64",
            "py3-none-manylinux_2_17_x86_64.manylinux2014_x86_64.musllinux_1_1_x86_64",
            "py3-none-macosx_14_0_arm64",
            "py3-none-macosx_14_0_x86_64",
            "py3-none-win_amd64",
        ]))

    def test_wheel_contents_record_and_modes(self):
        make_release(self.rel)
        self.assertEqual(build(self.rel, self.out).returncode, 0)
        hosts = {"aarch64.musllinux": "linux-aarch64", "x86_64.musllinux": "linux-x86_64",
                 "macosx_14_0_arm64": "macos-aarch64", "macosx_14_0_x86_64": "macos-x86_64",
                 "win_amd64": "windows-x86_64"}
        for whl in self.out.glob("*.whl"):
            host = next(h for key, h in hosts.items() if key in whl.name)
            arch = host.split("-", 1)[1]
            exe = ".exe" if host.startswith("windows") else ""
            runner = f"mcpp_bin/libexec/okrun/{host}/okrun{exe}"
            with zipfile.ZipFile(whl) as z:
                names = set(z.namelist())
                di = f"mcpp_bin-{VERSION}.dist-info"
                self.assertEqual(names, {
                    "mcpp_bin/__init__.py", "mcpp_bin/__main__.py",
                    runner, f"mcpp_bin/lib/{arch}/mcpp.oke",
                    f"{di}/LICENSE", f"{di}/METADATA", f"{di}/WHEEL",
                    f"{di}/entry_points.txt", f"{di}/RECORD",
                }, whl.name)
                self.assertEqual(z.read(f"mcpp_bin/lib/{arch}/mcpp.oke"), f"IMAGE-{arch}".encode())
                mode = z.getinfo(runner).external_attr >> 16
                self.assertTrue(mode & 0o111, f"{whl.name}: the runner is not executable")
                launcher = z.read("mcpp_bin/__init__.py").decode()
                self.assertIn(f'"libexec" / "okrun" / "{host}"', launcher)
                self.assertIn(f'"lib" / "{arch}" / "mcpp.oke"', launcher)
                self.assertIn("--argv0=", launcher)
                self.assertNotIn("MCPP_VENDORED_XLINGS", launcher)
                self.assertIn("mcpp = mcpp_bin:main", z.read(f"{di}/entry_points.txt").decode())
                meta = z.read(f"{di}/METADATA").decode()
                self.assertIn("Name: mcpp-bin\n", meta)
                self.assertIn(f"Version: {VERSION}\n", meta)
                for line in z.read(f"{di}/RECORD").decode().splitlines():
                    name, digest, size = line.split(",")
                    if name.endswith("RECORD"):
                        continue
                    data = z.read(name)
                    want = "sha256=" + base64.urlsafe_b64encode(
                        hashlib.sha256(data).digest()).rstrip(b"=").decode()
                    self.assertEqual((digest, int(size)), (want, len(data)), name)

    def test_a_bundle_whose_hash_disagrees_with_the_manifest_is_refused(self):
        make_release(self.rel, corrupt=True)
        r = build(self.rel, self.out)
        self.assertNotEqual(r.returncode, 0)
        self.assertIn("sha256", r.stderr)

    def test_a_bundle_missing_a_host_is_refused(self):
        make_release(self.rel, hosts=[h for h in HOSTS if not h.startswith("windows")])
        r = build(self.rel, self.out)
        self.assertNotEqual(r.returncode, 0)
        self.assertIn("windows", r.stderr)

    def test_a_schema_1_manifest_is_refused(self):
        make_release(self.rel)
        m = json.loads((self.rel / "mcpp-release.json").read_text())
        m["schema"] = 1
        (self.rel / "mcpp-release.json").write_text(json.dumps(m))
        r = build(self.rel, self.out)
        self.assertNotEqual(r.returncode, 0)
        self.assertIn("schema 2", r.stderr)


if __name__ == "__main__":
    unittest.main()
