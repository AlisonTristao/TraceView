#pragma once

#include <QByteArray>
#include <QHash>
#include <QHostAddress>
#include <QMetaType>
#include <QObject>
#include <QPair>
#include <QString>
#include <QUrl>

#include <functional>

class QNetworkAccessManager;
class QNetworkReply;

namespace traceview {

class MdnsResolver;
struct Device;

// What a TraceKit recovery says about itself in GET /status (TraceKit
// recovery/main/main.cpp, handle_status). Only meaningful when the request
// reached a recovery -- see OtaClient::statusChecked.
struct RecoveryStatus {
    QString name;              // the device's name (also its <name>.local)
    QString chip;              // "esp32s3", ...
    QString recoveryVersion;   // the recovery firmware's own version
    QString reason;            // why it is in the recovery: "requested", "crash_loop", ...
    bool appValid = false;     // a bootable application is in the app partition
    QString appProject;        // that application's project name and version
    QString appVersion;
    bool otaReady = false;     // false while an upload is already being written
    bool authRequired = true;  // "hmac-sha256"; false only on a DEVELOPMENT recovery
    qint64 maxSize = 0;        // the app partition's size: the largest image accepted
    QByteArray nonce;          // 16 octets, for the next signed request
    QString ownNetwork;        // the recovery's own Wi-Fi ("btp-<name>"), when it raised one
    // "encodings" has "deflate": /update takes the image as a zlib stream
    // (X-OTA-Encoding/X-OTA-Size). False on a recovery older than that.
    bool acceptsDeflate = false;
};

// Why an upload or a reboot failed, for callers that react to the cause (the
// message is translated text for the user).
enum class OtaFailure {
    None,         // it did not fail
    BadPassword,  // the recovery refused the signature: key E is wrong
    Cancelled,    // cancelUpload()
    Other,
};

// The address the OTA tab talks to for `device`: its own otaAddress when the
// user set one, else the endpoint the device announced in its manifest
// (source_info "ota_endpoint", which TraceKit fills in), else the TCP host it
// connects through, else where its recovery already answered. Empty when none
// of those exists.
//
// The announced endpoint goes away with the connection, i.e. as soon as the
// device restarts into the recovery: a caller that follows it there keeps the
// last reportedOtaEndpoint() and passes it as `lastEndpoint`, the last resort.
QString otaAddressFor(const Device& device, const QString& lastEndpoint = QString());

// The device's own "ota_endpoint", empty while it has reported none.
QString reportedOtaEndpoint(const Device& device);

// HTTP client for the TraceKit recovery -- the firmware a TraceKit device
// restarts into on `btp -recovery`, a crash loop, or a failed update: GET
// /status to poll it, POST /update to send an application image and POST
// /reboot to go back to the application. Both POSTs are signed with key E
// (ota/otaauth.h) over a nonce fetched right before them, so each upload or
// reboot costs one extra GET.
//
// Requests are keyed by Device::id. A checkStatus() while one is in flight
// joins it instead of restarting it: OtaTab polls every second and a request
// may take four (kStatusTimeoutMs).
//
// *.local addresses go through MdnsResolver first, cached kMdnsCacheTtlMs.
class OtaClient : public QObject {
    Q_OBJECT

public:
    explicit OtaClient(QObject* parent = nullptr);

    // GET /status. Ends in exactly one statusChecked(), errors included.
    void checkStatus(const QString& deviceId, const QString& address);

    // True while `deviceId` has a status request (or the mDNS resolution
    // that precedes one) outstanding.
    bool statusRequestInFlight(const QString& deviceId) const;

    // Checks the ESP image fits, fetches a nonce and POSTs it signed with
    // `keyE` (deflated when accepted; progress then counts compressed bytes;
    // the signature is over the image). One uploadFinished() at the end; on
    // success the recovery boots the new application.
    void uploadFirmware(const QString& deviceId, const QString& address, const QByteArray& keyE,
                        const QString& filePath);

    // Stops an upload on its way: uploadFinished() with OtaFailure::Cancelled,
    // or nothing when none runs.
    void cancelUpload(const QString& deviceId);

    // How long an upload may go without a byte moving, the wait for the
    // recovery's final answer included, before it fails.
    void setUploadTimeout(int ms) { m_uploadTimeoutMs = ms; }

    // POST /reboot: leave the recovery for the application already in the
    // app partition. Exactly one rebootFinished().
    void rebootToApp(const QString& deviceId, const QString& address, const QByteArray& keyE);

    // The body sent for `image` to a recovery that accepts deflate: the
    // image as a zlib stream (RFC 1950, HTTP's "deflate"). Empty when
    // compressing does not make it smaller.
    static QByteArray deflateImage(const QByteArray& image);

    // Every image this client sends must start with this byte (the ESP
    // application image magic) -- anything else is refused before upload.
    static constexpr unsigned char kImageMagic = 0xE9;

signals:
    // reachable only when a TraceKit recovery answered. Otherwise
    // errorMessage tells "Host not found", "Connection refused" (the
    // application is running) or a timeout apart.
    void statusChecked(const QString& deviceId, bool reachable,
                       const traceview::RecoveryStatus& status, const QString& errorMessage);

    void uploadProgress(const QString& deviceId, qint64 sent, qint64 total);

    // message is the recovery's own reply ("OK. Rebooting into ..." on
    // success, the reason on a refusal: bad signature, image too large...)
    // or a human-readable failure found before or while sending.
    void uploadFinished(const QString& deviceId, bool success, const QString& message,
                        traceview::OtaFailure failure);
    void rebootFinished(const QString& deviceId, bool success, const QString& message,
                        traceview::OtaFailure failure);

private:
    using HostContinuation = std::function<void(const QString& host)>;
    using StatusContinuation =
        std::function<void(bool ok, const RecoveryStatus& status, const QString& error)>;

    QUrl buildUrl(const QString& host, const QString& path) const;
    // Runs `then` with a host QNetworkAccessManager can use: the address
    // itself, a cached/fresh mDNS answer, or -- when our query gets no
    // answer -- the plain name for the OS resolver to try.
    void withHost(const QString& requestId, const QString& address, HostContinuation then);
    // GET /status and parse it; `then` runs exactly once. `reply` (optional)
    // receives the request so the caller can track or abort it.
    QNetworkReply* fetchStatus(const QString& host, StatusContinuation then);
    // Forgets an upload without reporting it; false when none was running.
    bool dropUpload(const QString& deviceId);
    void failUpload(const QString& deviceId, const QString& message);
    void failReboot(const QString& deviceId, const QString& message);
    void sendUpload(const QString& deviceId, const QString& host, const QByteArray& keyE,
                    const QByteArray& image);
    void sendReboot(const QString& deviceId, const QString& host, const QByteArray& keyE);
    QHostAddress cachedMdnsAddress(const QString& hostnameLower) const;
    void cacheMdnsAddress(const QString& hostnameLower, const QHostAddress& address);
    void onMdnsResolved(const QString& requestId, const QHostAddress& address);
    void onMdnsResolveFailed(const QString& requestId);

    struct PendingResolution {
        QString hostname;  // the original *.local name, for caching and the OS fallback
        HostContinuation then;
    };

    int m_uploadTimeoutMs = 30000;
    QNetworkAccessManager* m_manager;
    MdnsResolver* m_mdnsResolver;
    QHash<QString, QNetworkReply*> m_statusReplies;  // keyed by deviceId
    QHash<QString, QNetworkReply*> m_uploadReplies;  // keyed by deviceId
    QHash<QString, PendingResolution> m_pendingResolutions;  // "status:"/"upload:"/"reboot:" + id
    QHash<QString, QPair<QHostAddress, qint64>> m_mdnsCache;  // hostname (lower) -> (address, expiry)
};

}  // namespace traceview

Q_DECLARE_METATYPE(traceview::RecoveryStatus)
