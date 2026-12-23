#pragma once

#include <QString>

namespace traceview {

// Which device scripts may run on this machine, by content. A script can
// command a robot, so one that only arrived inside a project file stays off
// until the user accepts it; what is written here (the editor, an AI tool)
// is accepted as it is written. Only DiagramScriptRuntime::setScript() asks.
namespace ScriptTrust {

// Oldest forgotten first.
inline constexpr int kMaxRemembered = 500;

// An empty script is always accepted: it does nothing.
bool isAccepted(const QString& source);
// Remembered across launches.
void accept(const QString& source);
// Until the app closes.
void acceptForSession(const QString& source);

}  // namespace ScriptTrust

}  // namespace traceview
