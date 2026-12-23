#pragma once

#include <QUrl>

namespace traceview {

// `TraceView --self-update-from <url>`: runs the real check -> download ->
// install chain with no window and no questions, against `url` instead of
// GitHub's releases endpoint. It exists for the update tests in
// .github/workflows/update-test.yml (see scripts/run_self_update.py, which
// serves the package under test), so those exercise the shipped updater.
inline constexpr char kHeadlessUpdateArgument[] = "--self-update-from";

// Only http://127.0.0.1 and http://localhost: the argument must never become
// a way to make TraceView install something from another machine.
bool isAllowedHeadlessUpdateUrl(const QUrl& url);

// Returns the process exit code: 0 once the installer was handed the
// verified package (which then waits for this process to end), non-zero with
// the reason on stderr otherwise.
int runHeadlessUpdate(int argc, char** argv);

}  // namespace traceview
