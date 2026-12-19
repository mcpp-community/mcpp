#!/usr/bin/env bash
# requires: macos ios-device
# 1180 -- `mcpp run --target aarch64-ios --pkg-format app` on a real device (design
# 2026-12-18 §5.11, item 3; V14).
#
# The device row is `preview`: mcpp builds and links it, and the `dist-apple`
# plugin plans its bundle, signs it and names `devicectl-run`
# (`xim:apple-device-tools`) as its runner `app`. Nothing of that has run on a
# device. This script is the reading that promotes the row to `verified`
# (docs/21): it needs what no hosted runner has, so it is listed in
# coverage-exceptions.tsv.
#
# The capability probe in run_all.sh grants `ios-device` when `devicectl` lists a
# connected iOS device, the keychain holds a development identity and a
# provisioning profile is found, and exports them as E2E_IOS_DEVICE,
# E2E_IOS_IDENTITY and E2E_IOS_PROFILE. The bundle identifier is derived from the
# profile, which must cover it. The signing facts reach the plugin through its
# environment (MCPP_DIST_APPLE_IDENTITY, MCPP_DIST_APPLE_PROFILE), as a CI job
# would inject them; the project's files name none.
#
#   1. the program prints its marker on the device and mcpp run exits 0;
#   2. an argument crosses to the program, and a program that exits 7 makes
#      mcpp run exit non-zero -- the status is the program's, not the
#      launcher's;
#   3. `mcpp pack --pkg-format ipa` writes an archive whose Payload/ holds the
#      signed bundle, and the bundle's signature verifies.
set -e
if [[ -z "${E2E_IOS_DEVICE:-}" || -z "${E2E_IOS_IDENTITY:-}" || -z "${E2E_IOS_PROFILE:-}" ]]; then
    echo "SKIP: no connected iOS device, development identity and provisioning profile (run_all.sh's ios-device probe exports them)"
    exit 77
fi
TARGET=aarch64-ios

TMP=$(mktemp -d)
trap "rm -rf $TMP" EXIT
fail() { echo "FAIL: $1"; shift; for f in "$@"; do echo "--- $f ---"; cat "$f" 2>/dev/null; done; exit 1; }

# `<team>.<identifier>` or `<team>.<prefix>*`: a wildcard is completed with this
# test's own name.
app_id=$(security cms -D -i "$E2E_IOS_PROFILE" 2>/dev/null \
    | plutil -extract Entitlements.application-identifier raw -o - - 2>/dev/null) \
    || fail "the profile $E2E_IOS_PROFILE has no application-identifier"
bundle_id=${app_id#*.}
[[ "$bundle_id" == *'*' ]] && bundle_id="${bundle_id%\*}mcpp-e2e-ondevice"
bundle_id=${bundle_id#.}

plugins='version = "0.32.0"'
[[ -n "${E2E_MCPP_PLUGINS:-}" ]] && plugins="path = \"$E2E_MCPP_PLUGINS\""

mkdir -p "$TMP/p/src"
cat > "$TMP/p/mcpp.toml" <<TOML
[package]
name = "ondevice"
version = "0.1.0"

[build-dependencies.mcpp]
plugins = { $plugins, features = ["dist-apple"], host-module = true }

[build]
ios_deployment_target = "17.0"

[targets.ondevice]
kind = "bin"
main = "src/main.cpp"
TOML
cat > "$TMP/p/build.mcpp" <<CPP
import std;
import mcpp;
import mcpp.dist.apple;

int main() {
    mcpp::dist::apple::options opt;
    opt.target    = "ondevice";
    opt.app_name  = "OnDevice";
    opt.bundle_id = "$bundle_id";
    return mcpp::dist::apple::generate(opt) ? 0 : 1;
}
CPP
cat > "$TMP/p/src/main.cpp" <<'CPP'
#include <cstdio>
#include <cstdlib>
#include <string>
int main(int argc, char** argv) {
    if (argc > 1) return std::atoi(argv[1]);
    std::string s = "1-2-" + std::to_string(3);
    std::puts(s.c_str());
    return 0;
}
CPP

export MCPP_DIST_APPLE_IDENTITY="$E2E_IOS_IDENTITY"
export MCPP_DIST_APPLE_PROFILE="$E2E_IOS_PROFILE"
export DEVICECTL_RUN_DEVICE="$E2E_IOS_DEVICE"
cd "$TMP/p"

"$MCPP" run --target "$TARGET" --pkg-format app > run.log 2>&1 \
    || fail "mcpp run on the device failed" run.log
grep -qx '1-2-3' run.log || fail "the program's marker did not come back from the device" run.log
echo "1. the marker printed on device $E2E_IOS_DEVICE OK"

if "$MCPP" run --target "$TARGET" --pkg-format app -- 7 > run7.log 2>&1; then
    fail "a program exiting 7 on the device was reported as success" run7.log
fi
echo "2. the argument and the exit status crossed to and from the device OK"

"$MCPP" pack --target "$TARGET" --pkg-format ipa > pack.log 2>&1 || fail "mcpp pack --pkg-format ipa failed" pack.log
ipa=$(find target -name 'OnDevice.ipa' | head -1)
[[ -n "$ipa" ]] || fail "no OnDevice.ipa was written" pack.log
unzip -l "$ipa" | grep -q 'Payload/OnDevice.app/Info.plist' || fail "the archive holds no Payload/OnDevice.app" pack.log
app=$(find target -type d -name 'OnDevice.app' -not -path '*/Payload/*' | head -1)
codesign --verify --deep --strict "$app" > verify.log 2>&1 || fail "the bundle's signature does not verify" verify.log
echo "3. the .ipa holds the signed bundle OK"

echo "PASS: 1180_an_app_runs_on_an_attached_ios_device"
