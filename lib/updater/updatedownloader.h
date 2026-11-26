#pragma once

#include <QByteArray>
#include <QObject>
#include <QString>
#include <QUrl>

class QNetworkAccessManager;

namespace traceview {

// `assetName`'s hash in a SHA256SUMS.txt body ("<hash>  <file>" lines).
// Empty unless a line's last token equals `assetName` (case-insensitive).
QString findChecksum(const QByteArray& checksumsData, const QString& assetName);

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

signals:
    void progress(qint64 received, qint64 total);
    // filePath is a copy of the verified asset under a TraceViewUpdate
    // temp directory, named assetName -- the caller (UpdateInstaller) owns
    // it from here.
    void finished(const QString& filePath);
    void failed(const QString& reason);

private:
    void downloadChecksums();
    // Streams the asset straight to its file (QSaveFile) while hashing it,
    // instead of holding a whole APK/AppImage in memory; the file only
    // appears under its final name once the hash matched.
    void downloadAsset(const QString& expectedHash);
    static QString targetDirectory();

    QNetworkAccessManager* m_manager;
    QUrl m_assetUrl;
    QString m_assetName;
    QUrl m_checksumsUrl;
};

}  // namespace traceview
