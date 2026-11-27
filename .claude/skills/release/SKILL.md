---
name: release
description: Cut, tag and publish a TraceView release or hotfix (version bump, CHANGELOG, checks, merge to main, tag, push). Use when asked to release, publish, tag, ship a version, or make a hotfix.
---

# Release

Rules of record: `CONTRIBUTING.md` "Versioning and releases" (flow),
"Validation before a pull request" and "Translations". This is the
checklist plus the traps that already broke releases. Never push or tag
without the user asking for it in this conversation.

## Version

SemVer from `CMakeLists.txt` `project(... VERSION x.y.z)`: MAJOR breaks the
protocol contract or project format, MINOR adds features, PATCH fixes. The
tag must be exactly `vx.y.z` (the updater compares it with the build).

## Steps

1. `git switch -c release/x.y.z develop` (hotfix: `hotfix/x.y.z` from
   `main`).
2. Bump `CMakeLists.txt` VERSION. In `CHANGELOG.md`, turn `[Unreleased]`
   into `[x.y.z] - YYYY-MM-DD` and open a new empty `[Unreleased]`.
3. Gate, fix anything it flags:
   - build and `ctest` (Windows needs Qt's `bin` on `PATH`,
     `QT_PLUGIN_PATH` and `QT_QPA_PLATFORM=offscreen`, see `CLAUDE.md`);
   - `python scripts/check_style.py`;
   - `python scripts/smoke_test.py --preset windows-mingw`;
   - translations: `lupdate` from Qt's own install, then
     `grep -c 'type="unfinished"' translations/*.ts` is 0 for all 8;
   - the user also builds MSVC (`build-msvc`, Qt's CMake 3.30, not the
     PATH one): CI has no MSVC job, so build it when C++ changed.
4. Traps to check before tagging:
   - **Runner images**: compare every `runs-on:` in
     `.github/workflows/*.yml` with GitHub's current runner-images list
     (macos-14 was retired and killed a release). Keep build.yml's
     aqtinstall `--modules` in step with release.yml's.
   - **AppImage on Qt 6.2**: `release.yml` `linux-package` builds with
     Ubuntu 22.04's Qt 6.2.4; everything else uses 6.9.2. If headers or
     newer Qt APIs changed, build in Docker `ubuntu:22.04` first.
     `Q_DECLARE_OPERATORS_FOR_FLAGS` must stay at global scope.
   - **macOS/iOS CI jobs** have failed since 4.12.0 without blocking
     releases; check which jobs failed before blaming the change.
5. Commit (`chore(release): x.y.z`), merge into `main` with `--no-ff`, tag
   the merge: `git tag -a vx.y.z -m "TraceView x.y.z"`.
6. Push, only when asked: `origin` is SSH and fails here; push by HTTPS,
   then fix the remote ref:
   `git push https://github.com/AlisonTristao/TraceView.git main vx.y.z`
   then `git update-ref refs/remotes/origin/main <sha>`. The tag push starts
   `release.yml` (packages, `SHA256SUMS.txt`, notes; it deletes older
   releases of the same MAJOR.MINOR and marks every release prerelease).
7. Merge `release/x.y.z` back into `develop`, push `develop` the same way,
   delete the release branch.
8. After publication: the user downloads and launches the packages on
   clean systems; hardware checks stay with the user.
