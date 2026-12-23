#pragma once

#include <QByteArray>
#include <QHash>
#include <QString>
#include <QVector>
#include <QWidget>

#include <functional>

#include "devices/device.h"
#include "ota/otaclient.h"

class QProgressBar;
class QPushButton;
class QStackedWidget;
class QTableWidget;
class QTimer;

namespace traceview {

// The OTA tab: every Device in the project, and for each one whether its
// TraceKit recovery answers, what application and recovery it has, and an
// "Upload..." that sends a firmware image to it.
//
// When the device is connected but not in recovery, Upload sends
// `btp -recovery` (recoveryRequested), waits up to kRecoveryWaitMs, then
// uploads. "To app" leaves the recovery without uploading.
//
// Address from otaAddressFor(). Signed with key E from Device::peerPassword,
// asked once per session (memory only) when empty. Polls at 1 Hz while
// visible or waiting.
class OtaTab : public QWidget {
    Q_OBJECT

public:
    explicit OtaTab(QWidget* parent = nullptr);

    // Full replace, called by MainWindow on every device add/remove/update.
    // Session state -- a typed password, an upload in flight or waiting --
    // survives for every device id still present.
    void setDevices(const QVector<Device>& devices);

    // Live state only (connected, reported info): updates that row's
    // device in place, without rebuilding the table.
    void updateDevice(const Device& device);

    // Password -> key E. MainWindow hands in its cached PBKDF2
    // (MainWindow::channelKeyFor): the derivation is deliberately slow.
    void setKeyProvider(std::function<QByteArray(const QString& password)> provider);

    // Starts/stops the 1 Hz poll; turning it on also polls once at once.
    void setActive(bool active);

    // Device::id of the selected row, or empty -- for the shared Remove
    // Device action.
    QString selectedDeviceId() const;

    // Polls every row with an address now.
    void refreshNow();

    // Upload... once a file is chosen: asks what is still missing (the
    // password, leave to restart the device) and sends it.
    void uploadFile(const QString& deviceId, const QString& filePath);

    // An upload that closing the tab would cut short.
    bool uploading() const { return !m_waiting.isEmpty() || !m_uploading.isEmpty(); }

    // How long an upload waits for a device sent `btp -recovery` to answer
    // as a recovery: the restart plus joining Wi-Fi.
    static constexpr int kRecoveryWaitMs = 90000;
    void setRecoveryWait(int ms) { m_recoveryWaitMs = ms; }

signals:
    void selectionChanged();
    // MainWindow sends `btp -recovery` to this device's connection.
    void recoveryRequested(const QString& deviceId);
    // A one-line outcome for the status bar ("estacao: running 1.3.0").
    void statusMessage(const QString& text);

private:
    struct RowWidgets {
        QStackedWidget* uploadStack = nullptr;
        QPushButton* uploadButton = nullptr;
        QProgressBar* progressBar = nullptr;
        QPushButton* toAppButton = nullptr;
        QPushButton* cancelButton = nullptr;  // in place of toAppButton while busy
    };
    // An upload waiting for its device to restart into the recovery.
    struct Waiting {
        QString address;  // known when it started: the connection that told it is gone now
        QString filePath;
        QByteArray keyE;
        qint64 deadlineMs = 0;
    };

    void onStatusChecked(const QString& deviceId, bool reachable, const RecoveryStatus& status,
                         const QString& errorMessage);
    void showStatus(int row, bool reachable, const RecoveryStatus& status,
                    const QString& errorMessage);
    void onUploadProgress(const QString& deviceId, qint64 sent, qint64 total);
    void onUploadFinished(const QString& deviceId, bool success, const QString& message,
                          OtaFailure failure);
    void onRebootFinished(const QString& deviceId, bool success, const QString& message,
                          OtaFailure failure);
    void startUpload(const QString& deviceId);
    void rebootToApp(const QString& deviceId);
    void beginUpload(const QString& deviceId, const QString& address, const QString& filePath,
                     const QByteArray& keyE);
    // Gives up on the uploads whose device did not reach the recovery in time.
    void expireWaiting();
    void rememberEndpoint(const Device& device);
    QString addressOf(const Device& device) const;
    void cancelUpload(const QString& deviceId);
    static void setRowBusy(const RowWidgets& widgets, bool busy);
    void finishRow(const QString& deviceId);
    // Key E for this device, asking for the password when none is known.
    // Empty (and `cancelled` true) when the user cancels the prompt.
    QByteArray keyFor(const Device& device, bool* cancelled);
    const Device* deviceById(const QString& deviceId) const;

    QTableWidget* m_table;
    OtaClient* m_client;
    QTimer* m_pollTimer;
    std::function<QByteArray(const QString&)> m_keyProvider;

    QVector<Device> m_devices;                // parallel to m_table's rows
    QHash<QString, int> m_rowByDeviceId;      // Device::id -> row index
    QHash<QString, RowWidgets> m_rowWidgets;  // Device::id -> that row's cell widgets
    int m_recoveryWaitMs = kRecoveryWaitMs;
    QHash<QString, QString> m_lastEndpoints;        // last reportedOtaEndpoint() of each device
    QHash<QString, QString> m_sessionPasswords;     // typed in the prompt, memory only
    QHash<QString, RecoveryStatus> m_inRecovery;    // last status of rows answering as a recovery
    QHash<QString, bool> m_uploading;               // an upload (or reboot) in flight
    QHash<QString, Waiting> m_waiting;              // uploads waiting for the recovery
};

}  // namespace traceview
