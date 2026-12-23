#include "updater/updateinstaller.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QObject>
#include <QProcess>

#include "core/updatelog.h"
#include "updater/updatedownloader.h"

#if defined(Q_OS_ANDROID)
#include <QJniEnvironment>
#include <QJniObject>
#elif defined(Q_OS_LINUX)
#include <QCryptographicHash>
#include <QSaveFile>
#include <QProcessEnvironment>
#endif

namespace traceview {

#if !defined(TRACEVIEW_FLATPAK_BUILD)
namespace {
bool matchesSha256(const QString& actual, const QString& expected) {
    return !expected.isEmpty() && actual.compare(expected, Qt::CaseInsensitive) == 0;
}

QString changedFileReason() {
    return QObject::tr(
        "The downloaded update changed after it was checked, so it was not installed. "
        "Check for updates again.");
}
}  // namespace
#endif

#if defined(TRACEVIEW_FLATPAK_BUILD)

bool UpdateInstaller::install(const QString&, const QString&, QString* reason) {
    if (reason) {
        *reason = QObject::tr("Updates are managed by Flatpak. Use 'flatpak update'.");
    }
    return false;
}

#elif defined(Q_OS_ANDROID)

// Hands the APK to the system installer via ACTION_VIEW on a content:// URI
// from Qt's qtprovider FileProvider (why UpdateDownloader saves under files/).
// The installer asks for "install unknown apps" and stops this process.
bool UpdateInstaller::install(const QString& downloadedFilePath, const QString& sha256,
                              QString* reason) {
    const auto fail = [reason](const QString& message) {
        if (reason) *reason = message;
        return false;
    };
    if (!QFileInfo::exists(downloadedFilePath)) {
        return fail(QObject::tr("Downloaded installer not found: %1").arg(downloadedFilePath));
    }
    if (!matchesSha256(fileSha256(downloadedFilePath), sha256)) {
        return fail(changedFileReason());
    }

    const QJniObject context = QNativeInterface::QAndroidApplication::context();
    if (!context.isValid()) {
        return fail(QObject::tr("Couldn't start the Android package installer."));
    }
    QJniEnvironment env;

    const QString packageName =
        context.callObjectMethod("getPackageName", "()Ljava/lang/String;").toString();
    const QJniObject authority = QJniObject::fromString(packageName + QStringLiteral(".qtprovider"));
    const QJniObject path = QJniObject::fromString(downloadedFilePath);
    const QJniObject file("java/io/File", "(Ljava/lang/String;)V", path.object<jstring>());
    const QJniObject uri = QJniObject::callStaticObjectMethod(
        "androidx/core/content/FileProvider", "getUriForFile",
        "(Landroid/content/Context;Ljava/lang/String;Ljava/io/File;)Landroid/net/Uri;",
        context.object(), authority.object<jstring>(), file.object());
    if (env.checkAndClearExceptions() || !uri.isValid()) {
        return fail(QObject::tr("Couldn't share the downloaded APK with the package installer."));
    }

    const QJniObject action = QJniObject::fromString(QStringLiteral("android.intent.action.VIEW"));
    const QJniObject mimeType =
        QJniObject::fromString(QStringLiteral("application/vnd.android.package-archive"));
    QJniObject intent("android/content/Intent", "(Ljava/lang/String;)V", action.object<jstring>());
    intent.callObjectMethod("setDataAndType",
                            "(Landroid/net/Uri;Ljava/lang/String;)Landroid/content/Intent;",
                            uri.object(), mimeType.object<jstring>());
    constexpr jint kFlagGrantReadUriPermission = 0x00000001;
    constexpr jint kFlagActivityNewTask = 0x10000000;
    intent.callObjectMethod("addFlags", "(I)Landroid/content/Intent;",
                            kFlagGrantReadUriPermission | kFlagActivityNewTask);
    context.callMethod<void>("startActivity", "(Landroid/content/Intent;)V", intent.object());
    if (env.checkAndClearExceptions()) {
        return fail(QObject::tr("Couldn't start the Android package installer."));
    }
    return true;
}

#elif defined(Q_OS_WIN)

namespace {

// A single-quoted PowerShell string: only the quote itself needs escaping.
QString powerShellQuoted(QString text) {
    text.replace(QLatin1Char('\''), QLatin1String("''"));
    return QLatin1Char('\'') + text + QLatin1Char('\'');
}

// Waits for `pid` to exit, then starts the installer with /UPDATE: our NSIS
// template's update mode (packaging/nsis/NSIS.template.in) shows only the
// progress page, uninstalls the old version, reinstalls in place and
// relaunches TraceView itself. The UAC prompt stays (admin install): when it
// is refused, or the installer can't start at all, the version still
// installed is opened again and says the update was not completed. Both ends
// are written to update.log.
QString buildApplyScript(qint64 pid, const QString& installerPath) {
    return QStringLiteral(R"ps(function Write-UpdateLog($message) {
    # Retried: another program may be reading the file at that moment.
    foreach ($attempt in 1..10) {
        try {
            Add-Content -LiteralPath %1 -Encoding UTF8 -ErrorAction Stop `
                -Value "$(Get-Date -Format s) [installer] $message"
            return
        } catch { Start-Sleep -Milliseconds 200 }
    }
}
while (Get-Process -Id %2 -ErrorAction SilentlyContinue) { Start-Sleep -Milliseconds 300 }
Write-UpdateLog 'TraceView closed, starting the installer'
try {
    $setup = Start-Process -FilePath %3 -ArgumentList '/UPDATE' -PassThru -ErrorAction Stop
} catch {
    Write-UpdateLog "the installer did not start: $($_.Exception.Message)"
    Start-Process -FilePath %4
    exit 1
}
try {
    $null = $setup.Handle
    $setup.WaitForExit()
    Write-UpdateLog "the installer finished with exit code $($setup.ExitCode)"
} catch {
    Write-UpdateLog 'the installer started'
}
)ps")
        .arg(powerShellQuoted(QDir::toNativeSeparators(UpdateLog::filePath())),
             QString::number(pid), powerShellQuoted(QDir::toNativeSeparators(installerPath)),
             powerShellQuoted(QDir::toNativeSeparators(QCoreApplication::applicationFilePath())));
}

}  // namespace

bool UpdateInstaller::install(const QString& downloadedFilePath, const QString& sha256,
                              QString* reason) {
    if (!QFileInfo::exists(downloadedFilePath)) {
        if (reason) {
            *reason = QObject::tr("Downloaded installer not found: %1").arg(downloadedFilePath);
        }
        return false;
    }
    if (!matchesSha256(fileSha256(downloadedFilePath), sha256)) {
        if (reason) {
            *reason = changedFileReason();
        }
        return false;
    }

    const QString scriptPath =
        QDir::tempPath() + QStringLiteral("/traceview_update_apply.ps1");
    QFile script(scriptPath);
    if (!script.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (reason) {
            *reason = QObject::tr("Couldn't write the update script.");
        }
        return false;
    }
    // Windows PowerShell reads a script with no BOM in the ANSI code page, so
    // a user folder like "João" became a path that doesn't exist and the
    // installer never started.
    script.write("\xEF\xBB\xBF");
    script.write(buildApplyScript(QCoreApplication::applicationPid(), downloadedFilePath).toUtf8());
    script.close();

    const bool started = QProcess::startDetached(
        QStringLiteral("powershell.exe"),
        {QStringLiteral("-NoProfile"), QStringLiteral("-WindowStyle"), QStringLiteral("Hidden"),
         QStringLiteral("-ExecutionPolicy"), QStringLiteral("Bypass"), QStringLiteral("-File"),
         scriptPath});
    if (!started && reason) {
        *reason = QObject::tr("Couldn't start the update script.");
    }
    return started;
}

#elif defined(Q_OS_LINUX)

bool UpdateInstaller::install(const QString& downloadedFilePath, const QString& sha256,
                              QString* reason) {
    const auto fail = [reason](const QString& message) {
        if (reason) *reason = message;
        return false;
    };
    const QString appImage = qEnvironmentVariable("APPIMAGE");
    const QFileInfo imageInfo(appImage);
    if (appImage.isEmpty() || !imageInfo.isAbsolute() || !imageInfo.isFile()) {
        return fail(QObject::tr("Automatic installation requires running an AppImage. "
                                "Download the AppImage from the release page."));
    }
    // Resolve symlinks so an update replaces the actual image, not its launcher link.
    const QString target = imageInfo.canonicalFilePath();
    const QFileInfo targetInfo(target);
    if (!targetInfo.isWritable() || !QFileInfo(targetInfo.absolutePath()).isWritable()) {
        return fail(QObject::tr("The AppImage and its directory must be writable. "
                                "Download the update and replace it manually."));
    }
    QFile source(downloadedFilePath);
    if (QFileInfo(downloadedFilePath).canonicalFilePath() == target ||
        !source.open(QIODevice::ReadOnly)) {
        return fail(QObject::tr("Couldn't open the downloaded AppImage."));
    }
    // Type-2 AppImage: ELF magic followed by AI\x02 at offset 8.
    const QByteArray header = source.peek(11);
    if (header.size() != 11 || header.left(4) != QByteArray::fromHex("7f454c46") ||
        header.mid(8, 3) != QByteArray::fromHex("414902")) {
        return fail(QObject::tr("The downloaded file is not a supported AppImage."));
    }
    // QSaveFile stages on the same filesystem, then atomically renames. Never
    // fall back to truncating the running image. Linux keeps its mounted inode
    // alive until this process exits, even after its pathname is replaced.
    QSaveFile replacement(target);
    replacement.setDirectWriteFallback(false);
    if (!replacement.open(QIODevice::WriteOnly)) return fail(replacement.errorString());
    // Hash the bytes that are copied, not the file before or after.
    QCryptographicHash hash(QCryptographicHash::Sha256);
    while (!source.atEnd()) {
        const QByteArray chunk = source.read(1024 * 1024);
        if (chunk.isEmpty() && source.error() != QFileDevice::NoError)
            return fail(source.errorString());
        hash.addData(chunk);
        if (replacement.write(chunk) != chunk.size()) return fail(replacement.errorString());
    }
    if (!matchesSha256(QString::fromLatin1(hash.result().toHex()), sha256))
        return fail(changedFileReason());
    if (!replacement.setPermissions(targetInfo.permissions() | QFileDevice::ExeOwner))
        return fail(replacement.errorString());
    if (!replacement.commit()) return fail(replacement.errorString());
    UpdateLog::write(QStringLiteral("replaced %1").arg(target));

    // Pass paths as arguments, never as shell source. Drop paths into the old
    // AppImage mount; the new AppRun will configure its own Qt/library paths.
    QProcess launcher;
    auto environment = QProcessEnvironment::systemEnvironment();
    for (const auto* key : {"APPIMAGE", "APPDIR", "ARGV0", "OWD", "LD_LIBRARY_PATH",
                            "LD_PRELOAD", "QT_PLUGIN_PATH", "QT_QPA_PLATFORM_PLUGIN_PATH",
                            "QML2_IMPORT_PATH", "QML_IMPORT_PATH"}) {
        environment.remove(QString::fromLatin1(key));
    }
    launcher.setProcessEnvironment(environment);
    launcher.setWorkingDirectory(targetInfo.absolutePath());
    launcher.setProgram(QStringLiteral("/bin/sh"));
    launcher.setArguments({QStringLiteral("-c"),
        QStringLiteral("while kill -0 \"$1\" 2>/dev/null; do sleep 0.3; done; "
                       "echo \"$(date +%Y-%m-%dT%H:%M:%S) [installer] TraceView closed, opening "
                       "the new AppImage\" >>\"$3\"; exec \"$2\""),
        QStringLiteral("traceview-relaunch"), QString::number(QCoreApplication::applicationPid()),
        target, UpdateLog::filePath()});
    if (!launcher.startDetached()) {
        return fail(QObject::tr("The update was installed, but relaunch failed. "
                                "Close TraceView and open the AppImage again."));
    }
    return true;
}

#elif defined(Q_OS_MACOS)

// A running .app cannot replace itself: open the .dmg in Finder and quit so
// the user can drag the new copy over.
bool UpdateInstaller::install(const QString& downloadedFilePath, const QString& sha256,
                              QString* reason) {
    const auto fail = [reason](const QString& message) {
        if (reason) *reason = message;
        return false;
    };
    if (!QFileInfo::exists(downloadedFilePath)) {
        return fail(QObject::tr("Downloaded installer not found: %1").arg(downloadedFilePath));
    }
    if (!matchesSha256(fileSha256(downloadedFilePath), sha256)) {
        return fail(changedFileReason());
    }
    if (!QProcess::startDetached(QStringLiteral("/usr/bin/open"), {downloadedFilePath})) {
        return fail(QObject::tr("Couldn't open the downloaded disk image: %1")
                        .arg(downloadedFilePath));
    }
    return true;
}

#else

bool UpdateInstaller::install(const QString&, const QString&, QString* reason) {
    if (reason) {
        *reason = QObject::tr("Automatic install isn't supported on this platform.");
    }
    return false;
}

#endif

}  // namespace traceview
