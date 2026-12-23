// MainWindow, widget subscriptions, background telemetry, binding resolution, Subscriptions workspace.
// One of the mainwindow*.cpp files, split by area; see lib/core/CLAUDE.md.

#include "mainwindow.h"

#include <QJsonArray>
#include <QSet>
#include <algorithm>

#if defined(Q_OS_WIN)
#include <QtCore/qt_windows.h>
#endif

#include "backend/backend.h"
#ifdef TRACEVIEW_ENABLE_BLE
#include "bletransport.h"
#endif
#include "dashboard/bindingresolver.h"
#include "dashboard/dashboardgrid.h"
#include "dashboard/telemetryconsumer.h"
#include "dashboard/topicsampledispatcher.h"
#include "dashboard/widgets/audiostreamwidget.h"
#include "dashboard/widgets/chartwidgets.h"
#include "dashboard/widgets/textboardwidget.h"
#include "deviceconnection.h"
#include "diagnostics/framelog.h"
#include "diagnostics/notificationhistorywindow.h"
#include "diagnostics/notificationlog.h"
#include "homepage.h"
#include "preferences/appsettings.h"
#include "project/workspacemanager.h"
#include "protocol/btpbackend.h"
#include "protocol/manifestclient.h"
#include "protocol/manifeststore.h"
#include "serialwidgetbridge.h"
#include "traceview/fontmanager.h"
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
#include "workspacestrip.h"
#include "notificationbell.h"
#include "notificationlistview.h"
#include "notificationtoasts.h"

#include <QTreeWidget>

#include <QScrollBar>

#include "mainwindow_p.h"

namespace traceview {

using namespace mainwindow_detail;

namespace {

template <typename Widget>
void addSampleReceiver(TopicSampleDispatcher* dispatcher, const WidgetTopicRequest& request,
                       Widget* widget) {
    dispatcher->add(request.sourceId, request.topicId, widget,
                    [widget](const TelemetryFieldBinding& binding, quint64 timestampUs,
                             double value) { widget->onFieldSample(binding, timestampUs, value); });
}

}  // namespace

void MainWindow::wireChartWidgetToTelemetry(DashboardWidget* widget) {
    if (auto* consumer = dynamic_cast<TelemetryConsumer*>(widget)) {
        // Its commands go out the way a device script's do (Backend::
        // sendCommand()), to whichever of its devices it names.
        consumer->setCommandSender([this](const QString& deviceId, const QString& commandLine) {
            if (DeviceConnection* target = m_deviceConnections.value(deviceId)) {
                target->backend()->sendCommand(commandLine.toUtf8());
            }
        });
        connect(widget, &QObject::destroyed, this, [this, widget] {
            const ConsumerSubscriptions subs = m_consumerSubscriptions.take(widget);
            for (const WidgetSubscription& sub : subs.topics) {
                if (sub.backend) {
                    sub.backend->removeSubscriber(sub.handle);
                }
            }
        });
        refreshConsumerSubscriptions(widget);
        return;
    }
    if (!dynamic_cast<ChartWidgetBase*>(widget) && !dynamic_cast<DummyGaugeWidget*>(widget) &&
        !dynamic_cast<TextBoardWidget*>(widget) && !dynamic_cast<AudioStreamWidget*>(widget)) {
        return;
    }

    // Closing a widget drops its reference on the Backend it registered with
    // (hence deviceId); the last one out unsubscribes.
    connect(widget, &QObject::destroyed, this, [this, widget] {
        const WidgetSubscription sub = m_widgetSubscriptions.take(widget);
        if (sub.backend) {
            sub.backend->removeSubscriber(sub.handle);
        }
    });

    refreshWidgetSubscription(widget);
}

void MainWindow::refreshWidgetSubscription(DashboardWidget* widget) {
    // Before the subscription, so live samples land after the history. A no-op
    // for every series that was already showing its field.
    seedWidgetFromHistory(widget);

    const WidgetTopicRequest request = widgetTopicRequest(widget, m_dashboardGrid);
    WidgetSubscription& sub = m_widgetSubscriptions[widget];

    Backend* oldBackend = sub.backend;
    DeviceConnection* newConnection = m_deviceConnections.value(request.deviceId);
    Backend* newBackend = newConnection ? newConnection->backend() : nullptr;

    // A device change -- or the same device rebuilt on another link, which
    // keeps its id but gets a new Backend -- invalidates both the old
    // subscription handle (it belongs to a different SubscriptionManager
    // instance) and the fieldSample connection feeding this widget. A Backend
    // already destroyed took both with it (QPointer reads null).
    if (oldBackend && oldBackend != newBackend) {
        if (sub.handle != 0) {
            oldBackend->removeSubscriber(sub.handle);
        }
        disconnect(oldBackend, nullptr, widget, nullptr);
        TopicSampleDispatcher::of(oldBackend)->remove(widget);
    }

    if (!newConnection) {
        sub.deviceId = request.deviceId;
        sub.handle = 0;
        sub.backend = nullptr;
        return;
    }

    if (oldBackend != newBackend) {
        if (auto* board = dynamic_cast<TextBoardWidget*>(widget)) {
            connect(newConnection->backend(), &Backend::textSample, board,
                    &TextBoardWidget::onTextSample);
            connect(newConnection->backend(), &Backend::binarySample, board,
                    &TextBoardWidget::onBinarySample);
        } else if (auto* audio = dynamic_cast<AudioStreamWidget*>(widget)) {
            connect(newConnection->backend(), &Backend::arraySample, audio,
                    &AudioStreamWidget::onArraySample);
        }
    }

    // Scalar samples through the Backend's dispatcher, for this widget's topic
    // only; registered again on every refresh, since an edit can move it to
    // another topic of the same Backend.
    TopicSampleDispatcher* dispatcher = TopicSampleDispatcher::of(newBackend);
    dispatcher->remove(widget);
    if (auto* chart = dynamic_cast<ChartWidgetBase*>(widget)) {
        addSampleReceiver(dispatcher, request, chart);
    } else if (auto* gauge = dynamic_cast<DummyGaugeWidget*>(widget)) {
        addSampleReceiver(dispatcher, request, gauge);
    } else if (auto* audio = dynamic_cast<AudioStreamWidget*>(widget)) {
        addSampleReceiver(dispatcher, request, audio);
    }

    // A widget is a reference to its topic; the Backend folds them into one
    // subscription. The handle is reused only on the same Backend.
    const quint64 handleToReuse = oldBackend == newBackend ? sub.handle : 0;
    sub.handle = newBackend->updateSubscriber(handleToReuse, request.sourceId, request.topicId,
                                              request.rateMillihz);
    sub.deviceId = request.deviceId;
    sub.backend = newBackend;
}

void MainWindow::refreshConsumerSubscriptions(DashboardWidget* widget) {
    auto* consumer = dynamic_cast<TelemetryConsumer*>(widget);
    if (!consumer) {
        return;
    }
    ConsumerSubscriptions& subs = m_consumerSubscriptions[widget];
    const QVector<TelemetryTopicRequest> requests = consumer->topicRequests();

    QVector<WidgetSubscription> topics;
    QList<QPointer<Backend>> wanted;
    for (int i = 0; i < requests.size(); ++i) {
        const WidgetTopicRequest request =
            withRateOverride({requests[i].deviceId, requests[i].sourceId, requests[i].topicId,
                              requests[i].rateMillihz});
        DeviceConnection* connection = m_deviceConnections.value(request.deviceId);
        Backend* backend = connection ? connection->backend() : nullptr;
        WidgetSubscription sub;
        sub.deviceId = request.deviceId;
        sub.backend = backend;
        if (backend) {
            // Same position, same Backend: move the existing reference
            // instead of dropping it, so an unrelated edit puts nothing on
            // the wire.
            const bool reuse = i < subs.topics.size() && subs.topics[i].backend == backend;
            sub.handle =
                backend->updateSubscriber(reuse ? subs.topics[i].handle : 0, request.sourceId,
                                          request.topicId, request.rateMillihz);
            if (!wanted.contains(backend)) {
                wanted.append(backend);
            }
        }
        topics.append(sub);
    }
    for (int i = 0; i < subs.topics.size(); ++i) {
        const WidgetSubscription& old = subs.topics[i];
        const bool reused = i < topics.size() && topics[i].backend == old.backend;
        if (old.backend && !reused) {
            old.backend->removeSubscriber(old.handle);
        }
    }

    // Scalar samples through each Backend's TopicSampleDispatcher, for the
    // requested topics only (once per topic, however many requests name it).
    for (const QPointer<Backend>& backend : std::as_const(subs.connected)) {
        if (backend) {
            TopicSampleDispatcher::of(backend)->remove(widget);
        }
    }
    QSet<QPair<Backend*, quint64>> registered;
    for (int i = 0; i < requests.size(); ++i) {
        Backend* backend = topics[i].backend;
        const QPair<Backend*, quint64> topicKey{
            backend, (quint64(requests[i].sourceId) << 16) | requests[i].topicId};
        if (backend == nullptr || registered.contains(topicKey)) {
            continue;
        }
        registered.insert(topicKey);
        TopicSampleDispatcher::of(backend)->add(
            requests[i].sourceId, requests[i].topicId, widget,
            [consumer](const TelemetryFieldBinding& binding, quint64 timestampUs, double value) {
                consumer->onFieldSample(binding, timestampUs, value);
            });
    }

    for (const QPointer<Backend>& backend : std::as_const(subs.connected)) {
        if (backend && !wanted.contains(backend)) {
            disconnect(backend, nullptr, widget, nullptr);
        }
    }
    for (const QPointer<Backend>& backend : std::as_const(wanted)) {
        if (subs.connected.contains(backend)) {
            continue;
        }
        connect(backend, &Backend::arraySample, widget,
                [consumer](const TelemetryFieldBinding& binding, quint64 timestampUs,
                           const QVector<float>& values) {
                    consumer->onArraySample(binding, timestampUs, values);
                });
        connect(backend, &Backend::textSample, widget,
                [consumer](quint32 sourceId, quint16 topicId, quint64 timestampUs,
                           const QString& text) {
                    consumer->onTextSample(sourceId, topicId, timestampUs, text);
                });
    }
    subs.topics = topics;
    subs.connected = wanted;
}

void MainWindow::refreshWidgetSubscriptions() {
    const QList<DashboardWidget*> widgets = m_widgetSubscriptions.keys();
    for (DashboardWidget* widget : widgets) {
        refreshWidgetSubscription(widget);
    }
    const QList<DashboardWidget*> consumers = m_consumerSubscriptions.keys();
    for (DashboardWidget* widget : consumers) {
        refreshConsumerSubscriptions(widget);
    }
    // A config edit can just as well have re-pointed a terminal widget at a
    // different device -- its inbound wiring needs the same kind of refresh
    // subscriptions just got, see SerialWidgetBridge::refreshTerminalWiring().
    if (m_serialWidgetBridge) {
        m_serialWidgetBridge->refreshTerminalWiring();
    }
    // The same edits change what the live widgets need retained, and the
    // rate override feeds the background subscriptions' rate too.
    syncBackgroundTelemetry(BackgroundSync::Full);
}

void MainWindow::syncBackgroundTelemetry(BackgroundSync mode) {
    const WorkspaceManager& workspaces = WorkspaceManager::instance();
    QHash<TelemetryHistoryKey, int> demand;
    QSet<QString> wanted;
    for (const Workspace& workspace : workspaces.workspaces()) {
        if (workspace.id == workspaces.activeId()) {
            continue;
        }
        const QJsonArray items = workspace.dashboard.value("items").toArray();
        for (const QJsonValue& value : items) {
            bool ok = false;
            const DashboardItem item = dashboardItemFromJson(value.toObject(), &ok);
            const WidgetTopicRequest request = ok ? itemTopicRequest(item) : WidgetTopicRequest{};
            if (request.deviceId.isEmpty() || request.topicId == 0) {
                continue;
            }
            if (isChartTypeId(item.typeId)) {
                addRetentionDemand(demand, request.deviceId, parseChartConfig(item.config));
            } else {
                addRetentionDemand(demand, request.deviceId, parseGaugeConfig(item.config));
            }

            const QString key = workspace.id + QLatin1Char('/') + item.id;
            wanted.insert(key);
            BackgroundSubscription& sub = m_backgroundSubscriptions[key];
            DeviceConnection* connection = m_deviceConnections.value(request.deviceId);
            Backend* backend = connection ? connection->backend() : nullptr;
            if (sub.backend != backend) {
                if (sub.backend) {
                    sub.backend->removeSubscriber(sub.handle);
                }
                sub.handle = 0;
                sub.backend = backend;
            }
            if (backend) {
                sub.handle = backend->updateSubscriber(sub.handle, request.sourceId,
                                                       request.topicId, request.rateMillihz);
            }
        }
    }
    if (mode == BackgroundSync::AddOnly) {
        return;
    }

    for (auto it = m_backgroundSubscriptions.begin(); it != m_backgroundSubscriptions.end();) {
        if (wanted.contains(it.key())) {
            ++it;
            continue;
        }
        if (it->backend) {
            it->backend->removeSubscriber(it->handle);
        }
        it = m_backgroundSubscriptions.erase(it);
    }

    for (auto it = m_widgetSubscriptions.constBegin(); it != m_widgetSubscriptions.constEnd();
         ++it) {
        const QString deviceId =
            m_dashboardGrid->configForWidget(it.key()).value("deviceId").toString();
        if (auto* chart = dynamic_cast<ChartWidgetBase*>(it.key())) {
            addRetentionDemand(demand, deviceId, chart->config());
        } else if (auto* gauge = dynamic_cast<DummyGaugeWidget*>(it.key())) {
            addRetentionDemand(demand, deviceId, gauge->config());
        }
    }
    m_telemetryHistory.setRetention(demand);
}

void MainWindow::seedWidgetFromHistory(DashboardWidget* widget) {
    const QString deviceId = m_dashboardGrid->configForWidget(widget).value("deviceId").toString();
    if (deviceId.isEmpty()) {
        return;
    }
    if (auto* chart = dynamic_cast<ChartWidgetBase*>(widget)) {
        const ChartConfig& config = chart->config();
        chart->seedFromHistory([&](quint16 fieldId) {
            return m_telemetryHistory.buffer({deviceId, config.sourceId, config.topicId, fieldId});
        });
    } else if (auto* gauge = dynamic_cast<DummyGaugeWidget*>(widget)) {
        const GaugeConfig& config = gauge->config();
        gauge->seedFromHistory([&](quint16 fieldId) {
            return m_telemetryHistory.buffer({deviceId, config.sourceId, config.topicId, fieldId});
        });
    }
}

void MainWindow::onWidgetDataCleared(DashboardWidget* widget) {
    const QString deviceId = m_dashboardGrid->configForWidget(widget).value("deviceId").toString();
    if (auto* chart = dynamic_cast<ChartWidgetBase*>(widget)) {
        const ChartConfig& config = chart->config();
        for (const ChartSeriesConfig& series : config.series) {
            m_telemetryHistory.clear({deviceId, config.sourceId, config.topicId, series.fieldId});
        }
    } else if (auto* gauge = dynamic_cast<DummyGaugeWidget*>(widget)) {
        const GaugeConfig& config = gauge->config();
        for (const GaugeSeriesConfig& series : config.series) {
            m_telemetryHistory.clear({deviceId, config.sourceId, config.topicId, series.fieldId});
        }
    }
}

void MainWindow::updateSubscriptionsWorkspace() {
    // Every backend's catalog/subscription/status change lands here; while
    // the table is hidden there is nothing to rebuild. switchToWorkspace()
    // rebuilds it as it is shown.
    if (!m_subscriptionsTable || !m_subscriptionsWorkspaceActive) {
        return;
    }
    const int scrollPosition = m_subscriptionsTable->verticalScrollBar()->value();
    m_subscriptionsTable->setUpdatesEnabled(false);
    m_subscriptionsTable->clear();
    // Resolve names and metrics within each device: topic IDs can repeat
    // across devices and must never share lookup entries.
    for (const Device& device : m_devicesGrid->devices()) {
        DeviceConnection* connection = m_deviceConnections.value(device.id);
        if (!connection) {
            continue;
        }
        Backend* backend = connection->backend();
        QHash<quint64, QString> names;
        QHash<quint64, StatusTopicRecord> statuses;
        for (const auto& topic : backend->catalogTopics()) {
            names.insert(topicStatusKey(topic.sourceId, topic.topicId), topic.name);
        }
        for (const auto& status : backend->topicStatuses()) {
            statuses.insert(topicStatusKey(status.sourceId, status.topicId), status);
        }
        const auto subscriptions = backend->subscriptions();
        if (!subscriptions.isEmpty()) {
            auto* heading = new QTreeWidgetItem(m_subscriptionsTable, {device.name});
            heading->setFirstColumnSpanned(true);
            heading->setTextAlignment(0, Qt::AlignCenter);
            QFont headingFont = m_subscriptionsTable->font();
            headingFont.setBold(true);
            heading->setFont(0, headingFont);
            heading->setSizeHint(0, QSize(0, 56));
            heading->setToolTip(0, device.id);
        }
        for (const auto& state : subscriptions) {
            const auto key = topicStatusKey(state.sourceId, state.topicId);
            const QString raw = QString("0x%1/0x%2")
                                    .arg(state.sourceId, 8, 16, QChar('0'))
                                    .arg(state.topicId, 4, 16, QChar('0'));
            const QString granted = state.effectiveRateMillihz != 0
                                        ? formatRateMillihz(state.effectiveRateMillihz)
                                        : (state.awaitingResult ? tr("Pending") : tr("Not granted"));
            const auto status = statuses.constFind(key);
            // One centered string: name and sample rate only (a placeholder
            // when the catalog has no name). The raw ids and the requested
            // rate go in the tooltip (`detail`).
            auto* row = new QTreeWidgetItem(
                m_subscriptionsTable,
                {tr("%1: %2").arg(names.value(key, tr("Unknown topic")), granted)});
            row->setFirstColumnSpanned(true);
            row->setTextAlignment(0, Qt::AlignCenter);
            QString detail = tr("%1\nRequested: %2\nWidgets: %3")
                                 .arg(raw, formatRateMillihz(state.requestedRateMillihz))
                                 .arg(state.subscriberCount);
            if (status != statuses.constEnd()) {
                detail += tr("\nBytes: %1\nDrops: %2")
                              .arg(status->bytesTotal).arg(status->samplesDroppedTotal);
            }
            row->setToolTip(0, detail);
        }
    }
    if (m_subscriptionsTable->topLevelItemCount() == 0) {
        auto* empty = new QTreeWidgetItem(m_subscriptionsTable,
                                         {tr("No subscriptions")});
        empty->setFirstColumnSpanned(true);
        empty->setTextAlignment(0, Qt::AlignCenter);
        empty->setFlags(Qt::NoItemFlags);
    }
    m_subscriptionsTable->verticalScrollBar()->setValue(scrollPosition);
    m_subscriptionsTable->setUpdatesEnabled(true);
}

QJsonObject MainWindow::resolveWidgetBinding(const QJsonObject& config) const {
    // A widget with several bindings (a TelemetryConsumer, see
    // dashboard/telemetryconsumer.h) keeps each under "bind", as a binding of
    // its own with its own "deviceId" -- resolved one by one, like a widget.
    if (config.value(QLatin1String("bind")).isObject()) {
        QJsonObject bindings = config.value(QLatin1String("bind")).toObject();
        for (auto it = bindings.begin(); it != bindings.end(); ++it) {
            if (it.value().isObject()) {
                it.value() = resolveWidgetBinding(it.value().toObject());
            }
        }
        QJsonObject out = config;
        out[QLatin1String("bind")] = bindings;
        return out;
    }
    const QString deviceId = config.value(QLatin1String("deviceId")).toString();
    if (deviceId.isEmpty() || !config.contains(QLatin1String("topicId")) || !m_devicesGrid) {
        return config;
    }
    const QVector<Device> devices = m_devicesGrid->devices();
    const Device* device = findDevice(devices, deviceId);
    if (device == nullptr) {
        return config;
    }
    const quint32 selfSourceId = deviceSelfSourceId(*device);

    QVector<CatalogTopicInfo> catalog;
    if (DeviceConnection* connection = m_deviceConnections.value(deviceId)) {
        catalog = connection->backend()->catalogTopics();
    }
    if (catalog.isEmpty()) {
        // Not connected (or no manifest yet): what the cache remembers of
        // this device, and of the source the config was last bound to -- the
        // latter is what lets a project saved with ids only gain its names
        // at open, before anything connects.
        const quint32 namedSourceId =
            selfSourceId != 0 ? selfSourceId
                              : ManifestClient::cachedSourceNamed(
                                    device->robotName.isEmpty() ? device->name : device->robotName);
        const quint32 boundSourceId =
            quint32(config.value(QLatin1String("sourceId")).toString("0").toULongLong(nullptr, 0));
        QVector<quint32> sourceIds;
        for (const quint32 sourceId : {namedSourceId, boundSourceId}) {
            if (sourceId != 0 && !sourceIds.contains(sourceId)) {
                sourceIds.append(sourceId);
            }
        }
        for (const quint32 sourceId : sourceIds) {
            QVector<CatalogTopicInfo> cached;
            if (BtpBackend::cachedDescription(sourceId, &cached, nullptr)) {
                catalog += cached;
            }
        }
    }
    return resolveBindingNames(config, catalog, selfSourceId);
}

void MainWindow::resolveDashboardBindings() {
    // Filling in names from a newly arrived catalog is not a user edit.
    const KeepCleanGuard keepClean(this);
    const bool liveChanged = m_dashboardGrid->resolveBindings();

    bool savedChanged = false;
    WorkspaceManager& workspaces = WorkspaceManager::instance();
    const QVector<Workspace> list = workspaces.workspaces();
    for (const Workspace& workspace : list) {
        if (workspace.id == workspaces.activeId()) {
            continue;  // m_dashboardGrid is the live copy of this one
        }
        QJsonObject dashboard = workspace.dashboard;
        QJsonArray items = dashboard.value(QLatin1String("items")).toArray();
        bool changed = false;
        for (int i = 0; i < items.size(); ++i) {
            QJsonObject item = items.at(i).toObject();
            const QJsonObject config = item.value(QLatin1String("config")).toObject();
            const QJsonObject resolved = resolveWidgetBinding(config);
            if (resolved != config) {
                item[QLatin1String("config")] = resolved;
                items[i] = item;
                changed = true;
            }
        }
        if (changed) {
            dashboard[QLatin1String("items")] = items;
            workspaces.setDashboardFor(workspace.id, dashboard);
            savedChanged = true;
        }
    }

    if (liveChanged) {
        refreshWidgetSubscriptions();  // background subscriptions too
        refreshPropertiesPanel();
    } else if (savedChanged) {
        syncBackgroundTelemetry(BackgroundSync::Full);
    }
}

}  // namespace traceview
