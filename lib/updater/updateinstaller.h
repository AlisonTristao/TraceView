#pragma once

#include <QString>

namespace traceview {

// Starts a downloaded update. On success the caller quits and something else
// finishes the swap and relaunches TraceView, except on Android.
//
// Windows: a detached script waits for this process, then runs the
// installer in its /UPDATE mode, which relaunches TraceView (UAC still asks).
// Linux: the AppImage replaces APPIMAGE atomically and a detached waiter
// restarts it; refused outside an AppImage or on a read-only location.
// macOS: opens the .dmg in Finder.
// Android: opens the system installer; do not quit, Android stops the app.
class UpdateInstaller {
public:
    // False, with `reason`, if the update could not start. On true quit at
    // once (except on Android).
    static bool install(const QString& downloadedFilePath, QString* reason);
};

}  // namespace traceview
