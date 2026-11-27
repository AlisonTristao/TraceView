---
name: new-mcp-tool
description: Add or change an MCP tool so AI assistants can drive a TraceView feature (the in-app MCP server, ToolRegistry). Use when asked for a new tool, to expose a feature to Claude/assistants, or when a new user-facing action needs its tool.
---

# New MCP tool

Rules of record: `CONTRIBUTING.md` "Exposing features to AI assistants".
This is the recipe. A user-facing action is not finished until it has a
tool (or an argument on an existing one) in the same change.

## Where it goes

The layer that owns the feature registers it; `lib/agent/` stays
protocol-only.

| Feature area | File |
|---|---|
| App state, signals | `lib/core/agentapptools.cpp` |
| Workspaces | `lib/core/agentapptools_workspaces.cpp` |
| Widgets (add/update/remove, types) | `lib/core/agentapptools_widgets.cpp` |
| Dashboard view (layout, selection, groups, edit mode, panels) | `lib/core/agentapptools_view.cpp` |
| Project, gallery | `lib/core/agentapptools_project.cpp` |
| Devices, links, commands, OTA | `lib/core/agentdevicetools.cpp` |
| Appearance, language, settings, diagnostics | `lib/core/agentpreferencetools.cpp` |
| A module's own feature | that module, registered from its own code |

Open the file and copy the nearest neighbour tool; read only that tool.

## Steps

1. **Name**: snake_case verb + noun (`get_selected_widget`), unique.
2. **Arguments**: declare them with `AgentSchema`; the registry rejects
   missing, unknown and mistyped ones before the handler runs.
3. **Description** (model-facing English, no `tr()`): what it does, what
   it returns, and which tool provides the ids it needs.
4. **Flags**: `readOnly` / `destructive` set truthfully.
5. **Handler**: call the same operation the menu or panel calls, so the UI
   refreshes the same way. Edits go through the existing `QUndoCommand`s,
   one `beginMacro()` per call (see `dropMacro()` in `agentapptools_p.h`
   for rolling back on failure).
6. **Safety**: anything that cannot be undone, or touches hardware
   (commands to a robot, OTA, connecting), asks first:
   `AgentAppTools::confirm()` / `allowHardware()`.
7. **Result**: what the model needs to check its work and go on (the
   created object with its id, errors, metrics). A fixable failure is
   `AgentToolResult::error("...")` with a message the model can act on.
   Long work keeps the `AgentToolReply` and calls it once, never blocking
   the GUI thread.
8. **Docs**: add the tool to its row in the table in `docs/MCP.md`
   "Tools".
9. **Test**: the logic worth testing lives in the feature's own code
   (keep the handler thin); cover it there. `tests/test_agent.cpp` covers
   the registry and schema.
10. A changed config or behaviour also updates the tool descriptions and
    `widgetagenthelp.cpp` text that describe it.

## Check

Build, `ctest -R "test_agent"` plus the feature's tests,
`python scripts/check_style.py`. If TraceView is running with the MCP
server on, call the tool once and confirm the UI reflects it and that
`undo` reverts it.
