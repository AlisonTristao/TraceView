#include "updater/updatechecker.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QUrl>

#include "core/updatelog.h"
#include "traceview/version.h"
#include "updater/updatedownloader.h"

namespace traceview {

namespace {
constexpr char kReleasesUrl[] = "https://api.github.com/repos/AlisonTristao/TraceView/releases";
constexpr char kChecksumsAssetName[] = "SHA256SUMS.txt";

// Matches CPACK_PACKAGE_FILE_NAME's per-platform suffix (see CMakeLists.txt):
// "...-windows-x64.exe" / "...-linux-x64.AppImage" / "...-android-arm64.apk" /
// "...-macos-arm64.dmg" (scripts/build_macos_dmg.sh).
// Android is checked before Linux because Q_OS_LINUX is defined there too. Empty on any other
// platform (iOS included: an iOS app may not download and install itself) -- there is no
// packaged build to match there, so the asset lookup below just never finds one.
#if defined(TRACEVIEW_FLATPAK_BUILD)
constexpr char kAssetSuffix[] = "";
#elif defined(Q_OS_ANDROID)
constexpr char kAssetSuffix[] = "-android-arm64.apk";
#elif defined(Q_OS_WIN)
constexpr char kAssetSuffix[] = ".exe";
#elif defined(Q_OS_MACOS)
constexpr char kAssetSuffix[] = "-macos-arm64.dmg";
#elif defined(Q_OS_LINUX)
constexpr char kAssetSuffix[] = "-linux-x64.AppImage";
#else
constexpr char kAssetSuffix[] = "";
#endif

bool isPlatformAsset(const QString& name) {
    return kAssetSuffix[0] != '\0' &&
           name.endsWith(QString::fromLatin1(kAssetSuffix), Qt::CaseInsensitive);
}

bool hasPlatformAsset(const QJsonObject& release) {
    const QJsonArray assets = release.value("assets").toArray();
    for (const QJsonValue& asset : assets) {
        if (isPlatformAsset(asset.toObject().value("name").toString())) {
            return true;
        }
    }
    return false;
}
}  // namespace

std::optional<CheckResult> parseReleasesResponse(const QByteArray& body,
                                                  const SemVer& localVersion,
                                                  QString* errorReason) {
    const auto fail = [errorReason](const QString& reason) -> std::optional<CheckResult> {
        if (errorReason) {
            *errorReason = reason;
        }
        return std::nullopt;
    };

    const QJsonArray releases = QJsonDocument::fromJson(body).array();
    if (releases.isEmpty()) {
        return fail(QObject::tr("No published releases found."));
    }

    // GitHub's order is by date, so a fix for an older line can come first.
    // A release with this platform's package wins over a higher one without
    // it (its package may have failed to build).
    QJsonObject latest;
    std::optional<SemVer> remote;
    bool installable = false;
    bool anyVersion = false;
    for (const QJsonValue& value : releases) {
        const QJsonObject release = value.toObject();
        const std::optional<SemVer> version = parseSemVer(release.value("tag_name").toString());
        if (!version || release.value("draft").toBool()) {
            continue;
        }
        anyVersion = true;
        if (!(localVersion < *version)) {
            continue;
        }
        const bool hasAsset = hasPlatformAsset(release);
        if (!remote || (hasAsset && !installable) ||
            (hasAsset == installable && *remote < *version)) {
            latest = release;
            remote = version;
            installable = hasAsset;
        }
    }
    if (!anyVersion) {
        return fail(QObject::tr("Couldn't parse the latest release's version."));
    }

    CheckResult result;
    result.hasUpdate = remote.has_value();
    if (!result.hasUpdate) {
        return result;
    }

    UpdateInfo& info = result.info;
    info.version = QString("%1.%2.%3").arg(remote->major).arg(remote->minor).arg(remote->patch);
    info.releaseNotes = latest.value("body").toString();
    info.releaseUrl = QUrl(latest.value("html_url").toString());
    info.prerelease = latest.value("prerelease").toBool();

    const QJsonArray assets = latest.value("assets").toArray();
    for (const QJsonValue& assetValue : assets) {
        const QJsonObject asset = assetValue.toObject();
        const QString name = asset.value("name").toString();
        const QUrl url(asset.value("browser_download_url").toString());
        if (isPlatformAsset(name)) {
            info.assetName = name;
            info.assetUrl = url;
            info.assetSize = asset.value("size").toVariant().toLongLong();
        } else if (name.compare(QString::fromLatin1(kChecksumsAssetName), Qt::CaseInsensitive) ==
                   0) {
            info.checksumsUrl = url;
        }
    }

    return result;
}

UpdateChecker::UpdateChecker(QObject* parent) : QObject(parent) {
    m_manager = new QNetworkAccessManager(this);
    m_releasesUrl = QUrl(QString::fromLatin1(kReleasesUrl));
}

void UpdateChecker::setReleasesUrl(const QUrl& url) {
    m_releasesUrl = url;
}

bool UpdateChecker::checkInFlight() const {
    return m_reply != nullptr;
}

void UpdateChecker::checkForUpdates() {
#if defined(TRACEVIEW_FLATPAK_BUILD)
    emit checkFailed(tr("Updates are managed by Flatpak. Use 'flatpak update'."));
    return;
#endif
    if (m_reply != nullptr) {
        return;
    }

    QNetworkRequest request{m_releasesUrl};
    // Without it a connection that goes silent leaves the check in flight, and
    // no other one starts until TraceView is closed.
    request.setTransferTimeout(m_transferTimeoutMs);
    // GitHub's REST API answers 403 to requests with no User-Agent at all,
    // regardless of rate limit -- anything identifying satisfies it.
    request.setRawHeader("User-Agent", "TraceView-UpdateChecker");
    request.setRawHeader("Accept", "application/vnd.github+json");

    m_reply = m_manager->get(request);
    connect(m_reply, &QNetworkReply::finished, this, [this]() {
        QNetworkReply* reply = m_reply;
        m_reply = nullptr;
        reply->deleteLater();

        if (reply->error() != QNetworkReply::NoError) {
            UpdateLog::write(QStringLiteral("check failed: %1").arg(replyErrorText(reply)));
            emit checkFailed(replyErrorText(reply));
            return;
        }

        const SemVer local{kVersionMajor, kVersionMinor, kVersionPatch};
        QString reason;
        const std::optional<CheckResult> result =
            parseReleasesResponse(reply->readAll(), local, &reason);
        if (!result) {
            UpdateLog::write(QStringLiteral("check failed: %1").arg(reason));
            emit checkFailed(reason);
            return;
        }

        if (result->hasUpdate) {
            UpdateLog::write(QStringLiteral("v%1 is available (%2)")
                                 .arg(result->info.version, result->info.assetName));
            emit updateAvailable(result->info);
        } else {
            emit upToDate();
        }
    });
}

}  // namespace traceview
