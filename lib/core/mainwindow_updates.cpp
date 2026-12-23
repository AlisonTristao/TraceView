// MainWindow, app update check, download and install.
// One of the mainwindow*.cpp files, split by area; see lib/core/CLAUDE.md.

#include "mainwindow.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDesktopServices>
#include <QProcess>
#include <algorithm>

#if defined(Q_OS_WIN)
#include <QtCore/qt_windows.h>
#endif

#include "agent/agentbridgeserver.h"
#include "agentapptools.h"
#ifdef TRACEVIEW_ENABLE_BLE
#include "blediscoveryservice.h"
#include "bletransport.h"
#endif
#include "diagnostics/notificationlog.h"
#include "ota/otadevicepanel.h"
#include "preferences/appsettings.h"
#include "settingspage.h"
#include "theme/dialogpresenter.h"
#include "traceview/version.h"
#include "updateavailabledialog.h"
#include "updater/updatechecker.h"
#include "updater/updatedownloader.h"
#include "updater/updateinstaller.h"
#include "crash/crashhandler.h"
#include "crash/crashreportdialog.h"
#include "crash/sessionmarker.h"
#include "updatefaileddialog.h"
#include "updatelog.h"
#ifdef TRACEVIEW_ENABLE_USB_HID
#include "usbhidmanager.h"
#endif
#if defined(TRACEVIEW_ENABLE_SERIAL) && defined(Q_OS_ANDROID)
#include "androidusbserialtransport.h"
#elif defined(TRACEVIEW_ENABLE_SERIAL)
#include "serialmanager.h"
#endif

#include "mainwindow_p.h"

namespace traceview {

using namespace mainwindow_detail;

void MainWindow::maybeCheckForUpdatesOnStartup() {
    AppSettings& settings = AppSettings::instance();
    if (!settings.updateAutoCheckEnabled()) {
        return;
    }
    checkForUpdates(/*manual=*/false);
}

void MainWindow::checkForUpdates(bool manual) {
    if (m_updateChecker->checkInFlight()) {
        return;
    }
    m_updateCheckWasManual = manual;
    m_updateChecker->checkForUpdates();
}

namespace {

// Whether startUpdateDownload() could fetch and install `info` without
// having to send the user to the release page instead -- the same checks it
// makes, minus the dialogs, so onUpdateAvailable() knows whether a silent
// background download is worth starting.
bool updateIsAutoInstallable(const UpdateInfo& info) {
#if defined(TRACEVIEW_FLATPAK_BUILD)
    return false;
#endif
    // Q_OS_LINUX is defined on Android too, which has no AppImage.
#if defined(Q_OS_LINUX) && !defined(Q_OS_ANDROID)
    if (qEnvironmentVariableIsEmpty("APPIMAGE")) {
        return false;
    }
#endif
    return info.assetUrl.isValid() && info.checksumsUrl.isValid();
}

}  // namespace

void MainWindow::onUpdateAvailable(const UpdateInfo& info) {
    AppSettings& settings = AppSettings::instance();
    settings.setUpdateLastCheckEpochMs(QDateTime::currentMSecsSinceEpoch());
    if (m_settingsPage) {
        m_settingsPage->setUpdateStatusText(tr("Update available: v%1").arg(info.version));
    }
    if (m_updateDownloadInFlight) {
        // A download (background or user-started) already ends in the
        // dialog or the installer -- a second check mustn't start another.
        return;
    }

    // Download first, ask after: on a phone the download is the slow part,
    // and asking up front left the user waiting on it after "Update Now".
    // The dialog shows up once the file is here and verified, so "Install
    // Now" installs at once. Anything that can't install by itself still
    // gets the old ask-first dialog straight away.
    if (updateIsAutoInstallable(info)) {
        m_pendingUpdate = info;
        m_updateDownloadInBackground = true;
        m_updateDownloadInFlight = true;
        if (m_updateCheckWasManual) {
            postStatus(tr("Downloading TraceView %1...").arg(info.version), 4000);
        }
        m_updateDownloader->download(info.assetUrl, info.assetName, info.checksumsUrl);
        return;
    }
    showUpdateAvailableDialog(info, QString());
}

void MainWindow::showUpdateAvailableDialog(const UpdateInfo& info, const QString& downloadedFile) {
    const bool downloaded = !downloadedFile.isEmpty();
    UpdateAvailableDialog dialog(info, downloaded, this);
    connect(&dialog, &UpdateAvailableDialog::updateRequested, this,
            [this, info, downloadedFile, downloaded] {
                if (downloaded) {
                    // A check made while this was open may have replaced it.
                    m_pendingUpdate = info;
                    installDownloadedUpdate(downloadedFile);
                } else {
                    startUpdateDownload(info);
                }
            });
    DialogPresenter::exec(dialog, DialogPresenter::Style::Card);
}

void MainWindow::onUpdateUpToDate() {
    AppSettings::instance().setUpdateLastCheckEpochMs(QDateTime::currentMSecsSinceEpoch());
    if (m_settingsPage) {
        m_settingsPage->setUpdateStatusText(tr("Up to date (v%1)").arg(kVersion));
    }
    if (m_updateCheckWasManual) {
        postStatus(tr("TraceView is up to date."), 4000, StatusSeverity::Info);
    }
}

void MainWindow::onUpdateCheckFailed(const QString& reason) {
    // Keep the displayed last-check time tied to the last successful check.
    if (m_updateCheckWasManual) {
        postStatus(tr("Update check failed: %1").arg(reason), 5000, StatusSeverity::Warning);
    }
}

void MainWindow::startUpdateDownload(const UpdateInfo& info) {
    // Q_OS_LINUX is defined on Android too, which has no AppImage.
#if defined(Q_OS_LINUX) && !defined(Q_OS_ANDROID)
    if (qEnvironmentVariableIsEmpty("APPIMAGE")) {
        DialogPresenter::information(this, tr("Update"),
                                     tr("Automatic installation requires running an AppImage. "
                                        "Download the AppImage from the release page."));
        QDesktopServices::openUrl(info.releaseUrl);
        return;
    }
#endif
    if (!info.assetUrl.isValid()) {
        DialogPresenter::information(
            this, tr("Update"),
            tr("This release has no download for this platform. Opening the release "
               "page instead."));
        QDesktopServices::openUrl(info.releaseUrl);
        return;
    }
    if (!info.checksumsUrl.isValid()) {
        DialogPresenter::warning(
            this, tr("Update"),
            tr("This release has no SHA256SUMS.txt to verify the download against, so "
               "it can't be installed automatically. Opening the release page instead."));
        QDesktopServices::openUrl(info.releaseUrl);
        return;
    }
    postStatus(tr("Downloading TraceView %1...").arg(info.version), 4000);
    m_pendingUpdate = info;
    m_updateDownloadInBackground = false;
    m_updateDownloadInFlight = true;
    m_updateDownloader->download(info.assetUrl, info.assetName, info.checksumsUrl);
}

void MainWindow::onUpdateDownloadFinished(const QString& filePath, const QString& sha256) {
    m_pendingUpdate.sha256 = sha256;
    m_updateDownloadInFlight = false;
    if (m_updateDownloadInBackground) {
        m_updateDownloadInBackground = false;
        showUpdateAvailableDialog(m_pendingUpdate, filePath);
        return;
    }
    installDownloadedUpdate(filePath);
}

void MainWindow::installDownloadedUpdate(const QString& filePath) {
    // Updating ends TraceView, and a firmware install with it.
    if (installRunning() && !confirmStopInstall(this)) {
        UpdateLog::write(QStringLiteral("cancelled: a firmware install is running"));
        return;
    }
#if !defined(Q_OS_ANDROID)
    // Asked before install(): afterwards the installer is already waiting for
    // TraceView to end, and a cancelled quit would leave it armed.
    if (!confirmDiscardChanges(tr("Update"))) {
        UpdateLog::write(QStringLiteral("cancelled at the unsaved changes question"));
        return;
    }
#endif
    QString reason;
    UpdateLog::write(QStringLiteral("installing %1").arg(filePath));
    if (UpdateInstaller::install(filePath, m_pendingUpdate.sha256, &reason)) {
        // Read back by the next launch: "Updated from vX to vY" in the splash,
        // or UpdateFailedDialog if it is still this version.
        SessionMarker::instance().markUpdating(QString::fromLatin1(kVersion),
                                               m_pendingUpdate.version);
#if defined(Q_OS_ANDROID)
        // The system installer is now on screen; Android stops TraceView
        // itself once the user confirms, so nothing to quit here.
        postStatus(tr("Confirm the installation in the Android installer."), 5000,
                   StatusSeverity::Info);
#else
        // quit() is a clean exit, so the session marker is removed and the
        // update is never mistaken for a crash.
        m_quittingToUpdate = true;
        QCoreApplication::quit();
#endif
        return;
    }
    UpdateLog::write(QStringLiteral("install failed: %1").arg(reason));
    showUpdateFailedDialog(reason, m_pendingUpdate.version);
}

void MainWindow::showUpdateFailedDialog(const QString& reason, const QString& version) {
    UpdateFailedDialog dialog(reason, this);
    connect(&dialog, &UpdateFailedDialog::reportRequested, this, [this, reason] {
        CrashReportDialog report(
            CrashReport::fromFailedUpdate(SessionMarker::instance().currentSession(), reason),
            this);
        DialogPresenter::exec(report, DialogPresenter::Style::Page);
    });
    connect(&dialog, &UpdateFailedDialog::manualDownloadRequested, this, [version] {
        const QString releases =
            QStringLiteral("https://github.com/AlisonTristao/TraceView/releases");
        QDesktopServices::openUrl(
            QUrl(version.isEmpty() ? releases : releases + QStringLiteral("/tag/v") + version));
    });
    DialogPresenter::exec(dialog, DialogPresenter::Style::Card);
}

void MainWindow::reportFailedUpdate() {
    const QString version = SessionMarker::instance().failedUpdateVersion();
    if (version.isEmpty()) {
        return;
    }
    UpdateLog::write(QStringLiteral("still on this version: the update to v%1 was not completed")
                         .arg(version));
    showUpdateFailedDialog(tr("The update to v%1 was not completed. TraceView is still on v%2.")
                               .arg(version, QString::fromLatin1(kVersion)),
                           version);
}

void MainWindow::restartApplication() {
#if defined(Q_OS_ANDROID) || defined(Q_OS_IOS)
    // Neither Android nor iOS lets an app relaunch itself: startDetached() on
    // the app's own .so silently does nothing, so a desktop-style restart
    // just closed TraceView for good. Instead the user closes it and opens
    // it again -- or keeps working and gets the change on the next launch,
    // since everything that needs a restart is already persisted.
    if (DialogPresenter::confirm(
            this, tr("Close TraceView"),
            tr("TraceView needs to be closed and opened again to apply these changes. "
               "After closing, open it again from your apps.\n\n"
               "Choose Later to keep working -- the changes will apply the next time "
               "you open TraceView."),
            tr("Close App"), tr("Later"))) {
        QCoreApplication::quit();
    }
#else
    QProcess::startDetached(QCoreApplication::applicationFilePath(),
                            QCoreApplication::arguments().mid(1));
    QCoreApplication::quit();
#endif
}

void MainWindow::onUpdateDownloadFailed(const QString& reason) {
    m_updateDownloadInFlight = false;
    if (m_updateDownloadInBackground) {
        // Nobody asked for this download yet, so no error popup: fall back
        // to the ask-first dialog, whose "Update Now" retries in the
        // foreground and reports a failure that time.
        m_updateDownloadInBackground = false;
        qWarning() << "Background update download failed:" << reason;
        showUpdateAvailableDialog(m_pendingUpdate, QString());
        return;
    }
    showUpdateFailedDialog(reason, m_pendingUpdate.version);
}

}  // namespace traceview
