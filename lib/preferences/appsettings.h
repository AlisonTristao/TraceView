#pragma once

#include <QByteArray>
#include <QHash>
#include <QMutex>
#include <QObject>
#include <QString>
#include <QVariant>

namespace traceview {

// Central, typed home for preferences that affect more than one UI surface.
// Appearance keeps using its dedicated managers because themes, fonts and
// translators have their own application-wide apply paths.
class AppSettings : public QObject {
    Q_OBJECT

public:
    // Stored as an int in QSettings: append new profiles at the end so a
    // saved value keeps meaning the same profile.
    enum class RenderProfile { Low, Medium, High, Custom, ExtraHigh };
    // Which notifications float over the dashboard as cards; every one of
    // them lands behind the bell either way (NotificationPanel). Stored as
    // an int: append only.
    enum class NotificationPopups { All, BellOnly };
    // A pinned notification panel docked to an edge either floats over the
    // dashboard like the other panels (Overlay) or takes its strip away
    // from the canvas, which then shrinks so nothing is hidden (Push).
    enum class NotificationPinStyle { Overlay, Push };

    static AppSettings& instance();

    RenderProfile renderProfile() const;
    int customRenderFps() const;
    int repaintIntervalMs() const;

    // When enabled, replaces every widget's requested rate at subscribe time
    // (the topic still clamps it).
    bool subscribeRateOverrideEnabled() const;
    int subscribeRateOverrideHz() const;

    int recentProjectsLimit() const;
    bool autoConnectOnProjectOpen() const;

    int terminalScrollbackLines() const;
    bool terminalWordWrap() const;
    bool terminalAutoScroll() const;
    bool terminalCursorBlink() const;

    bool autoReconnect() const;
    int reconnectIntervalSeconds() const;

    // Manifest cache (BTP 2.48.0, protocol/manifeststore.h): keep each
    // device's manifest on disk so the next session asks "still revision N?"
    // and gets a tiny NOT_MODIFIED instead of the whole catalog. On by default.
    bool manifestCacheEnabled() const;
    // Direct TCP/BLE only: skip the question when HELLO_RESULT reports the
    // cached revision. Off by default: the answer refreshes the device info.
    bool manifestCacheSkipOnHello() const;
    // SerialManager hex-dumps every byte to the app log. For debugging only:
    // telemetry fills the file fast.
    bool verboseSerialLogging() const;

    // Whether AI assistants (Claude and other MCP clients, via `TraceView
    // --mcp`) may drive this app -- see docs/MCP.md. Off by default: turning
    // it on is the user's consent to being driven.
    bool agentBridgeEnabled() const;
    // Whether they may right now: agentBridgeEnabled(), or
    // allowAgentBridgeThisRun() and not turned off since.
    bool agentBridgeActive() const;
    // Whether an AI assistant's hardware access and destructive actions go
    // through without asking. Deliberately not in the update_settings tool's
    // list: only the user can grant it, never the assistant itself.
    bool agentAutoApprove() const;
    // The script bridge: a TCP port on 127.0.0.1 where external programs
    // (a C controller, MATLAB, Python) read live telemetry and send commands
    // -- see docs/SCRIPT_BRIDGE.md. Off by default; on means reading and
    // controlling. Port 1024..65535, default 5170.
    bool scriptBridgeEnabled() const;
    int scriptBridgePort() const;

    int frameLogCapacity() const;
    int notificationHistoryCapacity() const;

    // Default BellOnly with errors still popping up: the dashboard stays
    // clear, and only what needs attention interrupts it.
    NotificationPopups notificationPopups() const;
    // In BellOnly mode, whether Error notifications still pop up as cards.
    bool notificationErrorPopups() const;
    NotificationPinStyle notificationPinStyle() const;
    // The panel stays open (and comes back open on the next start).
    bool notificationPanelPinned() const;
    // Each notification is deleted this many seconds after it arrived
    // (0..kMaxNotificationAutoDeleteSeconds); 0, the default, keeps them.
    static constexpr int kMaxNotificationAutoDeleteSeconds = 86400;
    int notificationAutoDeleteSeconds() const;

    bool updateAutoCheckEnabled() const;
    qint64 updateLastCheckEpochMs() const;

    // App-wide chart style id (dashboard/widgets/chartstyle.h ChartStyleId),
    // used by charts left at "App default". A string to avoid a dependency.
    QString chartStyleId() const;
    // App-wide control style id (dashboard/widgets/controlstyle.h).
    QString controlStyleId() const;

    void setRenderProfile(RenderProfile profile);
    void setCustomRenderFps(int fps);
    void setSubscribeRateOverrideEnabled(bool enabled);
    void setSubscribeRateOverrideHz(int hz);
    void setRecentProjectsLimit(int limit);
    void setAutoConnectOnProjectOpen(bool enabled);
    void setTerminalScrollbackLines(int lines);
    void setTerminalWordWrap(bool enabled);
    void setTerminalAutoScroll(bool enabled);
    void setTerminalCursorBlink(bool enabled);
    void setAutoReconnect(bool enabled);
    void setReconnectIntervalSeconds(int seconds);
    void setManifestCacheEnabled(bool enabled);
    void setManifestCacheSkipOnHello(bool skip);
    void setVerboseSerialLogging(bool enabled);
    // Off also ends an access that was only on for this run.
    void setAgentBridgeEnabled(bool enabled);
    // Access for this run only (TraceView started with --agent-bridge), not
    // stored.
    void allowAgentBridgeThisRun();
    void setAgentAutoApprove(bool enabled);
    void setScriptBridgeEnabled(bool enabled);
    void setScriptBridgePort(int port);
    void setFrameLogCapacity(int entries);
    void setNotificationHistoryCapacity(int entries);
    void setNotificationPopups(NotificationPopups popups);
    void setNotificationErrorPopups(bool enabled);
    void setNotificationPinStyle(NotificationPinStyle style);
    void setNotificationPanelPinned(bool pinned);
    void setNotificationAutoDeleteSeconds(int seconds);

    void setUpdateAutoCheckEnabled(bool enabled);
    void setUpdateLastCheckEpochMs(qint64 epochMs);

    void setChartStyleId(const QString& id);
    void setControlStyleId(const QString& id);

signals:
    void dashboardPreferencesChanged();
    void generalPreferencesChanged();
    void terminalPreferencesChanged();
    void connectionPreferencesChanged();
    void agentPreferencesChanged();
    // Its own signal rather than dashboardPreferencesChanged(): charts only
    // need a repaint, not the resubscribe that one triggers.
    void chartStyleChanged();
    void controlStyleChanged();
    void notificationPreferencesChanged();

private:
    AppSettings();

    int value(const char* key, int fallback, int minimum, int maximum) const;
    void setValue(const char* key, int value);

    // Cached reads: hot paths read these per paint or serial chunk. Only this
    // class writes the keys, so the cache stays exact.
    QVariant stored(const char* key, const QVariant& fallback) const;
    void store(const char* key, const QVariant& value);

    mutable QMutex m_cacheMutex;  // the Android serial transport may read off the UI thread
    mutable QHash<QByteArray, QVariant> m_cache;
    bool m_agentBridgeThisRun = false;
};

}  // namespace traceview
