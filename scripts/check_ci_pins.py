#!/usr/bin/env python3
"""Checks that what CI downloads and runs is pinned, and that only the jobs
that publish can write to the repository.

Usage: python scripts/check_ci_pins.py [repository root]
"""

import pathlib
import re
import sys

# Runs its tests whenever it is pushed, so its pins are changed on their own.
NOT_PINNED_YET = {"update-test.yml"}
# (workflow, job) that may have "contents: write".
WRITERS = {("release.yml", "publish")}


def check(root):
    problems = []
    for path in sorted((root / ".github" / "workflows").glob("*.yml")):
        lines = path.read_text(encoding="utf-8").splitlines()
        in_jobs = False
        job = None
        for number, line in enumerate(lines, 1):
            where = f"{path.name}:{number}"
            if re.match(r"jobs:", line):
                in_jobs = True
            if in_jobs and (match := re.match(r"  ([\w-]+):\s*$", line)):
                job = match[1]
            if re.match(r"\s*contents:\s*write", line) and (path.name, job) not in WRITERS:
                problems.append(f"{where}: write access outside the publishing jobs")
            if path.name in NOT_PINNED_YET:
                continue
            if match := re.match(r"\s*(?:- )?uses:\s*(\S+)", line):
                action = match[1]
                if not action.startswith("./") and not re.search(r"@[0-9a-f]{40}$", action):
                    problems.append(f"{where}: {action} is not pinned to a commit")
                if action.startswith("actions/checkout@") and not any(
                    "persist-credentials: false" in following
                    for following in lines[number : number + 5]
                ):
                    problems.append(f"{where}: checkout keeps the token in .git/config")
            image = re.match(r"\s*image:\s*(\S+)", line)
            if image and "${{" not in line and "@sha256:" not in image[1]:
                problems.append(f"{where}: {image[1]} is not pinned to a digest")
        if not any(re.match(r"permissions:", line) for line in lines):
            problems.append(f"{path.name}: no default permissions")

    cmake = (root / "CMakeLists.txt").read_text(encoding="utf-8")
    for tag in re.findall(r"^\s*GIT_TAG\s+(\S+)", cmake, re.MULTILINE):
        if not re.fullmatch(r"[0-9a-f]{40}", tag):
            problems.append(f"CMakeLists.txt: GIT_TAG {tag} is not a commit")
    return problems


if __name__ == "__main__":
    found = check(pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else ".").resolve())
    print("\n".join(found) if found else "check_ci_pins: ok")
    sys.exit(bool(found))
