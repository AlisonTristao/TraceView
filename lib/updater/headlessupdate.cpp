#include "updater/headlessupdate.h"

#include <QCoreApplication>
#include <QTimer>
#include <cstdio>

#include "core/updatelog.h"
#include "traceview/version.h"
#include "updater/updatechecker.h"
#include "updater/updatedownloader.h"
#include "updater/updateinstaller.h"

namespace traceview {

namespace {
constexpr int kTimeoutMs = 5 * 60 * 1000;

void report(const QString& message) {
    std::fprintf(stderr, "self-update: %s\n", qPrintable(message));
    std::fflush(stderr);
}
}  // namespace

bool isAllowedHeadlessUpdateUrl(const QUrl& url) {
    return url.isValid() && url.scheme() == QLatin1String("http") &&
           (url.host() == QLatin1String("127.0.0.1") || url.host() == QLatin1String("localhost"));
}

int runHeadlessUpdate(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    // Same names as main.cpp, so update.log lands in the same folder.
    QCoreApplication::setApplicationName(QStringLiteral("TraceView"));
    QCoreApplication::setOrganizationName(QStringLiteral("AlisonTristao"));
    QCoreApplication::setApplicationVersion(QString::fromLatin1(kVersion));
    UpdateLog::write(QStringLiteral("update started with no window"));
    const QStringList arguments = app.arguments();
    const QUrl url(arguments.value(arguments.indexOf(QLatin1String(kHeadlessUpdateArgument)) + 1));
    if (!isAllowedHeadlessUpdateUrl(url)) {
        report(QStringLiteral("only an http://127.0.0.1 or http://localhost URL is accepted"));
        return 2;
    }

    UpdateChecker checker;
    checker.setReleasesUrl(url);
    UpdateDownloader downloader;
    const auto fail = [&app](const QString& reason) {
        report(reason);
        app.exit(1);
    };

    QObject::connect(&checker, &UpdateChecker::checkFailed, &app, fail);
    QObject::connect(&checker, &UpdateChecker::upToDate, &app,
                     [fail] { fail(QStringLiteral("no newer version offered")); });
    QObject::connect(&checker, &UpdateChecker::updateAvailable, &app,
                     [&downloader, fail](const UpdateInfo& info) {
                         // The same two requirements MainWindow has.
                         if (!info.assetUrl.isValid() || !info.checksumsUrl.isValid()) {
                             fail(QStringLiteral("release has no package or no SHA256SUMS.txt"));
                             return;
                         }
                         // The release response is only data: keep its links local too.
                         if (!isAllowedHeadlessUpdateUrl(info.assetUrl) ||
                             !isAllowedHeadlessUpdateUrl(info.checksumsUrl)) {
                             fail(QStringLiteral("release links must be local"));
                             return;
                         }
                         report(QStringLiteral("downloading %1").arg(info.assetName));
                         downloader.download(info.assetUrl, info.assetName, info.checksumsUrl);
                     });
    QObject::connect(&downloader, &UpdateDownloader::failed, &app, fail);
    QObject::connect(&downloader, &UpdateDownloader::finished, &app,
                     [&app, fail](const QString& filePath, const QString& sha256) {
                         QString reason;
                         if (!UpdateInstaller::install(filePath, sha256, &reason)) {
                             UpdateLog::write(QStringLiteral("install failed: %1").arg(reason));
                             fail(reason);
                             return;
                         }
                         report(QStringLiteral("installer started for %1").arg(filePath));
                         app.exit(0);
                     });
    QTimer::singleShot(kTimeoutMs, &app, [fail] { fail(QStringLiteral("timed out")); });
    QTimer::singleShot(0, &checker, &UpdateChecker::checkForUpdates);
    return app.exec();
}

}  // namespace traceview
