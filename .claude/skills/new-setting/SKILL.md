---
name: new-setting
description: Add an application preference to TraceView (a persisted option in Settings, AppSettings/QSettings) and expose it in the Settings page and to MCP. Use when asked for a new option, toggle, preference or configurable value that is app-wide rather than per project or per widget.
---

# New app setting

App-wide preferences live in `AppSettings`
(`lib/preferences/appsettings.h`). Per-project state goes in the `.tvproj`
instead (`lib/project/`), per-widget state in the widget's config.
Appearance options (theme, fonts, chart/control style) have their own
managers: use `lib/core/appearancecatalog.h` for those, not this recipe.

Model to copy: `notificationAutoDeleteSeconds` (grep it; it crosses every
layer below).

## Steps

1. **Key and getter** (`appsettings.cpp`): a `constexpr char k...Key[] =
   "section/name";` next to the others, and a const getter with its
   default (ints through `value(key, fallback, min, max)`, which clamps).
   Bounds as `static constexpr` in the header when the UI needs them.
2. **Setter**: clamp/validate, return early if unchanged, `store()`, then
   emit the group signal that fits: `generalPreferencesChanged`,
   `dashboardPreferencesChanged` (resubscribes), `terminalPreferencesChanged`,
   `connectionPreferencesChanged`, `agentPreferencesChanged`,
   `notificationPreferencesChanged`, or the repaint-only
   `chartStyleChanged` / `controlStyleChanged`. A new signal only if no
   group's listeners match.
3. **Header** (`appsettings.h`): getter in the getters block, setter in the
   setters block, a one-line comment with units and range.
4. **Consumers**: connect to the group signal and re-read the getter; never
   cache the value without that connection.
5. **Settings page** (`lib/core/settingspage.cpp`): the control on the
   right page (General, Appearance, Dashboard, Terminal, Connections,
   Diagnostics, Updates), initialised from the getter and refreshed on the
   group signal, wired to the setter. Label and help text in `tr()`.
6. **MCP**: an entry in the settings list of
   `lib/core/agentpreferencetools.cpp` (`boolSetting` / `intSetting`, or a
   custom `SettingSpec` for enums with string values), so `get_settings`
   and `update_settings` cover it. Help text is model-facing English.
7. **Translations**: refresh the 8 catalogs and translate the new entries
   (`CONTRIBUTING.md` "Translations").
8. **Changelog**: `[Unreleased]` in `CHANGELOG.md`.

## Rules

- Never read a setting at static-init time or before
  `LanguageManager::applyCurrentLanguage()` if it builds display text.
- Removing or renaming a key: keep reading the old key as a fallback so
  existing installs keep their value.

## Check

Build, `ctest -R "test_agent"`, `python scripts/check_style.py`. Then the
value must survive a restart, the Settings page must reflect a change
made through `update_settings`, and vice versa.
