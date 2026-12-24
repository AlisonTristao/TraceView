// MainWindow, screen-size breakpoints, device preview viewport, compact vs desktop chrome.
// One of the mainwindow*.cpp files, split by area; see lib/core/CLAUDE.md.

#include "mainwindow.h"

#include <QHBoxLayout>
#include <QMessageBox>
#include <QSignalBlocker>
#include <algorithm>

#if defined(Q_OS_WIN)
#include <QtCore/qt_windows.h>
#endif

#include "appnavbar.h"
#ifdef TRACEVIEW_ENABLE_BLE
#include "bletransport.h"
#endif
#include "dashboard/dashboardgrid.h"
#include "dashboard/widgets/textboardwidget.h"
#include "devicepreviewframe.h"
#include "devices/tracekitdialog.h"
#include "homepage.h"
#include "ribbon.h"
#include "ribbonicons.h"
#include "theme/dialogpresenter.h"
#include "traceview/thememanager.h"
#include "traceview/version.h"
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
#include "notificationbell.h"

#include <QScrollArea>

#include "mainwindow_p.h"

namespace traceview {

using namespace mainwindow_detail;

void MainWindow::applyPendingDeviceBreakpoint() {
    if (!m_deviceBreakpointPending || !m_dashboardScrollArea->isVisible() ||
        m_dashboardScrollArea->viewport()->width() <= 0) {
        return;
    }
    m_deviceBreakpointPending = false;
    m_dashboardGrid->setBreakpoint(detectBreakpoint(m_dashboardGrid->currentBreakpoint(), 0));
}

void MainWindow::applyAutoBreakpoint() {
    applyPendingDeviceBreakpoint();
    if (UserModeManager::instance().mode() != UserModeManager::UserMode::User) {
        return;
    }
    m_dashboardGrid->setBreakpoint(
        detectBreakpoint(m_dashboardGrid->currentBreakpoint(), kBreakpointHysteresisPx));
}

DashboardBreakpoint MainWindow::detectBreakpoint(DashboardBreakpoint current,
                                                 int hysteresisPx) const {
    // Before the first show, or while the canvas is hidden behind another
    // tab, the viewport's width is meaningless (it would read as a phone):
    // keep `current`; resizeEvent() detects again later.
    const int availableWidth = m_dashboardScrollArea->viewport()->width();
    if (availableWidth <= 0 || !m_dashboardScrollArea->isVisible()) {
        return current;
    }

    DashboardBreakpoint breakpoint = current;
    // The cases chain so a jump across both thresholds in one resize
    // (Large straight to Small) lands on the right breakpoint.
    switch (current) {
        case DashboardBreakpoint::Small:
            if (availableWidth > kSmallBreakpointMaxViewportWidth + hysteresisPx) {
                breakpoint = availableWidth > kMediumBreakpointMaxViewportWidth + hysteresisPx
                                 ? DashboardBreakpoint::Large
                                 : DashboardBreakpoint::Medium;
            }
            break;
        case DashboardBreakpoint::Medium:
            if (availableWidth < kSmallBreakpointMaxViewportWidth - hysteresisPx) {
                breakpoint = DashboardBreakpoint::Small;
            } else if (availableWidth > kMediumBreakpointMaxViewportWidth + hysteresisPx) {
                breakpoint = DashboardBreakpoint::Large;
            }
            break;
        case DashboardBreakpoint::Large:
            if (availableWidth < kMediumBreakpointMaxViewportWidth - hysteresisPx) {
                breakpoint = availableWidth < kSmallBreakpointMaxViewportWidth - hysteresisPx
                                 ? DashboardBreakpoint::Small
                                 : DashboardBreakpoint::Medium;
            }
            break;
    }
    return breakpoint;
}

void MainWindow::updateNavigationChrome(int index) {
    if (m_workspaceStrip == nullptr) {
        return;
    }
    m_workspaceStrip->setVisible(index == m_dashboardTabIndex);
    AppNavBar::Tab tab = AppNavBar::Tab::None;
    if (index == m_homeTabIndex) {
        tab = AppNavBar::Tab::Home;
    } else if (index == m_dashboardTabIndex) {
        tab = AppNavBar::Tab::Dashboard;
    } else if (index == m_devicesTabIndex) {
        tab = AppNavBar::Tab::Robots;
    }
    m_appNavBar->setCurrent(tab);
}

void MainWindow::updateScreenSizeButtonIcon() {
    if (!m_screenSizeButton) {
        return;
    }
    const ThemePalette& palette = ThemeManager::instance().currentTheme();
    const DashboardBreakpoint breakpoint = m_dashboardGrid->currentBreakpoint();
    switch (breakpoint) {
        case DashboardBreakpoint::Small:
            m_screenSizeButton->setIcon(makeSmallScreenIcon(palette.textPrimary));
            m_screenSizeButton->setToolTip(tr("Screen size: Small"));
            break;
        case DashboardBreakpoint::Medium:
            m_screenSizeButton->setIcon(makeMediumScreenIcon(palette.textPrimary));
            m_screenSizeButton->setToolTip(tr("Screen size: Medium"));
            break;
        case DashboardBreakpoint::Large:
            m_screenSizeButton->setIcon(makeLargeScreenIcon(palette.textPrimary));
            m_screenSizeButton->setToolTip(tr("Screen size: Large"));
            break;
    }
    // No QSignalBlocker needed: the actions use triggered(), not toggled().
    const QList<QAction*> actions = m_screenSizeMenu->actions();
    for (QAction* action : actions) {
        action->setChecked(breakpointFromActionData(action->data().toInt()) == breakpoint);
    }
}

void MainWindow::updateCanvasHeightButtons() {
    if (!m_canvasShrinkButton || !m_canvasGrowButton) {
        return;
    }
    const ThemePalette& palette = ThemeManager::instance().currentTheme();
    const DashboardBreakpoint breakpoint = m_dashboardGrid->currentBreakpoint();
    // Preview breakpoints only, and behind the edit padlock: it edits the
    // arrangement, like dragging a widget.
    const bool canvasHeightAdjustable = isPreviewBreakpoint(breakpoint) && editingActive();
    m_canvasShrinkButton->setIcon(makeMinusIcon(palette.textPrimary));
    m_canvasGrowButton->setIcon(makePlusIcon(palette.textPrimary));
    m_canvasShrinkButton->setVisible(canvasHeightAdjustable);
    m_canvasGrowButton->setVisible(canvasHeightAdjustable);
    updateGridPrecisionButton();
}

void MainWindow::updateGridPrecisionButton() {
    if (!m_gridPrecisionButton) {
        return;
    }
    const int precision = m_dashboardGrid->gridPrecision();
    m_gridPrecisionButton->setText(QStringLiteral("%1×").arg(precision));
    m_gridPrecisionButton->setToolTip(tr("Grid precision: %1×").arg(precision));
    for (QAction* action : m_gridPrecisionMenu->actions()) {
        action->setChecked(action->data().toInt() == precision);
    }
    // Always shown, padlock or not: changing the precision moves nothing on
    // the canvas (it only sets where widgets snap next), and it asks first.
    m_gridPrecisionButton->setVisible(true);
}

void MainWindow::onGridPrecisionSelected(int precision) {
    const int current = m_dashboardGrid->gridPrecision();
    if (precision == current) {
        return;
    }
    const QString detail =
        precision > current
            ? tr("Widgets snap to a finer grid from now on. Nothing on the canvas moves.")
            : tr("Widgets snap to a coarser grid from now on. Nothing on the canvas moves, "
                 "but a widget placed between the new lines jumps to the nearest one the "
                 "next time you drag or resize it.");
    if (DialogPresenter::question(
            this, tr("Grid Precision"),
            tr("Change this workspace's grid from %1× to %2×?\n\n%3")
                .arg(current)
                .arg(precision)
                .arg(detail),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes) == QMessageBox::Yes) {
        m_dashboardGrid->setGridPrecision(precision);
    }
    // Re-checks the current entry when the change was declined (the menu
    // already ticked the one clicked).
    updateGridPrecisionButton();
}

void MainWindow::syncBreakpointChrome() {
    updateScreenSizeButtonIcon();
    updateCanvasHeightButtons();
    // compactChromeActive() depends on previewActive(), which depends on the
    // breakpoint -- every call site that reaches this facade (breakpoint
    // changes, tab changes, applyUserMode(), theme refresh) is exactly the
    // set of places menuBar()/m_optionsButton/m_chromeTopBar visibility can
    // need to change too.
    updateChromeVisibility();
}

void MainWindow::onScreenSizeBreakpointSelected(DashboardBreakpoint breakpoint) {
    m_dashboardGrid->setBreakpoint(breakpoint);
    applyBreakpointViewport();
}

bool MainWindow::previewActive() const {
    // Only Developer mode's manual Small/Medium preview ever shows a device
    // frame: User mode's breakpoint already tracks the real screen (see
    // applyAutoBreakpoint()), so there's no smaller device left to simulate,
    // same as the old window-resize preview was Developer-only.
    return UserModeManager::instance().mode() == UserModeManager::UserMode::Developer &&
           isPreviewBreakpoint(m_dashboardGrid->currentBreakpoint());
}

bool MainWindow::compactChromeActive() const {
    return kUsesCompactChrome || previewActive();
}

void MainWindow::updateChromeVisibility() {
    const bool compact = compactChromeActive();
    // No window manager on Android (and none simulated in a preview): dialogs
    // go in-window there instead of opening as bare top-level windows.
    DialogPresenter::setEmbedded(compact);
    const bool isDeveloper =
        UserModeManager::instance().mode() == UserModeManager::UserMode::Developer;
    // Fullscreen and compact chrome both hide the menu bar; it comes back
    // only when neither applies.
    const bool fullscreen = m_fullscreenButton && m_fullscreenButton->isChecked();
    // Hide the whole tab row so its height returns to the dashboard in User
    // mode. Centralize this with fullscreen to avoid restoring it on exit.
    const bool tabBarVisible = developerUiActive() && !fullscreen;
    m_ribbon->setTabBarVisible(tabBarVisible);
    menuBar()->setVisible(!compact && !fullscreen);
    // Host the options menu at the left of the current tab's ribbon page on
    // EVERY tab (not only Dashboard's device-status row), so it stays in the
    // same spot while switching tabs. Log/BTP/Settings pages are built empty,
    // so they get the same row layout the button-group pages use on demand.
    QWidget* optionsRow = m_ribbon->pageAt(m_ribbon->currentIndex());
    if (optionsRow && !optionsRow->layout()) {
        auto* rowLayout = new QHBoxLayout(optionsRow);
        rowLayout->setContentsMargins(kRibbonPageMarginH, kRibbonPageMarginV, kRibbonPageMarginH,
                                      kRibbonPageMarginV);
        rowLayout->setSpacing(kRibbonGroupSpacing);
        rowLayout->addStretch();
    }
    if (!optionsRow) {
        optionsRow = m_chromeTopBar;
    }
    if (m_optionsButton->parentWidget() != optionsRow) {
        m_optionsButton->parentWidget()->layout()->removeWidget(m_optionsButton);
        static_cast<QHBoxLayout*>(optionsRow->layout())->insertWidget(0, m_optionsButton);
    }
    m_optionsButton->setVisible(compact);
    // Compact chrome gives the whole bottom bar to app navigation:
    // m_statusRow (fullscreen toggle, status text, bell, screen-size
    // selector) makes way for m_appNavBar. Status messages still land in the
    // Notifications history.
    m_statusRow->setVisible(!compact);
    if (m_appNavBar) {
        m_appNavBar->setVisible(compact);
    }
    // The nav bar has Home, so the Dashboard row's own house button goes.
    if (m_homeButton) {
        m_homeButton->setVisible(!compact);
    }
    // The screen-size selector must stay reachable in a Developer preview
    // (it's the way back out of Small/Medium), so it follows the options
    // button up to the right end of the current ribbon page; back to its
    // spot in m_statusRow, just left of the size grip, otherwise.
    // Skipped until the constructor's tail has seated it in m_statusRow
    // (m_appNavBar is built right before that).
    QWidget* screenSizeRow = compact ? optionsRow : m_statusRow;
    if (m_appNavBar && m_screenSizeButton->parentWidget() != screenSizeRow) {
        m_screenSizeButton->parentWidget()->layout()->removeWidget(m_screenSizeButton);
        if (compact) {
            screenSizeRow->layout()->addWidget(m_screenSizeButton);
        } else {
            restoreScreenSizeButtonToStatusRow();
        }
    }
    // The bell follows the options button too (m_statusRow is hidden), back
    // to just left of the screen-size button otherwise.
    if (m_notificationBell) {
        QWidget* bellRow = compact ? optionsRow : m_statusRow;
        if (m_notificationBell->parentWidget() != bellRow) {
            m_notificationBell->parentWidget()->layout()->removeWidget(m_notificationBell);
            auto* rowLayout = qobject_cast<QHBoxLayout*>(bellRow->layout());
            if (compact) {
                rowLayout->addWidget(m_notificationBell);
            } else {
                rowLayout->insertWidget(rowLayout->indexOf(m_screenSizeButton), m_notificationBell);
            }
        }
        // The nav bar's Notifications item replaces it in compact chrome.
        m_notificationBell->setVisible(!compact);
        // Switching between phone and desktop chrome (a Developer preview)
        // with it open: close it rather than carry the Page into the
        // desktop or the docked panel into a phone.
        if (m_notificationPanelOpen && compact != bool(m_notificationPage)) {
            setNotificationPanelOpen(false);
        }
    }
    // Keep manual size selection available while previewing the User interface.
    m_screenSizeButton->setVisible(isDeveloper);
    // The row under the tabs only when something in it shows: on a desktop,
    // Home's and the closable tabs' rows hold nothing but the hidden options
    // button.
    bool rowInUse = false;
    const auto rowWidgets =
        optionsRow->findChildren<QWidget*>(QString(), Qt::FindDirectChildrenOnly);
    for (const QWidget* widget : rowWidgets) {
        rowInUse = rowInUse || !widget->isHidden();
    }
    m_ribbon->setPageRowVisible(rowInUse);
    m_chromeTopBar->setVisible(compact && optionsRow == m_chromeTopBar);
}

void MainWindow::restoreScreenSizeButtonToStatusRow() {
    // Its constructor-time spot: left of the size grip (the last item).
    auto* statusRowLayout = static_cast<QHBoxLayout*>(m_statusRow->layout());
    statusRowLayout->insertWidget(statusRowLayout->count() - 1, m_screenSizeButton);
}

void MainWindow::applyBreakpointViewport() {
    const DashboardBreakpoint breakpoint = m_dashboardGrid->currentBreakpoint();
    // The device's own screen is a fixed size (see DevicePreviewFrame: both
    // its dimensions clamp to whatever room is actually available, the way
    // a real phone's screen is always shown whole) -- only a Developer-mode
    // preview shows one at all.
    if (previewActive()) {
        m_devicePreviewFrame->setDeviceSize(
            breakpoint == DashboardBreakpoint::Small ? kSmallViewportSize : kMediumViewportSize);
    } else {
        m_devicePreviewFrame->setDeviceSize(QSize());
    }

    // The multiplier grows the content, which scrolls inside
    // m_dashboardScrollArea, not the device. For every Small/Medium
    // breakpoint, a real phone included, not only the preview.
    if (!isPreviewBreakpoint(breakpoint)) {
        m_dashboardGrid->setMinimumHeight(0);
        return;
    }
    const double multiplier = m_dashboardGrid->canvasHeightMultiplier(breakpoint);
    if (multiplier > 0.0) {
        // 0.0 (off) floors at 1.0. The available height is
        // m_dashboardScrollArea's, inside the chrome.
        const int visibleHeight = m_dashboardScrollArea->viewport()->height();
        m_dashboardGrid->setMinimumHeight(qRound(visibleHeight * qMax(1.0, multiplier)));
    } else {
        m_dashboardGrid->setMinimumHeight(0);
    }
}

}  // namespace traceview
