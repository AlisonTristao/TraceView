---
name: review-standards
description: Check a TraceView change against the project's coding standards before committing (conventions, translations, undo, legacy file loading, comments, docs/CLAUDE.md maps, tests, style script). Use when asked to review, check or validate a change against the standards, or before committing a feature.
---

# Review a change against TraceView's standards

Review the diff (`git diff develop...HEAD` or the working tree), not the
whole codebase. Report every item that fails, with file:line and the fix;
say "ok" for a section with nothing to report. Do not rewrite code that
already meets the standard.

## Checklist

**Structure**
- Layers respected: UI code parses no bytes; protocol code knows no
  widgets; `lib/devices` has no protocol/serial/hidapi/Bluetooth;
  `lib/agent` stays protocol-only (`CLAUDE.md` "Layers").
- A MainWindow / DashboardGrid / AgentAppTools method sits in the
  `<class>_<area>.cpp` of its area (tables in the module `CLAUDE.md`).
- New files added to `lib/CMakeLists.txt` (and tests to
  `tests/CMakeLists.txt`).

**Conventions** (`CLAUDE.md` "Conventions")
- Names: `PascalCase` classes, `camelCase` functions, `m_` members,
  `k` constants.
- Every user-visible string in `tr()` inside a `Q_OBJECT` class (or
  `QCoreApplication::translate`), English source; none translated at
  static-init time; MCP tool text not translated.
- Catalogs refreshed and no `type="unfinished"` entries when UI text
  changed.
- Dashboard and device edits go through their `QUndoCommand`s.
- Colours from `ThemeManager`, never hex; fonts via `scaledFont()`; icons
  through `IconLibrary`. Dialogs through `DialogChrome` /
  `DialogPresenter`, never `exec()` or `QMessageBox`.
- A change to what the user sees: spacing and radii from
  `lib/theme/metrics.h`, and the checklist and pictures of the skill
  `ui-design`.
- Old `.tvproj` files still load: new config keys have defaults, legacy
  readers untouched.

**Feature completeness**
- A new user-facing action has an MCP tool (skill `new-mcp-tool`); a new
  widget type has its `widgetagenthelp.cpp` entry (skill `new-widget`);
  a changed config updates the tool/help text describing it.
- Protocol: sealed messages draw from the one shared endpoint sequence
  counter; relayed frames are never re-encoded; fields bound by
  (source, topic, field), never by position (`lib/protocol/CLAUDE.md`).

**Comments and docs**
- Comments say what and why; no task/plan ids, no "used to"/"previously"
  history. A new header starts with 1-4 lines on what the class is.
- The module `CLAUDE.md` updated when a file's responsibility changed;
  `docs/*.md` updated when behaviour they describe changed.
- `[Unreleased]` in `CHANGELOG.md` for user-visible changes.

**Tests and tools**
- Logic changes have a test; pure logic kept out of paint/UI code.
- Run, and report the result of: the build, `ctest` for the affected
  suites, `python scripts/check_style.py` (its findings in files the diff
  does not touch are pre-existing: mention, don't fix).

## Output

A short list grouped by the headings above: what fails, where, and the
fix. End with what was run and what still needs the user (hardware,
platforms not built here: MSVC is local-only, CI builds Linux, Windows
MinGW, macOS, iOS and Android).
