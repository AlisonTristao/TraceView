#pragma once

#include <QByteArray>
#include <QObject>
#include <QString>
#include <QUrl>

#include <optional>

#include "updater/semver.h"
#include "updater/updateinfo.h"

class QNetworkAccessManager;
class QNetworkReply;

namespace traceview {

// The result of comparing one GitHub /releases LIST response against a local
// version: either nothing newer was found (hasUpdate false, info unset) or
// info describes the update.
struct CheckResult {
    bool hasUpdate = false;
    UpdateInfo info;
};

// Finds the highest version above `localVersion` in GitHub's releases list
// that has a package for this platform, or the highest one at all when none
// has. nullopt (a failure, not "up to date") when no release has a tag that
// parses. Free function for tests.
std::optional<CheckResult> parseReleasesResponse(const QByteArray& body,
                                                  const SemVer& localVersion,
                                                  QString* errorReason = nullptr);

// Checks GitHub Releases for a newer build. Reads the releases list
// rather than /releases/latest, which skips prereleases.
class UpdateChecker : public QObject {
    Q_OBJECT

public:
    explicit UpdateChecker(QObject* parent = nullptr);

    // Async; always ends in exactly one of the signals below, errors
    // included. A check in flight is not restarted.
    void checkForUpdates();

    bool checkInFlight() const;

    // Replaces GitHub's releases endpoint; only the update tests do (see
    // updater/headlessupdate.h).
    void setReleasesUrl(const QUrl& url);

    // Gives up after this long with nothing received (default 30 s); a slow
    // transfer that keeps moving is not cut. For tests.
    void setTransferTimeout(int ms) { m_transferTimeoutMs = ms; }

signals:
    // info.version is newer than traceview::kVersion.
    void updateAvailable(const UpdateInfo& info);
    // No published release is newer than this build.
    void upToDate();
    void checkFailed(const QString& reason);

private:
    QNetworkAccessManager* m_manager;
    QNetworkReply* m_reply = nullptr;
    QUrl m_releasesUrl;
    int m_transferTimeoutMs = 30000;
};

}  // namespace traceview
