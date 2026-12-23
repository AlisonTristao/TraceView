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

// Compares the newest release in GitHub's releases list with `localVersion`.
// nullopt (a failure, not "up to date") when there is none or its tag does
// not parse. Free function for tests.
std::optional<CheckResult> parseReleasesResponse(const QByteArray& body,
                                                  const SemVer& localVersion,
                                                  QString* errorReason = nullptr);

// Checks GitHub Releases for a newer build. Reads the first entry of the
// releases list rather than /releases/latest, which skips prereleases.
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

signals:
    // info.version is newer than traceview::kVersion.
    void updateAvailable(const UpdateInfo& info);
    // The latest published release is not newer than this build.
    void upToDate();
    void checkFailed(const QString& reason);

private:
    QNetworkAccessManager* m_manager;
    QNetworkReply* m_reply = nullptr;
    QUrl m_releasesUrl;
};

}  // namespace traceview
