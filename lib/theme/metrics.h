#pragma once

namespace traceview {

// The one scale every screen spaces and rounds itself with; when to use
// which is in .claude/skills/ui-design/SKILL.md. The stylesheet gets the
// radii as @radiusControl@ and @radiusCard@.
inline constexpr int kSpaceLine = 2;  // a title and its own detail line
inline constexpr int kSpaceXs = 4;    // an icon and its text, a tight group
inline constexpr int kSpaceS = 8;     // buttons side by side
inline constexpr int kSpaceM = 12;    // a label and its field, items in a card
inline constexpr int kSpaceL = 16;    // a card's padding, card to card
inline constexpr int kSpaceXl = 24;   // sections of a page

inline constexpr int kRadiusControl = 4;
inline constexpr int kRadiusCard = 8;

}  // namespace traceview
