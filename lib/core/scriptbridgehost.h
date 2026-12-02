#pragma once

#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QString>

#include "agent/scriptbridgeserver.h"
#include "telemetry/telemetrybinding.h"

class QTimer;

namespace traceview {

class Backend;
class MainWindow;

// MainWindow's side of the script bridge (agent/scriptbridgeserver.h):
// resolves device and topic names against the project and the devices'
// manifests, holds one Backend subscription per (device, topic) some client
// wants, folds each sample's fieldSample()s into one object and hands it to
// the server on Backend::sampleComplete(), and sends commands through
// Backend::runCommand() (no log line or status message per command, so a
// 50 Hz loop doesn't flood the log panel and the notifications).
class ScriptBridgeHost : public QObject, public ScriptBridgeBackend {
    Q_OBJECT

public:
    explicit ScriptBridgeHost(MainWindow* window);
    ~ScriptBridgeHost() override;

    bool start(quint16 port, QString* error);
    ScriptBridgeServer* server() const {
        return m_server;
    }

    QJsonArray listDevices() const override;
    QString subscribe(const QString& device, const QString& topic, QStringList* fields,
                      quint32 rateMillihz) override;
    void unsubscribe(const QString& device, const QString& topic) override;
    void sendCommand(const QString& device, const QString& text, int waitMs,
                     CommandDone done) override;

private:
    // One (device, topic) some client subscribed, by name.
    struct Topic {
        QString deviceName;
        QString topicName;
        int refs = 0;
        QPointer<Backend> backend;
        quint64 handle = 0;
        quint32 sourceId = 0;
        quint16 topicId = 0;
        quint32 rateMillihz = 0;          // asked by the clients (the largest); 0 = default
        quint32 sentRateMillihz = 0;      // rate of the subscription in force
        QStringList fieldNames;           // manifest order
        QHash<quint16, QString> byField;  // fieldId -> name
        QJsonObject pending;              // the sample being assembled
    };

    // The project device called `name` (exact, else case-insensitive), or
    // an empty id.
    QString deviceIdFor(const QString& name) const;
    // Points `topic` at its device's current Backend and topic ids,
    // (re)subscribing when they changed. Empty on success, else why not.
    QString resolve(Topic& topic);
    void resync();
    void attach(Backend* backend);
    void onFieldSample(Backend* backend, const TelemetryFieldBinding& binding, double value);
    void onSampleComplete(Backend* backend, quint32 sourceId, quint16 topicId,
                          quint64 timestampUs);

    MainWindow* m_window;
    ScriptBridgeServer* m_server;
    QHash<QString, Topic> m_topics;  // "<device>\n<topic>"
    QSet<Backend*> m_attached;
    // Re-resolves the subscriptions every second, so a rebuilt device
    // connection (new Backend) or a late manifest is picked up.
    QTimer* m_resyncTimer;
};

}  // namespace traceview
