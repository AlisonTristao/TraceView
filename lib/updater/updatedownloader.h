#pragma once

#include <QByteArray>
#include <QObject>
#include <QString>
#include <QUrl>

class QNetworkAccessManager;
class QNetworkReply;

namespace traceview {

// `assetName`'s hash in a SHA256SUMS.txt body ("<hash>  <file>" lines).
// Empty unless a line's last token equals `assetName` (case-insensitive).
QString findChecksum(const QByteArray& checksumsData, const QString& assetName);

// Hex SHA-256 of a file; empty if it cannot be read.
QString fileSha256(const QString& filePath);

// reply->errorString(), except for a transfer timeout, which Qt reports as
// "Operation canceled".
QString replyErrorText(const QNetworkReply* reply);

// Downloads a release asset and SHA256SUMS.txt, and refuses a file whose
// hash does not match: it is about to be executed or installed.
class UpdateDownloader : public QObject {
    Q_OBJECT

public:
    explicit UpdateDownloader(QObject* parent = nullptr);

    // checksumsUrl is the SHA256SUMS.txt asset from the same release as
    // assetUrl -- UpdateChecker resolves both the same way (by filename), so
    // the caller passes both along from the one UpdateInfo it already has.
    void download(const QUrl& assetUrl, const QString& assetName, const QUrl& checksumsUrl);

    // Where the asset is saved: only this user can write there.
    static QString targetDirectory();

    // Gives up after this long with nothing received (default 30 s); a slow
    // transfer that keeps moving is not cut. For tests.
    void setTransferTimeout(int ms) { m_transferTimeoutMs = ms; }

signals:
    // filePath is a copy of the verified asset under targetDirectory(),
    // named assetName -- the caller (UpdateInstaller) owns
    // it from here, and checks `sha256` again when installing: the user may
    // take days to answer the dialog.
    void finished(const QString& filePath, const QString& sha256);
    void failed(const QString& reason);

private:
    QNetworkReply* get(const QUrl& url);
    void downloadChecksums();
    // Streams the asset straight to its file (QSaveFile) while hashing it,
    // instead of holding a whole APK/AppImage in memory; the file only
    // appears under its final name once the hash matched.
    void downloadAsset(const QString& expectedHash);
    QNetworkAccessManager* m_manager;
    QUrl m_assetUrl;
    QString m_assetName;
    QUrl m_checksumsUrl;
    int m_transferTimeoutMs = 30000;
};

}  // namespace traceview
