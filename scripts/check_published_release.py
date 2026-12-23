#!/usr/bin/env python3
"""Check what users' updaters see after a release was published.

    python scripts/check_published_release.py --tag v1.2.3 --flatpak-ref <commit>

1. The newest entry of the GitHub releases list is this tag and has every
   package the updater looks for, all listed in SHA256SUMS.txt.
2. The public Flatpak repository (GitHub Pages) serves this build. A push to
   gh-pages is not enough: Pages may be disabled or its deployment may fail.
"""

import argparse
import json
import os
import sys
import time
import urllib.error
import urllib.request

REPOSITORY = "AlisonTristao/TraceView"
SITE = "https://alisontristao.github.io/TraceView"
REF = "flatpak/refs/heads/app/io.github.alisontristao.TraceView/x86_64/stable"
# Same suffixes as lib/updater/updatechecker.cpp, plus the Flatpak bundle.
SUFFIXES = ("-windows-x64.exe", "-linux-x64.AppImage", "-linux-x64.flatpak",
            "-android-arm64.apk", "-macos-arm64.dmg")


def fetch(url: str, token: str | None = None) -> bytes:
    headers = {"User-Agent": "TraceView-release-check", "Cache-Control": "no-cache"}
    if token:
        headers["Authorization"] = f"Bearer {token}"
    with urllib.request.urlopen(urllib.request.Request(url, headers=headers), timeout=30) as reply:
        return reply.read()


def check_release(tag: str) -> list[str]:
    releases = json.loads(fetch(f"https://api.github.com/repos/{REPOSITORY}/releases",
                                os.environ.get("GH_TOKEN")))
    if not releases or releases[0]["tag_name"] != tag:
        found = releases[0]["tag_name"] if releases else "nothing"
        return [f"the updater is offered {found}, not {tag}"]
    assets = {asset["name"]: asset["browser_download_url"] for asset in releases[0]["assets"]}
    if "SHA256SUMS.txt" not in assets:
        return ["SHA256SUMS.txt is missing"]
    listed = {line.split()[-1] for line in fetch(assets["SHA256SUMS.txt"]).decode().splitlines()
              if line.strip()}
    problems = []
    for suffix in SUFFIXES:
        name = f"TraceView-{tag.removeprefix('v')}{suffix}"
        if name not in assets:
            problems.append(f"{name} is missing from the release")
        elif name not in listed:
            problems.append(f"{name} is missing from SHA256SUMS.txt")
    return problems


def check_flatpak(commit: str, timeout: int) -> list[str]:
    deadline = time.monotonic() + timeout
    while True:
        try:
            served = fetch(f"{SITE}/{REF}?t={int(time.time())}").decode().strip()
            if served == commit:
                fetch(f"{SITE}/flatpak/summary")
                fetch(f"{SITE}/TraceView.flatpakref")
                return []
            state = f"still serves {served[:12]}, expected {commit[:12]}"
        except (urllib.error.URLError, TimeoutError) as error:
            state = str(error)
        if time.monotonic() >= deadline:
            return [f"Flatpak repository {SITE}/flatpak/: {state}. Check that GitHub Pages is "
                    "enabled (Settings > Pages, branch gh-pages, folder /)."]
        print(f"Waiting for GitHub Pages: {state}", flush=True)
        time.sleep(15)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--tag", required=True)
    parser.add_argument("--flatpak-ref", required=True)
    parser.add_argument("--timeout", type=int, default=600, help="seconds to wait for Pages")
    args = parser.parse_args()
    problems = check_release(args.tag) + check_flatpak(args.flatpak_ref.strip(), args.timeout)
    for problem in problems:
        print(f"::error::{problem}")
    if not problems:
        print(f"{args.tag} is reachable by every updater")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
