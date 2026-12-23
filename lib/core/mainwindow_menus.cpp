// MainWindow, menu bar, access menu, user mode, appearance menus, recent files menu.
// One of the mainwindow*.cpp files, split by area; see lib/core/CLAUDE.md.

#include "mainwindow.h"

#include <QActionGroup>
#include <QUuid>
#include <QJsonDocument>
#include <QDesktopServices>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QKeySequence>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QSettings>
#include <QStringList>
#include <QToolButton>
#include <QUrl>
#include <algorithm>

#if defined(Q_OS_WIN)
#include <QtCore/qt_windows.h>
#endif

#include "appnavbar.h"
#include "agent/agentbridgeserver.h"
#include "agentapptools.h"
#include "applog.h"
#ifdef TRACEVIEW_ENABLE_BLE
#include "blediscoveryservice.h"
#include "bletransport.h"
#endif
#include "dashboard/dashboardgrid.h"
#include "dashboard/topicsampledispatcher.h"
#include "debugchartswindow.h"
#include "devices/devicesgrid.h"
#include "devices/tracekitdialog.h"
#include "diagnostics/framelog.h"
#include "diagnostics/notificationhistorywindow.h"
#include "diagnostics/notificationlog.h"
#include "appearancecatalog.h"
#include "fontmenuaction.h"
#include "logindialog.h"
#include "homepage.h"
#include "manageusersdialog.h"
#include "paneldockcontroller.h"
#include "preferences/appsettings.h"
#include "project/workspacemanager.h"
#include "protocol/manifeststore.h"
#include "ribbon.h"
#include "ribbonicons.h"
#include "theme/dialogpresenter.h"
#include "traceview/fontmanager.h"
#include "traceview/languagemanager.h"
#include "traceview/thememanager.h"
#include "traceview/version.h"
#include "crash/crashreportdialog.h"
#include "crash/sessionmarker.h"
#ifdef TRACEVIEW_ENABLE_USB_HID
#include "usbhidmanager.h"
#endif
#if defined(TRACEVIEW_ENABLE_SERIAL) && defined(Q_OS_ANDROID)
#include "androidusbserialtransport.h"
#elif defined(TRACEVIEW_ENABLE_SERIAL)
#include "serialmanager.h"
#endif
#include "paletteeditordialog.h"
#include "workspacestrip.h"
#include "notificationlistview.h"
#include "notificationtoasts.h"

#include "crash/crashhandler.h"

#include "mainwindow_p.h"

namespace traceview {

using namespace mainwindow_detail;

void MainWindow::buildMenus() {
    auto* fileMenu = menuBar()->addMenu(tr("&File"));
    m_fileMenu = fileMenu;

    auto* newAction = fileMenu->addAction(tr("&New Project"));
    newAction->setShortcut(QKeySequence::New);
    connect(newAction, &QAction::triggered, this, &MainWindow::onNewProject);

    auto* openAction = fileMenu->addAction(tr("&Open Project..."));
    openAction->setShortcut(QKeySequence::Open);
    connect(openAction, &QAction::triggered, this, &MainWindow::onOpenProject);

    m_recentFilesMenu = fileMenu->addMenu(tr("Open &Recent"));
    updateRecentFilesMenu();

    fileMenu->addSeparator();

    auto* saveAction = fileMenu->addAction(tr("&Save Project"));
    saveAction->setShortcut(QKeySequence::Save);
    connect(saveAction, &QAction::triggered, this, &MainWindow::onSaveProject);

    auto* saveAsAction = fileMenu->addAction(tr("Save Project &As..."));
    saveAsAction->setShortcut(QKeySequence::SaveAs);
    connect(saveAsAction, &QAction::triggered, this, &MainWindow::onSaveProjectAs);

    fileMenu->addSeparator();

    auto* addToGalleryAction = fileMenu->addAction(tr("Add to &Gallery..."));
    connect(addToGalleryAction, &QAction::triggered, this, &MainWindow::onAddToGallery);

    auto* galleryAction = fileMenu->addAction(tr("Dashboard Gall&ery..."));
    connect(galleryAction, &QAction::triggered, this, &MainWindow::onOpenGallery);

    fileMenu->addSeparator();

    m_openLogFileAction = new QAction(tr("Open &Log Offline..."), this);
    m_openLogFileAction->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_O));
    connect(m_openLogFileAction, &QAction::triggered, this, &MainWindow::onOpenLogFile);
    fileMenu->addAction(m_openLogFileAction);

    m_openOtaTabAction = new QAction(tr("Upload &Firmware (OTA)..."), this);
    m_openOtaTabAction->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_F));
    connect(m_openOtaTabAction, &QAction::triggered, this, &MainWindow::onOpenOtaTab);
    fileMenu->addAction(m_openOtaTabAction);

    m_openBtpMonitorAction = new QAction(tr("BTP Traffic &Monitor..."), this);
    m_openBtpMonitorAction->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_B));
    connect(m_openBtpMonitorAction, &QAction::triggered, this, &MainWindow::onOpenBtpMonitor);
    fileMenu->addAction(m_openBtpMonitorAction);

    auto* viewMenu = menuBar()->addMenu(tr("&View"));

    auto* shortcutsAction = viewMenu->addAction(tr("&Keyboard Shortcuts..."));
    shortcutsAction->setShortcut(QKeySequence(Qt::Key_F1));
    connect(shortcutsAction, &QAction::triggered, this, &MainWindow::onShowKeyboardShortcuts);

    auto* logFolderAction = viewMenu->addAction(tr("Open &Log Folder"));
    connect(logFolderAction, &QAction::triggered, this,
            [] { QDesktopServices::openUrl(QUrl::fromLocalFile(AppLog::logDirectory())); });

    auto* resetPanelsAction = viewMenu->addAction(tr("&Reset Panel Positions"));
    connect(resetPanelsAction, &QAction::triggered, this,
            [this] { m_dockController->resetToDefaults(); });

    m_developerViewActions = {shortcutsAction, logFolderAction, resetPanelsAction,
                              viewMenu->addSeparator()};

    buildAppearanceMenus(viewMenu);
    viewMenu->addSeparator();

    auto* fontMenu = viewMenu->addMenu(tr("&Font"));

    auto* fontGroup = new QActionGroup(this);
    fontGroup->setExclusive(true);

    const QString currentFontId = FontManager::instance().currentFont().id;
    for (const FontOption& font : FontManager::instance().availableFonts()) {
        auto* action = new FontMenuAction(font, this);
        action->setChecked(font.id == currentFontId);
        action->setData(font.id);
        fontMenu->addAction(action);
        fontGroup->addAction(action);

        connect(action, &QAction::triggered, this,
                [id = font.id]() { FontManager::instance().setFont(id); });
    }

    // Restart-to-apply: switching languages does not attempt to live-
    // retranslate every open widget (that spans the whole UI/dashboard
    // layer), so the choice is persisted and the app offers to relaunch.
    auto* languageMenu = viewMenu->addMenu(tr("&Language"));

    auto* languageGroup = new QActionGroup(this);
    languageGroup->setExclusive(true);

    const QString currentLanguageId = LanguageManager::instance().currentLanguage().id;
    for (const LanguageInfo& language : LanguageManager::instance().availableLanguages()) {
        auto* action = languageMenu->addAction(language.displayName);
        action->setCheckable(true);
        action->setChecked(language.id == currentLanguageId);
        action->setData(language.id);
        languageGroup->addAction(action);

        connect(action, &QAction::triggered, this, [this, id = language.id]() {
            if (id == LanguageManager::instance().currentLanguage().id) {
                return;
            }
            LanguageManager::instance().setLanguage(id);

#if defined(Q_OS_ANDROID) || defined(Q_OS_IOS)
            // restartApplication() asks for itself there (Close App / Later).
            restartApplication();
#else
            if (DialogPresenter::confirm(
                    this, tr("Restart Required"),
                    tr("The application needs to restart to apply the new language. Restart now?"),
                    tr("Restart Now"), tr("Later"))) {
                restartApplication();
            }
#endif
        });
    }

    m_accessMenu = menuBar()->addMenu(tr("&Access"));
    updateAccessMenu();

    // Top-level entry of its own (like About/Donate) rather than buried in
    // File. The menu-bar item is a separate shortcut-less action: a QMenuBar
    // renders a top-level action's shortcut next to its text ("Settings
    // Ctrl+,"). The Ctrl+, chord lives on m_openSettingsAction instead,
    // added to the window itself so it also works with the menu bar hidden
    // (compact chrome / fullscreen).
    auto* settingsMenuBarAction = menuBar()->addAction(tr("&Settings"));
    connect(settingsMenuBarAction, &QAction::triggered, this, &MainWindow::onOpenSettings);

    m_openSettingsAction = new QAction(tr("&Settings"), this);
    m_openSettingsAction->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_Comma));
    connect(m_openSettingsAction, &QAction::triggered, this, &MainWindow::onOpenSettings);
    addAction(m_openSettingsAction);

    // Same split as Settings above: a shortcut-less top-level menu-bar entry,
    // plus a window-level action carrying Ctrl+Shift+H so the chord still
    // works with the menu bar hidden.
    auto* notificationsMenuBarAction = menuBar()->addAction(tr("&Notifications"));
    connect(notificationsMenuBarAction, &QAction::triggered, this,
            &MainWindow::onShowNotificationHistory);

    auto* notificationHistoryShortcut = new QAction(this);
    notificationHistoryShortcut->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_H));
    connect(notificationHistoryShortcut, &QAction::triggered, this,
            &MainWindow::onShowNotificationHistory);
    addAction(notificationHistoryShortcut);

    // Help: everything about the app itself and about finding problems in
    // it, in one menu instead of a row of loose top-level entries. Report a
    // Bug, the log folder, About and Donate are for everyone; the Developer
    // tools submenu is shown by applyUserMode() in Developer mode only.
    m_helpMenu = menuBar()->addMenu(tr("&Help"));

    // Same dialog as after a crash, with this run's log and no stack.
    auto* reportBugAction = m_helpMenu->addAction(tr("Report a &Bug..."));
    connect(reportBugAction, &QAction::triggered, this, [this] {
        CrashReportDialog dialog(
            CrashReport::fromCurrentSession(SessionMarker::instance().currentSession()), this);
        dialog.exec();
    });
    // The folder a bug report's log comes from, for attaching it by hand.
    auto* helpLogFolderAction = m_helpMenu->addAction(tr("Open &Log Folder"));
    connect(helpLogFolderAction, &QAction::triggered, this,
            [] { QDesktopServices::openUrl(QUrl::fromLocalFile(AppLog::logDirectory())); });
    m_helpMenu->addSeparator();
    auto* aboutAction = m_helpMenu->addAction(tr("&About"));
    connect(aboutAction, &QAction::triggered, this, &MainWindow::onAbout);
    auto* donateAction = m_helpMenu->addAction(tr("Dona&te"));
    connect(donateAction, &QAction::triggered, this, &MainWindow::onDonate);

    m_developerToolsMenu = new QMenu(tr("&Developer Tools"), m_helpMenu);
    m_helpMenu->addSeparator();
    m_helpMenu->addMenu(m_developerToolsMenu);
    m_developerToolsMenu->menuAction()->setVisible(false);

    // Synthetic-data DebugChartsWindow.
    m_debugAction = m_developerToolsMenu->addAction(tr("&Debug Window"));
    connect(m_debugAction, &QAction::triggered, this, &MainWindow::onDebug);

    // Crashes on purpose so the crash handler and the "closed unexpectedly"
    // dialog on the next launch can be tested.
    m_developerToolsMenu->addSeparator();
    m_forceCrashAction = m_developerToolsMenu->addAction(tr("Force Crash..."));
    connect(m_forceCrashAction, &QAction::triggered, this, [this] {
        if (DialogPresenter::confirm(
                this, tr("Force Crash"),
                tr("TraceView will crash right now, without saving. The crash report "
                   "opens the next time you start it."),
                tr("Crash Now"), tr("Cancel"))) {
            CrashHandler::forceCrash();
        }
    });

    // Stand-in for the menu bar where it is not dependable (Android), in
    // m_chromeTopBar. Reuses the same File/View/Access QMenus via
    // menuAction(), so nothing is duplicated. Shown per
    // compactChromeActive() (updateChromeVisibility()).
    m_optionsButton = new QToolButton(this);
    m_optionsButton->setObjectName("optionsButton");
    m_optionsButton->setAutoRaise(true);
    m_optionsButton->setPopupMode(QToolButton::InstantPopup);
    m_optionsButton->setToolTip(tr("More options"));
    m_optionsButton->setIconSize(QSize(kRibbonIconSize, kRibbonIconSize));
    m_optionsButton->setFixedSize(kRibbonButtonSize, kRibbonButtonSize);
    // Icon-only kebab-menu button -- the dot icon already reads as "this
    // opens a menu" (same as Android's own overflow icon), so the style's
    // usual drop-down arrow indicator next to it would be a redundant
    // second affordance saying the same thing; suppressed rather than
    // repositioned (contrast a button paired with visible text,
    // which keeps the indicator).
    m_optionsButton->setStyleSheet(
        "QToolButton#optionsButton::menu-indicator { image: none; width: 0px; }");

    auto* optionsMenu = new QMenu(m_optionsButton);
    optionsMenu->addAction(fileMenu->menuAction());
    optionsMenu->addAction(viewMenu->menuAction());
    optionsMenu->addAction(m_accessMenu->menuAction());
    optionsMenu->addAction(settingsMenuBarAction);
    optionsMenu->addAction(notificationsMenuBarAction);
    // The same Help menu (Developer Tools included) as a submenu: a phone
    // has no menu bar.
    optionsMenu->addAction(m_helpMenu->menuAction());
    m_optionsButton->setMenu(optionsMenu);
    static_cast<QHBoxLayout*>(m_chromeTopBar->layout())->insertWidget(0, m_optionsButton);
}

void MainWindow::updateAccessMenu() {
    m_accessMenu->clear();

    UserModeManager& userMode = UserModeManager::instance();
    if (userMode.mode() == UserModeManager::UserMode::Developer) {
        QAction* whoAction =
            m_accessMenu->addAction(tr("Connected as: %1").arg(userMode.currentUserName()));
        whoAction->setEnabled(false);

        // Right after "Connected as", before the separator that groups the
        // actionable items below -- stays visible without pushing Manage
        // Users/Exit out of view, and reads as a status line alongside the
        // other one rather than an alert competing with them.
        if (userMode.usingDefaultPassword()) {
            QAction* defaultPasswordAction = m_accessMenu->addAction(
                tr("Using the default admin password -- change it in Manage Users"));
            defaultPasswordAction->setEnabled(false);
        }
        m_accessMenu->addSeparator();

        QAction* previewAction = m_accessMenu->addAction(tr("View as user"));
        previewAction->setCheckable(true);
        previewAction->setChecked(m_previewAsUser);
        connect(previewAction, &QAction::triggered, this, [this](bool checked) {
            // applyUserMode rebuilds this menu, so wait until the popup unwinds.
            QMetaObject::invokeMethod(this, [this, checked] {
                m_previewAsUser = checked;
                applyUserMode(UserModeManager::instance().mode());
            }, Qt::QueuedConnection);
        });

        QAction* manageAction = m_accessMenu->addAction(tr("&Manage Users..."));
        connect(manageAction, &QAction::triggered, this, [this] {
            ManageUsersDialog dialog(this);
            DialogPresenter::exec(dialog, DialogPresenter::Style::Page);
        });

        QAction* logoutAction = m_accessMenu->addAction(tr("&Exit Developer Mode"));
        // Deferred: logout() reaches updateAccessMenu() synchronously, which
        // clears this menu and would delete logoutAction inside its own
        // triggered() handler.
        connect(logoutAction, &QAction::triggered, this, [this] {
            QMetaObject::invokeMethod(
                this, [] { UserModeManager::instance().logout(); }, Qt::QueuedConnection);
        });
    } else {
        QAction* loginAction = m_accessMenu->addAction(tr("&Enter Developer Mode..."));
        // Same deferral as logoutAction above: LoginDialog::exec() runs its
        // own nested event loop, and a successful login inside it calls
        // UserModeManager::login(), which would otherwise rebuild (and
        // delete) this menu while still inside loginAction's own
        // triggered() call.
        connect(loginAction, &QAction::triggered, this, [this] {
            QMetaObject::invokeMethod(
                this,
                [this] {
                    LoginDialog dialog(this);
                    DialogPresenter::exec(dialog, DialogPresenter::Style::Card);
                },
                Qt::QueuedConnection);
        });
    }
}

void MainWindow::applyUserMode(UserModeManager::UserMode mode) {
    if (mode != UserModeManager::UserMode::Developer) {
        m_previewAsUser = false;
    }
    const bool isDeveloper = developerUiActive();

    // Losing developer access while Devices is the current tab would
    // otherwise leave the ribbon pointed at a tab that's about to disappear
    // -- fall back to Dashboard first.
    if (!isDeveloper) {
        m_ribbon->setCurrentIndex(m_dashboardTabIndex);
        // Also return from offline content when Dashboard was already selected.
        onRibbonTabChanged(m_dashboardTabIndex);
        // Everything past the fixed Dashboard/Devices tabs (offline logs,
        // OTA, BTP Traffic) is closed outright rather than left
        // hidden behind the now-invisible tab bar -- "View as user" included.
        // Walked back to front: each close shifts the indices after it.
        for (int i = m_ribbon->count() - 1; i >= 0; --i) {
            if (i != m_dashboardTabIndex && i != m_devicesTabIndex && i != m_homeTabIndex) {
                onLogTabCloseRequested(i);
            }
        }
    }
    m_ribbon->setTabVisible(m_devicesTabIndex, isDeveloper);
    if (m_homePage) {
        m_homePage->setDeveloperMode(isDeveloper);
        refreshHomePage();
    }

    // File (projects, offline logs, OTA, BTP monitor) is Developer-only.
    // Hiding the menu action alone would leave its shortcuts live (the menu
    // bar is hidden in compact chrome and shortcuts fire anyway), so each
    // action is disabled too.
    m_fileMenu->menuAction()->setVisible(isDeveloper);
    // Help > Developer Tools as a whole; each action disabled too so a
    // shortcut can't reach it from User mode.
    m_developerToolsMenu->menuAction()->setVisible(isDeveloper);
    for (QAction* action : m_developerToolsMenu->actions()) {
        action->setEnabled(isDeveloper);
    }
    for (QAction* action : m_fileMenu->actions()) {
        action->setEnabled(isDeveloper);
    }
    // Same for View: User mode keeps Theme/Font/Language only (F1 included).
    for (QAction* action : std::as_const(m_developerViewActions)) {
        action->setVisible(isDeveloper);
        action->setEnabled(isDeveloper);
    }

    // Force the dashboard back to read-only before hiding the toggle that
    // controls it -- otherwise a grid left unlocked from a previous
    // developer session would sit there editable with no visible way to
    // relock it. setChecked(false) runs the same onEditModeToggled() cleanup
    // a manual click would.
    if (!isDeveloper && m_editModeButton->isChecked()) {
        m_editModeButton->setChecked(false);
    }
    m_editModeButton->setVisible(isDeveloper);
    m_screenSizeButton->setVisible(isDeveloper);
    // The Layers/Properties panels it shows/hides are only ever visible
    // while editing is enabled (see updatePanelVisibility()), which is
    // itself Developer-only -- so the toggle has nothing to control in User
    // mode either.
    m_togglePanelsButton->setVisible(isDeveloper);

    if (m_workspaceStrip) {
        m_workspaceStrip->setManagementEnabled(isDeveloper);
        m_appNavBar->setDeveloperMode(isDeveloper);
    }

    updateAccessMenu();

    // User mode only: the breakpoint this screen calls for.
    // applyBreakpointViewport() drops the preview frame when it changes.
    applyAutoBreakpoint();
    // Run directly: breakpointChanged does not fire when the breakpoint is
    // unchanged (leaving a Small preview on a Small-wide window), and the
    // device frame and canvas +/- buttons must still go.
    applyBreakpointViewport();
    syncBreakpointChrome();
}

void MainWindow::buildAppearanceMenus(QMenu* viewMenu) {
    // Presets: one click applies a whole look (palette, frame, chart
    // style, data colors, density, card header, canvas).
    auto* presetsMenu = viewMenu->addMenu(tr("Appearance &Presets"));
    connect(presetsMenu, &QMenu::aboutToShow, this, [this, presetsMenu]() {
        presetsMenu->clear();
        const QVector<AppearancePreset> presets = appearancePresets();
        const AppearanceSnapshot current = currentAppearance();
        bool userSection = false;
        QVector<AppearancePreset> userPresets;
        for (const AppearancePreset& preset : presets) {
            if (!preset.builtIn && !userSection) {
                presetsMenu->addSeparator();
                userSection = true;
            }
            if (!preset.builtIn) {
                userPresets.append(preset);
            }
            QAction* action = presetsMenu->addAction(preset.name);
            action->setCheckable(true);
            action->setChecked(preset.values == current);
            const AppearanceSnapshot values = preset.values;
            connect(action, &QAction::triggered, this, [values]() { applyAppearance(values); });
        }
        presetsMenu->addSeparator();
        presetsMenu->addAction(tr("Save Current Appearance as Preset..."), this,
                               &MainWindow::onSaveAppearancePreset);
        if (!userPresets.isEmpty()) {
            QMenu* deleteMenu = presetsMenu->addMenu(tr("Delete Preset"));
            for (const AppearancePreset& preset : userPresets) {
                const QString id = preset.id;
                deleteMenu->addAction(preset.name, this,
                                      [id]() { removeUserAppearancePreset(id); });
            }
        }
    });

    // One submenu per appearance option, rebuilt on open.
    for (const AppearanceOption& option : appearanceOptions()) {
        QMenu* menu = viewMenu->addMenu(option.menuTitle);
        const QString key = option.key;
        connect(menu, &QMenu::aboutToShow, this, [this, menu, key]() {
            menu->clear();
            for (const AppearanceOption& current : appearanceOptions()) {
                if (current.key != key) {
                    continue;
                }
                auto* group = new QActionGroup(menu);
                group->setExclusive(true);
                const QString selected = current.current();
                for (const AppearanceChoice& choice : current.choices()) {
                    QAction* action = menu->addAction(choice.label);
                    action->setCheckable(true);
                    action->setChecked(choice.id == selected);
                    group->addAction(action);
                    const auto apply = current.apply;
                    const QString id = choice.id;
                    connect(action, &QAction::triggered, this, [apply, id]() { apply(id); });
                }
            }
            if (key == QLatin1String("palette")) {
                const bool custom = isCustomPaletteId(ThemeManager::instance().currentTheme().id);
                menu->addSeparator();
                menu->addAction(tr("New Palette..."), this, &MainWindow::onNewPalette);
                menu->addAction(tr("Edit Palette..."), this, &MainWindow::onEditPalette)
                    ->setEnabled(custom);
                menu->addAction(tr("Delete Palette"), this, &MainWindow::onDeletePalette)
                    ->setEnabled(custom);
            }
        });
    }

    auto* workspaceMenu = viewMenu->addMenu(tr("&Workspace Appearance"));
    connect(workspaceMenu, &QMenu::aboutToShow, this, [this, workspaceMenu]() {
        workspaceMenu->clear();
        QAction* pin = workspaceMenu->addAction(tr("Pin Current Appearance to This Workspace"));
        pin->setCheckable(true);
        const QString active = WorkspaceManager::instance().activeId();
        pin->setEnabled(!m_subscriptionsWorkspaceActive);
        pin->setChecked(!m_subscriptionsWorkspaceActive &&
                        !WorkspaceManager::instance().appearanceFor(active).isEmpty());
        connect(pin, &QAction::toggled, this, &MainWindow::setWorkspaceAppearancePinned);
    });

    connectAppearanceChanged(this, [this]() { onAppearanceChanged(); });
    // The app-wide appearance, remembered separately so leaving a pinned
    // workspace can go back to it (QSettings "appearance/global").
    m_globalAppearance =
        QJsonDocument::fromJson(QSettings().value("appearance/global").toByteArray()).object();
    if (m_globalAppearance.isEmpty()) {
        // First start: recorded now, before a project can show a pinned
        // look, which the next start would otherwise take for the app's.
        saveGlobalAppearance(appearanceToJson(currentAppearance()));
    }
}

void MainWindow::saveGlobalAppearance(const QJsonObject& appearance) {
    m_globalAppearance = appearance;
    QSettings().setValue("appearance/global",
                         QJsonDocument(appearance).toJson(QJsonDocument::Compact));
}

void MainWindow::onSaveAppearancePreset() {
    bool ok = false;
    const QString name = DialogPresenter::getText(this, tr("Save Appearance Preset"),
                                                  tr("Preset name:"), QLineEdit::Normal,
                                                  QString(), &ok);
    if (ok && !name.trimmed().isEmpty()) {
        saveUserAppearancePreset(name.trimmed());
        postStatus(tr("Saved appearance preset \"%1\".").arg(name.trimmed()), 3000);
    }
}

void MainWindow::onNewPalette() {
    ThemeManager& theme = ThemeManager::instance();
    ThemePalette palette = theme.currentTheme();
    palette.id = QStringLiteral("custom:") + QUuid::createUuid().toString(QUuid::WithoutBraces);
    palette.displayName = tr("%1 (custom)").arg(theme.currentTheme().displayName);
    PaletteEditorDialog dialog(palette, /*isNew=*/true, this);
    DialogPresenter::exec(dialog, DialogPresenter::Style::Page);
}

void MainWindow::onEditPalette() {
    const ThemePalette palette = ThemeManager::instance().currentTheme();
    if (!isCustomPaletteId(palette.id)) {
        return;
    }
    PaletteEditorDialog dialog(palette, /*isNew=*/false, this);
    DialogPresenter::exec(dialog, DialogPresenter::Style::Page);
}

void MainWindow::onDeletePalette() {
    const ThemePalette palette = ThemeManager::instance().currentTheme();
    if (!isCustomPaletteId(palette.id)) {
        return;
    }
    if (DialogPresenter::question(this, tr("Delete Palette"),
                                  tr("Delete the palette \"%1\"?").arg(palette.displayName),
                                  QMessageBox::Yes | QMessageBox::No,
                                  QMessageBox::No) == QMessageBox::Yes) {
        ThemeManager::instance().removeCustomTheme(palette.id);
    }
}

void MainWindow::applyWorkspaceAppearance() {
    const QJsonObject pinned =
        WorkspaceManager::instance().appearanceFor(WorkspaceManager::instance().activeId());
    const QJsonObject target = pinned.isEmpty() ? m_globalAppearance : pinned;
    if (target.isEmpty()) {
        return;
    }
    m_applyingAppearance = true;
    applyAppearance(appearanceFromJson(target));
    m_applyingAppearance = false;
}

void MainWindow::onAppearanceChanged() {
    if (m_applyingAppearance) {
        return;
    }
    const QJsonObject current = appearanceToJson(currentAppearance());
    WorkspaceManager& workspaces = WorkspaceManager::instance();
    const QString active = workspaces.activeId();
    // Subscriptions shows the active workspace's look, so a change made
    // there belongs to that workspace too.
    if (!workspaces.appearanceFor(active).isEmpty()) {
        workspaces.setAppearanceFor(active, current);
        return;
    }
    saveGlobalAppearance(current);
}

void MainWindow::setWorkspaceAppearancePinned(bool pinned) {
    if (m_subscriptionsWorkspaceActive) {
        return;
    }
    WorkspaceManager& workspaces = WorkspaceManager::instance();
    const QString active = workspaces.activeId();
    if (pinned) {
        workspaces.setAppearanceFor(active, appearanceToJson(currentAppearance()));
        postStatus(tr("This workspace now keeps its own appearance."), 3000);
    } else {
        workspaces.setAppearanceFor(active, QJsonObject());
        applyWorkspaceAppearance();  // back to the app-wide appearance
    }
}

void MainWindow::updateRecentFilesMenu() {
    m_recentFilesMenu->clear();

    const QSettings settings;
    const QStringList files = settings.value(kRecentFilesSettingsKey).toStringList();
    if (files.isEmpty()) {
        QAction* emptyAction = m_recentFilesMenu->addAction(tr("(No Recent Projects)"));
        emptyAction->setEnabled(false);
        return;
    }

    for (const QString& path : files) {
        QAction* action = m_recentFilesMenu->addAction(QFileInfo(path).fileName());
        action->setToolTip(path);
        connect(action, &QAction::triggered, this, [this, path]() { openRecentFile(path); });
    }

    m_recentFilesMenu->addSeparator();
    connect(m_recentFilesMenu->addAction(tr("Clear Recent Projects")), &QAction::triggered, this,
            &MainWindow::onClearRecentFiles);
}

void MainWindow::onClearRecentFiles() {
    QSettings settings;
    settings.remove(kRecentFilesSettingsKey);
    updateRecentFilesMenu();
}

}  // namespace traceview
