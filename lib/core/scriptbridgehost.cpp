#include "core/scriptbridgehost.h"

#include <QJsonArray>
#include <QTimer>
#include <memory>

#include "backend/backend.h"
#include "core/deviceconnection.h"
#include "core/mainwindow.h"
#include "devices/devicesgrid.h"

namespace traceview {

namespace {

// Every sample the device publishes: the robot clamps this to the topic's own
// maximum, and an on-event topic sends each event anyway.
constexpr quint32 kBridgeRateMillihz = 1000U * 1000U;  // 1 kHz

QString topicKey(const QString& device, const QString& topic) {
    return device + QLatin1Char('\n') + topic;
}

}  // namespace

ScriptBridgeHost::ScriptBridgeHost(MainWindow* window)
    : QObject(window),
      m_window(window),
      m_server(new ScriptBridgeServer(this, this)),
      m_resyncTimer(new QTimer(this)) {
    m_resyncTimer->setInterval(1000);
    connect(m_resyncTimer, &QTimer::timeout, this, &ScriptBridgeHost::resync);
}

ScriptBridgeHost::~ScriptBridgeHost() {
    m_server->stop();  // releases every client's subscriptions through unsubscribe()
    for (Topic& topic : m_topics) {
        if (topic.backend) {
            topic.backend->removeSubscriber(topic.handle);
        }
    }
}

bool ScriptBridgeHost::start(quint16 port, QString* error) {
    return m_server->start(port, error);
}

QString ScriptBridgeHost::deviceIdFor(const QString& name) const {
    const QVector<Device> devices = m_window->m_devicesGrid->devices();
    for (const Device& device : devices) {
        if (device.name == name) {
            return device.id;
        }
    }
    for (const Device& device : devices) {
        if (device.name.compare(name, Qt::CaseInsensitive) == 0) {
            return device.id;
        }
    }
    return {};
}

QJsonArray ScriptBridgeHost::listDevices() const {
    QJsonArray result;
    for (const Device& device : m_window->m_devicesGrid->devices()) {
        DeviceConnection* connection = m_window->m_deviceConnections.value(device.id);
        Backend* backend = connection ? connection->backend() : nullptr;
        QJsonArray topics;
        if (backend) {
            for (const CatalogTopicInfo& info : backend->catalogTopics()) {
                QJsonArray fields;
                for (const CatalogTopicField& field : info.fields) {
                    fields.append(field.name);
                }
                topics.append(QJsonObject{{"name", info.name}, {"fields", fields}});
            }
        }
        result.append(QJsonObject{{"name", device.name},
                                  {"connected", connection && connection->isConnected()},
                                  {"topics", topics}});
    }
    return result;
}

QString ScriptBridgeHost::resolve(Topic& topic) {
    const QString id = deviceIdFor(topic.deviceName);
    if (id.isEmpty()) {
        return QStringLiteral("no device named \"%1\" in the project").arg(topic.deviceName);
    }
    DeviceConnection* connection = m_window->m_deviceConnections.value(id);
    Backend* backend = connection ? connection->backend() : nullptr;
    if (!backend) {
        return QStringLiteral("device \"%1\" has no connection").arg(topic.deviceName);
    }
    const CatalogTopicInfo* found = nullptr;
    const QVector<CatalogTopicInfo> catalog = backend->catalogTopics();
    for (const CatalogTopicInfo& info : catalog) {
        if (info.name == topic.topicName) {
            found = &info;
            break;
        }
    }
    if (!found) {
        return connection->isConnected()
                   ? QStringLiteral("device \"%1\" has no topic \"%2\"")
                         .arg(topic.deviceName, topic.topicName)
                   : QStringLiteral("device \"%1\" is not connected").arg(topic.deviceName);
    }
    topic.fieldNames.clear();
    topic.byField.clear();
    for (const CatalogTopicField& field : found->fields) {
        topic.fieldNames.append(field.name);
        topic.byField.insert(field.fieldId, field.name);
    }
    if (topic.backend != backend) {
        if (topic.backend) {
            topic.backend->removeSubscriber(topic.handle);
        }
        topic.backend = backend;
        topic.handle = 0;
        topic.pending = QJsonObject();
        attach(backend);
    }
    const quint32 rate = topic.rateMillihz != 0U ? topic.rateMillihz : kBridgeRateMillihz;
    if (topic.handle == 0 || topic.sourceId != found->sourceId || topic.topicId != found->topicId ||
        topic.sentRateMillihz != rate) {
        topic.sourceId = found->sourceId;
        topic.topicId = found->topicId;
        topic.handle = backend->updateSubscriber(topic.handle, topic.sourceId, topic.topicId, rate);
        topic.sentRateMillihz = rate;
    }
    return {};
}

QString ScriptBridgeHost::subscribe(const QString& device, const QString& topicName,
                                    QStringList* fields, quint32 rateMillihz) {
    const QString key = topicKey(device, topicName);
    const bool existed = m_topics.contains(key);
    Topic& topic = m_topics[key];
    topic.deviceName = device;
    topic.topicName = topicName;
    if (!existed || topic.refs == 0) {
        topic.rateMillihz = rateMillihz;
    } else if (topic.rateMillihz != 0U && (rateMillihz == 0U || rateMillihz > topic.rateMillihz)) {
        topic.rateMillihz = rateMillihz;  // the largest asked (0 = default, the largest of all)
    }
    const QString error = resolve(topic);
    if (!error.isEmpty()) {
        if (!existed) {
            m_topics.remove(key);
        }
        return error;
    }
    ++topic.refs;
    *fields = topic.fieldNames;
    m_resyncTimer->start();
    return {};
}

void ScriptBridgeHost::unsubscribe(const QString& device, const QString& topicName) {
    auto it = m_topics.find(topicKey(device, topicName));
    if (it == m_topics.end() || --it->refs > 0) {
        return;
    }
    if (it->backend) {
        it->backend->removeSubscriber(it->handle);
    }
    m_topics.erase(it);
    if (m_topics.isEmpty()) {
        m_resyncTimer->stop();
    }
}

void ScriptBridgeHost::resync() {
    for (Topic& topic : m_topics) {
        resolve(topic);  // a device that is away just keeps its old Backend
    }
}

void ScriptBridgeHost::attach(Backend* backend) {
    if (m_attached.contains(backend)) {
        return;
    }
    m_attached.insert(backend);
    connect(backend, &QObject::destroyed, this,
            [this, backend] { m_attached.remove(backend); });
    connect(backend, &Backend::fieldSample, this,
            [this, backend](const TelemetryFieldBinding& binding, quint64, double value) {
                onFieldSample(backend, binding, value);
            });
    connect(backend, &Backend::sampleComplete, this,
            [this, backend](quint32 sourceId, quint16 topicId, quint64 timestampUs) {
                onSampleComplete(backend, sourceId, topicId, timestampUs);
            });
}

void ScriptBridgeHost::onFieldSample(Backend* backend, const TelemetryFieldBinding& binding,
                                     double value) {
    if (binding.elementIndex != 0) {
        return;  // arrays: their first element only (protocol v1)
    }
    for (Topic& topic : m_topics) {
        if (topic.backend == backend && topic.sourceId == binding.sourceId &&
            topic.topicId == binding.topicId) {
            const QString name = topic.byField.value(binding.fieldId);
            if (!name.isEmpty()) {
                topic.pending.insert(name, value);
            }
        }
    }
}

void ScriptBridgeHost::onSampleComplete(Backend* backend, quint32 sourceId, quint16 topicId,
                                        quint64 timestampUs) {
    for (Topic& topic : m_topics) {
        if (topic.backend != backend || topic.sourceId != sourceId || topic.topicId != topicId ||
            topic.pending.isEmpty()) {
            continue;
        }
        const QJsonObject values = topic.pending;
        topic.pending = QJsonObject();
        m_server->publishSample(topic.deviceName, topic.topicName, timestampUs, values);
    }
}

void ScriptBridgeHost::sendCommand(const QString& device, const QString& text, int waitMs,
                                   CommandDone done) {
    const QString id = deviceIdFor(device);
    DeviceConnection* connection = id.isEmpty() ? nullptr : m_window->m_deviceConnections.value(id);
    if (!connection || !connection->backend()) {
        done(false, QStringLiteral("no device named \"%1\" in the project").arg(device));
        return;
    }
    if (!connection->isConnected()) {
        done(false, QStringLiteral("device \"%1\" is not connected").arg(device));
        return;
    }
    // runCommand() answers synchronously when the request could not even be
    // sent (no manifest yet, every command slot waiting): that is an error
    // now; any later answer is the device's result.
    struct State {
        bool inCall = true;
        bool failedToSend = false;
        bool answered = false;
        bool ok = false;
        QString result;
    };
    auto state = std::make_shared<State>();
    const qint64 mark = m_window->m_agentFeed.terminalReceived(id);
    const int logsBefore = int(m_window->m_agentFeed.logs(id).size());
    connection->backend()->runCommand(text, [state](bool ok, const QString& output) {
        if (state->inCall && !ok) {
            state->failedToSend = true;
        }
        state->answered = true;
        state->ok = ok;
        state->result = output;
    });
    state->inCall = false;
    if (state->failedToSend) {
        done(false, state->result);
        return;
    }
    if (waitMs <= 0) {
        done(true, QString());
        return;
    }
    QPointer<MainWindow> window(m_window);
    QTimer::singleShot(waitMs, this, [window, id, mark, logsBefore, state, done] {
        if (!window) {
            return;
        }
        QStringList parts;
        if (state->answered && !state->result.trimmed().isEmpty()) {
            parts.append(state->result.trimmed());
        }
        const QString terminal = window->m_agentFeed.terminalSince(id, mark).trimmed();
        if (!terminal.isEmpty()) {
            parts.append(terminal);
        }
        const QVector<DeviceFeedBuffer::LogLine> logs = window->m_agentFeed.logs(id);
        for (int i = qMin(logsBefore, int(logs.size())); i < logs.size(); ++i) {
            parts.append(logs[i].message);
        }
        if (state->answered && !state->ok) {
            done(false, parts.isEmpty() ? QStringLiteral("command failed") : parts.join('\n'));
            return;
        }
        done(true, parts.join('\n'));
    });
}

}  // namespace traceview
