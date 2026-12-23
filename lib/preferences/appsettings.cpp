#include "preferences/appsettings.h"

#include <QMutexLocker>
#include <QSettings>
#include <QtMath>

namespace traceview {

namespace {
constexpr char kRenderProfileKey[] = "dashboard/renderProfile";
constexpr char kCustomRenderFpsKey[] = "dashboard/customRenderFps";
constexpr char kSubscribeRateOverrideEnabledKey[] = "dashboard/subscribeRateOverrideEnabled";
constexpr char kSubscribeRateOverrideHzKey[] = "dashboard/subscribeRateOverrideHz";
constexpr char kRecentProjectsLimitKey[] = "general/recentProjectsLimit";
constexpr char kAutoConnectOnProjectOpenKey[] = "connections/autoConnectOnProjectOpen";
constexpr char kTerminalScrollbackLinesKey[] = "terminal/scrollbackLines";
constexpr char kTerminalWordWrapKey[] = "terminal/wordWrap";
constexpr char kTerminalAutoScrollKey[] = "terminal/autoScroll";
constexpr char kTerminalCursorBlinkKey[] = "terminal/cursorBlink";
constexpr char kAutoReconnectKey[] = "connections/autoReconnect";
constexpr char kReconnectIntervalSecondsKey[] = "connections/reconnectIntervalSeconds";
constexpr char kManifestCacheEnabledKey[] = "connections/manifestCacheEnabled";
constexpr char kManifestCacheSkipOnHelloKey[] = "connections/manifestCacheSkipOnHello";
constexpr char kVerboseSerialLoggingKey[] = "connections/verboseSerialLogging";
constexpr char kAgentBridgeEnabledKey[] = "connections/agentBridgeEnabled";
constexpr char kAgentAutoApproveKey[] = "connections/agentAutoApprove";
constexpr char kScriptBridgeEnabledKey[] = "connections/scriptBridgeEnabled";
constexpr char kScriptBridgePortKey[] = "connections/scriptBridgePort";
constexpr char kFrameLogCapacityKey[] = "diagnostics/frameLogCapacity";
constexpr char kNotificationHistoryCapacityKey[] = "diagnostics/notificationHistoryCapacity";
constexpr char kNotificationPopupsKey[] = "notifications/popups";
constexpr char kNotificationErrorPopupsKey[] = "notifications/errorPopups";
constexpr char kNotificationPinStyleKey[] = "notifications/pinStyle";
constexpr char kNotificationPanelPinnedKey[] = "notifications/panelPinned";
constexpr char kNotificationAutoDeleteSecondsKey[] = "notifications/autoDeleteSeconds";
constexpr char kUpdateAutoCheckEnabledKey[] = "updates/autoCheckEnabled";
constexpr char kUpdateLastCheckEpochMsKey[] = "updates/lastCheckEpochMs";
constexpr char kChartStyleKey[] = "appearance/chartStyle";
constexpr char kControlStyleKey[] = "appearance/controlStyle";

constexpr int kLowFps = 30;
constexpr int kMediumFps = 60;
constexpr int kHighFps = 120;
constexpr int kExtraHighFps = 240;
}  // namespace

AppSettings& AppSettings::instance() {
    static AppSettings settings;
    return settings;
}

AppSettings::AppSettings() = default;

AppSettings::RenderProfile AppSettings::renderProfile() const {
    const int stored = value(kRenderProfileKey, int(RenderProfile::Medium), int(RenderProfile::Low),
                             int(RenderProfile::ExtraHigh));
    return static_cast<RenderProfile>(stored);
}

int AppSettings::customRenderFps() const {
    return value(kCustomRenderFpsKey, kMediumFps, 1, 240);
}

QString AppSettings::chartStyleId() const {
    return stored(kChartStyleKey, QStringLiteral("dashboard")).toString();
}

void AppSettings::setChartStyleId(const QString& id) {
    if (id == chartStyleId()) {
        return;
    }
    store(kChartStyleKey, id);
    emit chartStyleChanged();
}

QString AppSettings::controlStyleId() const {
    return stored(kControlStyleKey, QStringLiteral("dashboard")).toString();
}

void AppSettings::setControlStyleId(const QString& id) {
    if (id == controlStyleId()) {
        return;
    }
    store(kControlStyleKey, id);
    emit controlStyleChanged();
}

int AppSettings::repaintIntervalMs() const {
    int fps = kMediumFps;
    switch (renderProfile()) {
        case RenderProfile::Low:
            fps = kLowFps;
            break;
        case RenderProfile::Medium:
            fps = kMediumFps;
            break;
        case RenderProfile::High:
            fps = kHighFps;
            break;
        case RenderProfile::ExtraHigh:
            fps = kExtraHighFps;
            break;
        case RenderProfile::Custom:
            fps = customRenderFps();
            break;
    }
    return qMax(1, qRound(1000.0 / fps));
}

bool AppSettings::subscribeRateOverrideEnabled() const {
    return stored(kSubscribeRateOverrideEnabledKey, false).toBool();
}

int AppSettings::subscribeRateOverrideHz() const {
    return value(kSubscribeRateOverrideHzKey, 10, 1, 1000);
}

int AppSettings::recentProjectsLimit() const {
    return value(kRecentProjectsLimitKey, 10, 1, 50);
}

bool AppSettings::autoConnectOnProjectOpen() const {
    return stored(kAutoConnectOnProjectOpenKey, true).toBool();
}

int AppSettings::terminalScrollbackLines() const {
    return value(kTerminalScrollbackLinesKey, 10000, 100, 100000);
}

bool AppSettings::terminalWordWrap() const {
    return stored(kTerminalWordWrapKey, true).toBool();
}

bool AppSettings::terminalAutoScroll() const {
    return stored(kTerminalAutoScrollKey, true).toBool();
}

bool AppSettings::terminalCursorBlink() const {
    return stored(kTerminalCursorBlinkKey, true).toBool();
}

bool AppSettings::autoReconnect() const {
    return stored(kAutoReconnectKey, true).toBool();
}

int AppSettings::reconnectIntervalSeconds() const {
    return value(kReconnectIntervalSecondsKey, 3, 1, 60);
}

bool AppSettings::manifestCacheEnabled() const {
    return stored(kManifestCacheEnabledKey, true).toBool();
}

bool AppSettings::manifestCacheSkipOnHello() const {
    return stored(kManifestCacheSkipOnHelloKey, false).toBool();
}

bool AppSettings::verboseSerialLogging() const {
    return stored(kVerboseSerialLoggingKey, false).toBool();
}

int AppSettings::frameLogCapacity() const {
    return value(kFrameLogCapacityKey, 2000, 100, 50000);
}

int AppSettings::notificationHistoryCapacity() const {
    return value(kNotificationHistoryCapacityKey, 500, 100, 10000);
}

AppSettings::NotificationPopups AppSettings::notificationPopups() const {
    return NotificationPopups(value(kNotificationPopupsKey, int(NotificationPopups::BellOnly),
                                    int(NotificationPopups::All), int(NotificationPopups::BellOnly)));
}

bool AppSettings::notificationErrorPopups() const {
    return stored(kNotificationErrorPopupsKey, true).toBool();
}

AppSettings::NotificationPinStyle AppSettings::notificationPinStyle() const {
    return NotificationPinStyle(value(kNotificationPinStyleKey, int(NotificationPinStyle::Push),
                                      int(NotificationPinStyle::Overlay),
                                      int(NotificationPinStyle::Push)));
}

bool AppSettings::notificationPanelPinned() const {
    return stored(kNotificationPanelPinnedKey, false).toBool();
}

int AppSettings::notificationAutoDeleteSeconds() const {
    return value(kNotificationAutoDeleteSecondsKey, 0, 0, kMaxNotificationAutoDeleteSeconds);
}

bool AppSettings::updateAutoCheckEnabled() const {
    return stored(kUpdateAutoCheckEnabledKey, true).toBool();
}

qint64 AppSettings::updateLastCheckEpochMs() const {
    return stored(kUpdateLastCheckEpochMsKey, 0).toLongLong();
}

void AppSettings::setRenderProfile(RenderProfile profile) {
    setValue(kRenderProfileKey, int(profile));
    emit dashboardPreferencesChanged();
}

void AppSettings::setCustomRenderFps(int fps) {
    setValue(kCustomRenderFpsKey, qBound(1, fps, 240));
    if (renderProfile() == RenderProfile::Custom) {
        emit dashboardPreferencesChanged();
    }
}

void AppSettings::setSubscribeRateOverrideEnabled(bool enabled) {
    store(kSubscribeRateOverrideEnabledKey, enabled);
    emit dashboardPreferencesChanged();
}

void AppSettings::setSubscribeRateOverrideHz(int hz) {
    setValue(kSubscribeRateOverrideHzKey, qBound(1, hz, 1000));
    if (subscribeRateOverrideEnabled()) {
        emit dashboardPreferencesChanged();
    }
}

void AppSettings::setRecentProjectsLimit(int limit) {
    setValue(kRecentProjectsLimitKey, qBound(1, limit, 50));
    emit generalPreferencesChanged();
}

void AppSettings::setAutoConnectOnProjectOpen(bool enabled) {
    store(kAutoConnectOnProjectOpenKey, enabled);
    emit generalPreferencesChanged();
}

void AppSettings::setTerminalScrollbackLines(int lines) {
    setValue(kTerminalScrollbackLinesKey, qBound(100, lines, 100000));
    emit terminalPreferencesChanged();
}

void AppSettings::setTerminalWordWrap(bool enabled) {
    store(kTerminalWordWrapKey, enabled);
    emit terminalPreferencesChanged();
}

void AppSettings::setTerminalAutoScroll(bool enabled) {
    store(kTerminalAutoScrollKey, enabled);
    emit terminalPreferencesChanged();
}

void AppSettings::setTerminalCursorBlink(bool enabled) {
    store(kTerminalCursorBlinkKey, enabled);
    emit terminalPreferencesChanged();
}

void AppSettings::setAutoReconnect(bool enabled) {
    store(kAutoReconnectKey, enabled);
    emit connectionPreferencesChanged();
}

void AppSettings::setManifestCacheEnabled(bool enabled) {
    store(kManifestCacheEnabledKey, enabled);
    emit connectionPreferencesChanged();
}

void AppSettings::setManifestCacheSkipOnHello(bool skip) {
    store(kManifestCacheSkipOnHelloKey, skip);
    emit connectionPreferencesChanged();
}

void AppSettings::setReconnectIntervalSeconds(int seconds) {
    setValue(kReconnectIntervalSecondsKey, qBound(1, seconds, 60));
    emit connectionPreferencesChanged();
}

bool AppSettings::agentBridgeEnabled() const {
    return stored(kAgentBridgeEnabledKey, false).toBool();
}

void AppSettings::setAgentBridgeEnabled(bool enabled) {
    if (enabled == agentBridgeEnabled() && (enabled || !m_agentBridgeThisRun)) {
        return;
    }
    if (!enabled) {
        m_agentBridgeThisRun = false;
    }
    store(kAgentBridgeEnabledKey, enabled);
    emit agentPreferencesChanged();
}

bool AppSettings::agentBridgeActive() const {
    return m_agentBridgeThisRun || agentBridgeEnabled();
}

void AppSettings::allowAgentBridgeThisRun() {
    if (m_agentBridgeThisRun) {
        return;
    }
    m_agentBridgeThisRun = true;
    emit agentPreferencesChanged();
}

bool AppSettings::agentAutoApprove() const {
    return stored(kAgentAutoApproveKey, false).toBool();
}

void AppSettings::setAgentAutoApprove(bool enabled) {
    if (enabled == agentAutoApprove()) {
        return;
    }
    store(kAgentAutoApproveKey, enabled);
    emit agentPreferencesChanged();
}

bool AppSettings::scriptBridgeEnabled() const {
    return stored(kScriptBridgeEnabledKey, false).toBool();
}

void AppSettings::setScriptBridgeEnabled(bool enabled) {
    if (enabled == scriptBridgeEnabled()) {
        return;
    }
    store(kScriptBridgeEnabledKey, enabled);
    emit agentPreferencesChanged();
}

int AppSettings::scriptBridgePort() const {
    return value(kScriptBridgePortKey, 5170, 1024, 65535);
}

void AppSettings::setScriptBridgePort(int port) {
    port = qBound(1024, port, 65535);
    if (port == scriptBridgePort()) {
        return;
    }
    store(kScriptBridgePortKey, port);
    emit agentPreferencesChanged();
}

void AppSettings::setVerboseSerialLogging(bool enabled) {
    store(kVerboseSerialLoggingKey, enabled);
    emit connectionPreferencesChanged();
}

void AppSettings::setFrameLogCapacity(int entries) {
    setValue(kFrameLogCapacityKey, qBound(100, entries, 50000));
}

void AppSettings::setNotificationHistoryCapacity(int entries) {
    setValue(kNotificationHistoryCapacityKey, qBound(100, entries, 10000));
}

void AppSettings::setNotificationPopups(NotificationPopups popups) {
    if (popups == notificationPopups()) return;
    store(kNotificationPopupsKey, int(popups));
    emit notificationPreferencesChanged();
}

void AppSettings::setNotificationErrorPopups(bool enabled) {
    if (enabled == notificationErrorPopups()) return;
    store(kNotificationErrorPopupsKey, enabled);
    emit notificationPreferencesChanged();
}

void AppSettings::setNotificationPinStyle(NotificationPinStyle style) {
    if (style == notificationPinStyle()) return;
    store(kNotificationPinStyleKey, int(style));
    emit notificationPreferencesChanged();
}

void AppSettings::setNotificationPanelPinned(bool pinned) {
    if (pinned == notificationPanelPinned()) return;
    store(kNotificationPanelPinnedKey, pinned);
    emit notificationPreferencesChanged();
}

void AppSettings::setNotificationAutoDeleteSeconds(int seconds) {
    seconds = qBound(0, seconds, kMaxNotificationAutoDeleteSeconds);
    if (seconds == notificationAutoDeleteSeconds()) return;
    store(kNotificationAutoDeleteSecondsKey, seconds);
    emit notificationPreferencesChanged();
}

void AppSettings::setUpdateAutoCheckEnabled(bool enabled) {
    store(kUpdateAutoCheckEnabledKey, enabled);
}

void AppSettings::setUpdateLastCheckEpochMs(qint64 epochMs) {
    store(kUpdateLastCheckEpochMsKey, epochMs);
}

int AppSettings::value(const char* key, int fallback, int minimum, int maximum) const {
    return qBound(minimum, stored(key, fallback).toInt(), maximum);
}

void AppSettings::setValue(const char* key, int settingValue) {
    store(key, settingValue);
}

QVariant AppSettings::stored(const char* key, const QVariant& fallback) const {
    const QByteArray cacheKey(key);
    {
        const QMutexLocker lock(&m_cacheMutex);
        const auto it = m_cache.constFind(cacheKey);
        if (it != m_cache.constEnd()) {
            return it.value().isValid() ? it.value() : fallback;
        }
    }
    // An absent key is cached as an invalid QVariant, so the fallback (which
    // differs per call site only in theory) is still applied on every read.
    const QVariant fromDisk = QSettings().value(QLatin1String(key));
    const QMutexLocker lock(&m_cacheMutex);
    m_cache.insert(cacheKey, fromDisk);
    return fromDisk.isValid() ? fromDisk : fallback;
}

void AppSettings::store(const char* key, const QVariant& settingValue) {
    QSettings().setValue(QLatin1String(key), settingValue);
    const QMutexLocker lock(&m_cacheMutex);
    m_cache.insert(QByteArray(key), settingValue);
}

}  // namespace traceview
