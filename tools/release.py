#!/usr/bin/env python3
"""One-command ReplayByte release: bump -> build -> package -> verify.

This is the only supported way to cut a release (see RELEASING.md and
AGENTS.md). It exists so a maintainer (or any AI agent) never has to remember
the steps, and so every release contains the autoupdate manifest
(`dist/latest.json`) with the correct hash for the exact setup bytes.

Usage:
    python tools/release.py                 # bump patch version, build, package, verify
    python tools/release.py 0.2.0           # release a specific version
    python tools/release.py 0.2.0 --notes "What changed"
    python tools/release.py --skip-build    # repackage + verify existing build/bin
    python tools/release.py --no-bump       # package current version as-is
    python tools/release.py --publish       # also create the GitHub release with gh

After a successful run, upload the files listed under "READY TO PUBLISH"
to the GitHub release (RELEASING.md has the step-by-step), or pass
--publish to let `gh` do that, if it is installed and logged in.
"""

from __future__ import annotations

import json
import os
import re
import shutil
import subprocess
import sys
from datetime import datetime, timezone
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
DIST = ROOT / "dist"
VERSION_HEADER = ROOT / "common" / "build_version.h"
sys.path.insert(0, str(ROOT))

from tools.package_release import read_version, sha256  # noqa: E402


def parse_version(text: str) -> tuple[int, int, int]:
    if not re.fullmatch(r"(?:0|[1-9][0-9]{0,4})(?:[.](?:0|[1-9][0-9]{0,4})){2}(?:-beta[.][1-9][0-9]{0,4})?", text):
        raise SystemExit("Expected X.Y.Z or X.Y.Z-beta.N")
    parts = tuple(map(int, text.partition("-")[0].split(".")))
    if max(parts) > 65535 or ("-" in text and int(text.split(".")[-1])>65535):
        raise SystemExit("Version components must fit in 16 bits")
    return parts


def next_version(current: str) -> str:
    major, minor, patch = parse_version(current)
    if "-beta." in current:
        prefix, counter = current.rsplit(".", 1)
        return f"{prefix}.{int(counter)+1}"
    return f"{major}.{minor}.{patch+1}"


def bump_header(version: str, build: int) -> None:
    text = VERSION_HEADER.read_text(encoding="ascii")
    timestamp = datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")
    numeric = ",".join(map(str, parse_version(version)))
    if not 1 <= build <= 65535:
        raise SystemExit("Build number outside Windows version range")
    if "#define RB_FILE_VERSION" not in text:
        text += "\n#define RB_FILE_VERSION 0,0,0,BUILD_NUMBER\n"
    replacements = (
        (r'#define RB_FILE_VERSION .*', f"#define RB_FILE_VERSION {numeric},BUILD_NUMBER"),
        (r'#define BUILD_NUMBER \d+', f"#define BUILD_NUMBER {build}"),
        (r'#define CAPTURE_VERSION "[^"]+"', f'#define CAPTURE_VERSION "{version}"'),
        (r'#define CAPTURE_VERSION_WIDE L"[^"]+"', f'#define CAPTURE_VERSION_WIDE L"{version}"'),
        (r'#define BUILD_TIMESTAMP "[^"]+"', f'#define BUILD_TIMESTAMP "{timestamp}"'),
    )
    for pattern, replacement in replacements:
        text, count = re.subn(pattern, replacement.replace("\\", "\\\\"), text, count=1)
        if count != 1:
            raise SystemExit(f"could not update {pattern} in {VERSION_HEADER}")
    VERSION_HEADER.write_text(text, encoding="ascii")
    print(f"version -> {version} (build {build})")


def run(command: list[str], env: dict[str, str] | None = None) -> None:
    print(f"\n$ {' '.join(command)}", flush=True)
    completed = subprocess.run(command, cwd=ROOT, env=env)
    if completed.returncode != 0:
        raise SystemExit(f"command failed ({completed.returncode}): {' '.join(command)}")


def verify(version: str, build: int) -> dict:
    setup = DIST / "ReplayByteSetup.exe"
    latest_path = DIST / "latest.json"
    if not setup.is_file() or not latest_path.is_file():
        raise SystemExit(f"release artifacts missing in {DIST}")
    latest = json.loads(latest_path.read_text(encoding="ascii"))
    if latest.get("version") != version or latest.get("build") != build:
        raise SystemExit(f"latest.json version/build mismatch: {latest.get('version')} ({latest.get('build')})")
    if latest.get("setupSha256", "").lower() != sha256(setup).lower():
        raise SystemExit("latest.json setupSha256 does not match ReplayByteSetup.exe - do not publish")
    if latest.get("setupSize") != setup.stat().st_size:
        raise SystemExit("latest.json setupSize does not match ReplayByteSetup.exe - do not publish")
    print("\n$ dist/ReplayByteSetup.exe --verify-payload", flush=True)
    completed = subprocess.run([str(setup), "--verify-payload"], cwd=ROOT, timeout=300)
    if completed.returncode != 0:
        raise SystemExit(f"setup payload verification failed ({completed.returncode})")
    print("verify: latest.json hash/size OK, setup payload OK")
    return latest


def print_ready(version: str, notes: str) -> None:
    zip_name = f"ReplayByte-{version}-win64-portable.zip"
    files = ["ReplayByteSetup.exe", "latest.json", zip_name, "SHA256SUMS.txt"]
    print("\n================ READY TO PUBLISH ================")
    print(f"Version : {version}")
    print(f"Tag     : v{version}")
    print("Upload these files from dist/ to the GitHub release:")
    for name in files:
        path = DIST / name
        size = f" ({path.stat().st_size} bytes)" if path.is_file() else "  <-- MISSING"
        print(f"  - {name}{size}")
    print("Steps: see RELEASING.md (tag v%s, title 'ReplayByte %s', use prerelease for beta, latest for stable)" % (version, version))
    if notes:
        print(f"Notes   : {notes}")


def publish(version: str, notes: str) -> None:
    gh = shutil.which("gh")
    if not gh:
        raise SystemExit(
            "gh (GitHub CLI) not found. Install it once (winget install GitHub.cli), "
            "run 'gh auth login', then re-run with --publish - or upload manually per RELEASING.md."
        )
    zip_name = f"ReplayByte-{version}-win64-portable.zip"
    assets = [str(DIST / name) for name in ("ReplayByteSetup.exe", "latest.json", zip_name, "SHA256SUMS.txt")]
    command = [
        gh, "release", "create", f"v{version}", *assets, "--repo", "byte-foss/ReplayByte",
        "--title", f"ReplayByte {version}",
        "--notes", notes or f"ReplayByte {version}",
        "--prerelease" if "-beta." in version else "--latest",
    ]
    run(command)
    print(f"published: https://github.com/byte-foss/ReplayByte/releases/tag/v{version}")


def main(argv: list[str] | None = None) -> int:
    import argparse

    parser = argparse.ArgumentParser(description="Bump, build, package and verify a ReplayByte release.")
    parser.add_argument("version", nargs="?", help="version to release, e.g. 0.1.3 (default: bump patch)")
    parser.add_argument("--notes", default="", help="release notes (stored in latest.json and the GitHub release)")
    parser.add_argument("--skip-build", action="store_true", help="reuse existing build/bin outputs")
    parser.add_argument("--no-bump", action="store_true", help="package the version currently in build_version.h")
    parser.add_argument("--publish", action="store_true", help="also create the GitHub release via gh")
    args = parser.parse_args(argv)
    if args.version and args.no_bump:
        parser.error("give either a version or --no-bump, not both")

    current_version, current_build = read_version()
    if args.no_bump:
        version, build = current_version, current_build
        print(f"keeping version {version} (build {build})")
    else:
        if args.version:
            parse_version(args.version)
            version = args.version
        else:
            version = next_version(current_version)
        build = current_build + 1
        bump_header(version, build)

    if not args.skip_build:
        run([sys.executable, str(ROOT / "build.py")])

    env = dict(os.environ)
    if args.notes:
        env["GF_RELEASE_NOTES"] = args.notes
    run([sys.executable, str(ROOT / "tools" / "package_release.py")], env=env)

    verify(version, build)
    # The header must still describe exactly what was packaged.
    if read_version() != (version, build):
        raise SystemExit("build_version.h changed during packaging - re-run the release")
    print_ready(version, args.notes)

    if args.publish:
        publish(version, args.notes)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
