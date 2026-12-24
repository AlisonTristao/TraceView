---
name: ui-design
description: TraceView's visual standard - spacing, corners, type, colour, contrast, states and motion - with a screen audit and before/after pictures. Use when creating or changing any screen, panel, dialog, card, button or stylesheet rule, or when asked to make the UI prettier, more consistent, better aligned or less crowded.
---

# UI design standard

Qt Widgets + QSS. The numbers live in `lib/theme/metrics.h`, the colours in
`ThemeManager`, the shared parts in `lib/theme/dialogchrome.h` and the rules
in `lib/theme/stylesheet.cpp`. Change a look there, not on one screen.

Dashboard controls and charts have their own style sheets
(`docs/CONTROL_STYLE.md`, `docs/CHART_STYLE.md`): sections 1 and 2 don't
apply inside a widget's painted area.

## 1. Spacing (`metrics.h`)

| Constant | px | Between |
|---|---|---|
| `kSpaceLine` | 2 | A title and its own detail line, nothing else |
| `kSpaceXs` | 4 | An icon and its text, buttons inside one group |
| `kSpaceS` | 8 | Buttons side by side, chips, rows of a dense list |
| `kSpaceM` | 12 | A label and its field, items inside a card, cards in a grid |
| `kSpaceL` | 16 | A card's edge and its content, one card and the next, a window's edge |
| `kSpaceXl` | 24 | Sections of a page |

- Outer space is never smaller than inner space: what belongs together is
  closer than what doesn't.
- Same kind of thing, same gap, on every screen.
- No row that shows nothing. If a bar is empty, hide it.

## 2. Corners

| Constant | px | For |
|---|---|---|
| `kRadiusControl` | 4 | Buttons, fields, check boxes, list rows, menus' items |
| `kRadiusCard` | 8 | Cards, tiles, icon tiles, dialogs |
| half the height | - | Pills only: badges, workspace chips, avatars, scrollbars |

In QSS write `@radiusControl@` / `@radiusCard@`. `scaleStyleSheetRadii()`
turns them square for the Square and Chamfered frames, so never hard-code a
radius in a painter without going through the frame style.

## 3. Type

- Sizes come from `scaledFont()` with the `DialogChrome::k*Scale` constants;
  at most 4 sizes on one screen.
- Weight: regular and DemiBold. Not bold.
- Sentence case. Counts use `tr("%n thing(s)", nullptr, n)`; the English
  plurals are in `translations/traceview_en.ts`.
- A text that can be long gets an eliding label with the full text as
  tooltip. Nothing is ever clipped.

## 4. Colour and borders

- Only palette tokens. `surface` on `background`, `surfaceAlt` for bars and
  hover, `accent` for the one main action and the current item.
- `border` for every resting outline. `borderStrong` is for emphasis, not for
  ordinary buttons or panels.
- Text in a status colour goes through `readableOn()` (`appearance.h`), which
  darkens or lightens it until it can be read.
- Colour is never the only sign: add a dot, an icon or a word.

| Contrast | Minimum |
|---|---|
| Normal text | 4.5:1 |
| Large text (18 pt, or 14 pt DemiBold and up) | 3:1 |
| Focus ring, icons that carry meaning | 3:1 |
| Disabled text | no minimum |

`tests/test_uidesign.cpp` checks these for every built-in palette.

## 5. States and size

- Every clickable thing answers to hover, press, keyboard focus and disabled.
  Hover changes the fill, press goes one step further, focus shows an accent
  outline. Nothing changes size.
- One `primary` button per page or card. `danger` only for what destroys.
- Click target at least 24 px on desktop, 48 px on Android.
- Animations 100-150 ms for small things, 300 ms at most, and none when
  Motion is Reduced.

## 6. Audit

Take pictures before and after, then compare them:

    ui_preview <folder> light
    ui_preview <folder> dark
    ui_preview <folder> light 900 600

(`tools/ui_preview`, built with `TRACEVIEW_BUILD_TOOLS`; it uses throwaway
settings and dials no device.) For each picture:

1. Is any text clipped, overlapped or wrapped in an ugly place?
2. Do left edges line up? Do columns end at the same place?
3. Are equal things equally spaced, by the table above?
4. Is there one clear main action?
5. Is there an empty bar, a stray box or a double border?
6. Does it hold in dark, at 900x600 and on the phone preview?

Report each problem as Critical (can't read or use it), Warning (breaks a
rule above) or Polish, with file:line. Fix the shared rule first.

## Sources

Our own words and choices, based on: Windows app design
([spacing](https://learn.microsoft.com/en-us/windows/apps/design/style/spacing),
[geometry](https://learn.microsoft.com/en-us/windows/apps/design/signature-experiences/geometry)),
[Fluent 2 layout](https://fluent2.microsoft.design/layout), WCAG 2.2
([text contrast](https://www.w3.org/WAI/WCAG22/Understanding/contrast-minimum.html),
[non-text contrast](https://www.w3.org/WAI/WCAG22/Understanding/non-text-contrast.html),
[target size](https://www.w3.org/WAI/WCAG22/Understanding/target-size-minimum.html))
and Qt's [qt-ui-design](https://doc.qt.io/agentictools/skills/qt-ui-design/)
skill (motion, audit grades).
