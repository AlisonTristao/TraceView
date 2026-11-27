#pragma once

#include "mainwindow.h"

#include <QCoreApplication>
#include <QMenuBar>
#if defined(TRACEVIEW_ENABLE_SERIAL) && !defined(Q_OS_ANDROID)
#include <QSerialPortInfo>
#endif
#include <algorithm>

#if defined(Q_OS_WIN)
#include <QtCore/qt_windows.h>
#endif

#ifdef TRACEVIEW_ENABLE_BLE
#include "bletransport.h"
#endif
#include "dashboard/dashboardgrid.h"
#include "dashboard/widgetconfigeditor.h"
#include "dashboard/widgets/audiostreamwidget.h"
#include "dashboard/widgets/chartwidgets.h"
#include "dashboard/widgets/textboardwidget.h"
#include "devices/devicesgrid.h"
#include "diagnostics/framelog.h"
#include "diagnostics/notificationlog.h"
#include "paneldockcontroller.h"
#include "preferences/appsettings.h"
#include "project/projectstore.h"
#include "theme/iconlibrary.h"
#include "traceview/version.h"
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
#include "notificationtoasts.h"

namespace traceview {

// Constants and helpers shared by the mainwindow*.cpp files only.
namespace mainwindow_detail {
// Namespace-scope, outside MainWindow -- plain tr() isn't available here, so
// this uses QCoreApplication::translate() directly, same as the non-QObject
// fixes elsewhere in the codebase.
const QString kProjectFileFilter =
    QCoreApplication::translate("MainWindow", "TraceView Project (*.tvproj)");
constexpr const char* kRecentFilesSettingsKey = "recentFiles/paths";
// IconLibrary ids for workspace buttons (WorkspaceStrip):
// what a workspace shows until the user picks its own icon, and the fixed
// one of the built-in Subscriptions entry.
constexpr const char* kDefaultWorkspaceIconId = "lucide:layout-dashboard";
constexpr const char* kSubscriptionsWorkspaceIconId = "lucide:satellite-dish";

// The stored pick when this build knows it, else the default -- an empty
// (never picked) or unknown (newer project, renamed upstream) id alike.
inline QString resolvedWorkspaceIcon(const QString& stored) {
    return IconLibrary::instance().contains(stored) ? stored
                                                    : QString::fromLatin1(kDefaultWorkspaceIconId);
}

// Thresholds for auto-detecting a screen-size breakpoint from
// m_dashboardScrollArea->viewport()'s own width (see MainWindow::
// applyAutoBreakpoint()), in logical pixels. Starting defaults, not
// validated against real phone/tablet hardware yet -- easy to retune once
// this runs on an actual small screen.
constexpr char kWindowGeometrySettingsKey[] = "window/geometry";
constexpr int kSmallBreakpointMaxViewportWidth = 700;
constexpr int kMediumBreakpointMaxViewportWidth = 1280;
// Dead band applied around each threshold above, measured against the
// breakpoint already active (see applyAutoBreakpoint()) -- without it, a
// window resize that lands a pixel to either side of a threshold while
// being dragged would flip setBreakpoint() (and the relayout() it causes)
// back and forth on every pixel crossed.
constexpr int kBreakpointHysteresisPx = 40;

// Platforms where QMenuBar is not dependable (docs/ANDROID_BUILD.md) and
// m_optionsButton stands in. compactChromeActive() ORs this with the
// Small/Medium preview.
constexpr bool kUsesCompactChrome =
#if defined(Q_OS_ANDROID) || defined(Q_OS_IOS)
    true;
#else
    false;
#endif

// What a gauge asks for: it has no sample-time setting of its own (a gauge
// only ever shows the newest value), so it requests a modest fixed rate
// instead of inventing a config field for it.
constexpr quint32 kGaugeRequestedRateMillihz = 5000;  // 5 Hz
// What an Audio Spectrum widget asks for. A stream topic is not sampled --
// the device sends every block while subscribed -- so this is nominal.
constexpr quint32 kStreamRequestedRateMillihz = 1000;  // 1 Hz
// Fallback for a chart whose configured sample time is unusable (<= 0).
constexpr quint32 kDefaultRequestedRateMillihz = 10000;  // 10 Hz

// A chart's sample period as the rate its SUBSCRIBE asks for; the source
// clamps it and SUBSCRIBE_RESULT reports the effective rate.
inline quint32 requestedRateMillihzFor(double sampleTimeMs) {
    if (!(sampleTimeMs > 0.0)) {
        return kDefaultRequestedRateMillihz;
    }
    const double millihz = 1'000'000.0 / sampleTimeMs;  // 1000 Hz-per-ms * 1000 milli
    if (millihz < 1.0) {
        return 1;
    }
    if (millihz > 4'000'000'000.0) {
        return 4'000'000'000u;
    }
    return quint32(millihz);
}

inline QString formatRateMillihz(quint32 millihz) {
    return QString::number(millihz / 1000.0, 'g', 4) + " Hz";
}

// The (device, source_id, topic_id, requested rate) one dashboard widget
// implies. deviceId empty and the rest zero for a widget that is not a
// telemetry consumer, one whose source/topic has not been configured yet, or
// one with no device picked in its config editor's Device combo (see
// dashboard/widgetconfigeditor.h's DeviceOption) -- MainWindow treats that as
// "no consumer" and puts nothing on any wire.
struct WidgetTopicRequest {
    QString deviceId;
    quint32 sourceId = 0;
    quint16 topicId = 0;
    quint32 rateMillihz = 0;
};

// Settings > Dashboard's subscribe rate override, when on, replaces
// whatever rate the widget itself asked for -- one dial for the whole
// dashboard's subscribe load instead of each widget's own sample time.
// The topic's own max/min on the robot still clamps it either way.
inline WidgetTopicRequest withRateOverride(WidgetTopicRequest request) {
    if (request.topicId != 0 && AppSettings::instance().subscribeRateOverrideEnabled()) {
        request.rateMillihz = quint32(AppSettings::instance().subscribeRateOverrideHz()) * 1000U;
    }
    return request;
}

inline WidgetTopicRequest widgetTopicRequest(DashboardWidget* widget, DashboardGrid* grid) {
    const QString deviceId = grid->configForWidget(widget).value("deviceId").toString();
    WidgetTopicRequest request;
    if (auto* chart = dynamic_cast<ChartWidgetBase*>(widget)) {
        const ChartConfig& config = chart->config();
        request = {deviceId, config.sourceId, config.topicId,
                   requestedRateMillihzFor(config.sampleTimeMs)};
    } else if (auto* gauge = dynamic_cast<DummyGaugeWidget*>(widget)) {
        const GaugeConfig& config = gauge->config();
        request = {deviceId, config.sourceId, config.topicId, kGaugeRequestedRateMillihz};
    } else if (auto* board = dynamic_cast<TextBoardWidget*>(widget)) {
        const TextBoardConfig& config = board->config();
        request = {deviceId, config.sourceId, config.topicId,
                   requestedRateMillihzFor(config.sampleTimeMs)};
    } else if (auto* audio = dynamic_cast<AudioStreamWidget*>(widget)) {
        // A stream has no rate to ask for: the device sends every block
        // while the subscription lasts.
        const AudioSpectrumConfig& config = audio->config();
        request = {deviceId, config.sourceId, config.topicId, kStreamRequestedRateMillihz};
    } else {
        return {};
    }

    return withRateOverride(request);
}

// Registry type ids of the widgets whose data TelemetryHistory keeps for a
// workspace that isn't showing (see MainWindow::syncBackgroundTelemetry()).
// A text board is left out: it only ever shows its newest document, and
// keeping its topic subscribed in the background would buy nothing back.
inline bool isChartTypeId(const QString& typeId) {
    return typeId == QLatin1String("dummy_line") || typeId == QLatin1String("dummy_bar");
}
inline bool isGaugeTypeId(const QString& typeId) {
    return typeId == QLatin1String("dummy_gauge");
}

// widgetTopicRequest() for a saved dashboard item that has no widget -- one
// in a workspace that isn't showing. Empty for anything but a chart/gauge.
inline WidgetTopicRequest itemTopicRequest(const DashboardItem& item) {
    const QString deviceId = item.config.value("deviceId").toString();
    if (isChartTypeId(item.typeId)) {
        const ChartConfig config = parseChartConfig(item.config);
        return withRateOverride({deviceId, config.sourceId, config.topicId,
                                 requestedRateMillihzFor(config.sampleTimeMs)});
    }
    if (isGaugeTypeId(item.typeId)) {
        const GaugeConfig config = parseGaugeConfig(item.config);
        return withRateOverride(
            {deviceId, config.sourceId, config.topicId, kGaugeRequestedRateMillihz});
    }
    return {};
}

// Raises `demand` to cover every field `config` plots: a chart needs its
// full buffer capacity, a gauge only the newest value.
inline void addRetentionDemand(QHash<TelemetryHistoryKey, int>& demand, const QString& deviceId,
                        const ChartConfig& config) {
    if (deviceId.isEmpty() || config.topicId == 0) {
        return;
    }
    const int capacity = chartBufferCapacity(config);
    for (const ChartSeriesConfig& series : config.series) {
        int& wanted = demand[{deviceId, config.sourceId, config.topicId, series.fieldId}];
        wanted = qMax(wanted, capacity);
    }
}
inline void addRetentionDemand(QHash<TelemetryHistoryKey, int>& demand, const QString& deviceId,
                        const GaugeConfig& config) {
    if (deviceId.isEmpty() || config.topicId == 0) {
        return;
    }
    for (const GaugeSeriesConfig& series : config.series) {
        int& wanted = demand[{deviceId, config.sourceId, config.topicId, series.fieldId}];
        wanted = qMax(wanted, 1);
    }
}

inline quint64 topicStatusKey(quint32 sourceId, quint16 topicId) {
    return (quint64(sourceId) << 16) | quint64(topicId);
}

// The dongle's peer-list topic. Matched by NAME; the field names inside it
// are HubPeerAccumulator's business (devices/hubpeeraccumulator.h).
constexpr char kHubPeersTopicName[] = "hub.peers";

// The dongle caps hub.peers at 2 Hz (DonglePublisher.cpp's
// kPeersMaxRateMillihz) and DevicesGrid re-polls the open dialog at 1 Hz, so
// asking for more would only be clamped away. As with every SUBSCRIBE this
// is a request: the source answers with the effective rate.
constexpr quint32 kHubPeersRequestedRateMillihz = 2000;  // 2 Hz

// QAction::data() round-trip for the screen-size menu (see buildMenus()):
// validates the stored int is actually one of the enum's values before the
// cast, instead of casting blindly. Out-of-range (shouldn't normally happen
// -- only every DashboardBreakpoint value is ever stored there) falls back
// to Large, the same default breakpointFromString() uses for unrecognized
// input.
inline DashboardBreakpoint breakpointFromActionData(int value) {
    if (value < 0 || value >= kDashboardBreakpointCount) {
        return DashboardBreakpoint::Large;
    }
    return DashboardBreakpoint(value);
}

#ifdef TRACEVIEW_ENABLE_SERIAL
// Every serial port the OS lists, labelled with (and carrying) the product
// name its USB device reports -- a bally_OS robot names its USB port after
// itself, so the picker reads "COM5 -- Robo2". Feeds both the config
// dialog's pickers and automatic Serial links (resolveLinkByName()).
inline QVector<SerialPortOption> currentSerialPorts() {
#ifdef Q_OS_ANDROID
    return AndroidUsbSerialTransport::availablePorts();
#else
    QVector<SerialPortOption> ports;
    const QList<QSerialPortInfo> infos = QSerialPortInfo::availablePorts();
    const QHash<QString, QString> products = SerialManager::portProductNames();
    ports.reserve(infos.size());
    for (const QSerialPortInfo& info : infos) {
        if (SerialManager::isDuplicateDialInPort(info.portName())) {
            continue;
        }
        const QString product = products.value(info.portName());
        ports.append({info.portName(), serialPortLabel(info.portName(), product), product});
    }
    return ports;
#endif
}
#endif

}  // namespace mainwindow_detail

}  // namespace traceview
