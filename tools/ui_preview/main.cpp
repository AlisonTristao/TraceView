// Photographs the real MainWindow, screen by screen, without a desktop: the
// before/after pictures the ui-design skill asks for.
//
//   ui_preview <output folder> [palette id] [width height]
//
// Settings, gallery and projects are throwaway copies: nothing of the
// installed TraceView is read or written, and no device is dialled.

#include <QAction>
#include <QApplication>
#include <QDialog>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QFont>
#include <QFontDatabase>
#include <QListWidget>
#include <QMenu>
#include <QPixmap>
#include <QSettings>
#include <QStandardPaths>
#include <QStyleFactory>
#include <QTabBar>
#include <QTemporaryDir>
#include <QToolButton>
#include <cstdio>
#include <cstdlib>

#include "core/mainwindow.h"
#include "core/startuploadingoverlay.h"
#include "core/usermodemanager.h"
#include "preferences/appsettings.h"
#include "project/dashboardgallery.h"
#include "traceview/fontmanager.h"
#include "traceview/languagemanager.h"
#include "traceview/thememanager.h"
#include "usermodedefaults.h"

using namespace traceview;

namespace {

void settle(int ms) {
    QElapsedTimer clock;
    clock.start();
    while (clock.elapsed() < ms) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    }
}

void selectTab(QTabBar* tabs, const QString& text) {
    for (int i = 0; i < tabs->count(); ++i) {
        if (tabs->tabText(i) == text) {
            tabs->setCurrentIndex(i);
            return;
        }
    }
    qWarning("no tab called %s", qPrintable(text));
}

}  // namespace

int main(int argc, char* argv[]) {
    if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM")) {
        qputenv("QT_QPA_PLATFORM", "offscreen");
    }
#if defined(Q_OS_WIN)
    // The offscreen platform has no fonts of its own.
    if (!qEnvironmentVariableIsSet("QT_QPA_FONTDIR")) {
        qputenv("QT_QPA_FONTDIR", "C:/Windows/Fonts");
    }
#endif
    QApplication::setStyle(QStyleFactory::create("Fusion"));
    QApplication app(argc, argv);
    const QStringList args = QCoreApplication::arguments();
    if (args.size() < 2) {
        std::fprintf(stderr, "usage: ui_preview <output folder> [palette id] [width height]\n");
        return 1;
    }
    const QDir out(args.at(1));
    if (!QDir().mkpath(out.path())) {
        std::fprintf(stderr, "cannot create %s\n", qPrintable(out.path()));
        return 1;
    }
    const QString palette = args.value(2, QStringLiteral("light"));
    const int width = args.value(3, QStringLiteral("1366")).toInt();
    const int height = args.value(4, QStringLiteral("768")).toInt();

    QTemporaryDir settingsDir;
    QCoreApplication::setOrganizationName(QStringLiteral("TraceViewPreview"));
    // One name per process, so several palettes can run at the same time.
    QCoreApplication::setApplicationName(
        QStringLiteral("ui_preview_%1").arg(QCoreApplication::applicationPid()));
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settingsDir.path());
    QStandardPaths::setTestModeEnabled(true);

    AppSettings& settings = AppSettings::instance();
    settings.setUpdateAutoCheckEnabled(false);
    settings.setAutoConnectOnProjectOpen(false);
    settings.setAutoReconnect(false);

#if defined(Q_OS_WIN)
    QFont::insertSubstitution(QFontDatabase::systemFont(QFontDatabase::FixedFont).family(),
                              QStringLiteral("Consolas"));
    QApplication::setFont(QFont(QStringLiteral("Segoe UI"), 9));
#endif

    LanguageManager::instance().setLanguage(QStringLiteral("en"));
    ThemeManager::instance().setMotion(QStringLiteral("reduced"));
    ThemeManager::instance().setTheme(palette);
    ThemeManager::instance().applyCurrentTheme();
    FontManager::instance().applyCurrentFont();

    // A long name and a default entry: the two that break the gallery cards.
    const QString galleryDir = DashboardGallery::directory();
    for (const char* name : {"Bench", "Example", "furuta_pendulum"}) {
        QFile::copy(DashboardGallery::kBuiltInExamplePath,
                    DashboardGallery::pathFor(QString::fromLatin1(name)));
    }
    DashboardGallery::setDefaultName(QStringLiteral("furuta_pendulum"));

    int saved = 0;
    {
        MainWindow window;
        window.setWindowState(Qt::WindowNoState);
        window.resize(width, height);
        window.show();
        QElapsedTimer clock;
        clock.start();
        while (window.findChild<StartupLoadingOverlay*>() != nullptr && clock.elapsed() < 15000) {
            settle(20);
        }
        UserModeManager::instance().login(kDefaultAdminUsername, kDefaultAdminPassword);
        settle(300);

        const auto shoot = [&](QWidget* widget, const QString& name) {
            settle(150);
            const QString file =
                out.filePath(QStringLiteral("%1-%2.png").arg(name, palette));
            if (widget->grab().save(file)) {
                ++saved;
            } else {
                std::fprintf(stderr, "cannot write %s\n", qPrintable(file));
            }
        };

        auto* tabs = window.findChild<QTabBar*>();
        selectTab(tabs, QStringLiteral("Home"));
        shoot(&window, QStringLiteral("home"));
        selectTab(tabs, QStringLiteral("Devices"));
        shoot(&window, QStringLiteral("devices"));
        selectTab(tabs, QStringLiteral("Dashboard"));
        shoot(&window, QStringLiteral("dashboard"));

        for (QToolButton* button : window.findChildren<QToolButton*>()) {
            if (button->objectName() == QLatin1String("notificationBell")) {
                button->click();
                shoot(&window, QStringLiteral("notifications"));
                button->click();
            }
        }

        for (QAction* action : window.findChildren<QAction*>()) {
            if (action->text().remove('&').startsWith(QLatin1String("Settings")) &&
                action->menu() == nullptr) {
                action->trigger();
                break;
            }
        }
        settle(200);
        for (QDialog* dialog : window.findChildren<QDialog*>()) {
            auto* pages = dialog->findChild<QListWidget*>(QStringLiteral("dialogNav"));
            if (!dialog->isVisible() || pages == nullptr) {
                continue;
            }
            for (int row = 0; row < pages->count(); ++row) {
                pages->setCurrentRow(row);
                shoot(dialog, QStringLiteral("settings%1").arg(row));
            }
            dialog->close();
        }

        // The phone preview: compact chrome on Home and on the dashboard.
        if (auto* selector = window.findChild<QToolButton*>(QStringLiteral("screenSizeButton"))) {
            selectTab(tabs, QStringLiteral("Dashboard"));
            selector->menu()->actions().constFirst()->trigger();
            shoot(&window, QStringLiteral("phone-dashboard"));
            selectTab(tabs, QStringLiteral("Home"));
            shoot(&window, QStringLiteral("phone-home"));
        }
    }
    // The per-process data folder made for this run.
    QDir(QFileInfo(galleryDir).absolutePath()).removeRecursively();
    std::printf("%d pictures in %s\n", saved, qPrintable(out.absolutePath()));
    std::fflush(stdout);
    // The unsaved-changes and thread teardown of a real quit don't matter here.
    std::_Exit(saved > 0 ? 0 : 1);
}
