#include "updater/updatedownloader.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QStringList>
#include <memory>

#include "core/updatelog.h"

namespace traceview {

QString findChecksum(const QByteArray& checksumsData, const QString& assetName) {
    const QString checksumsText = QString::fromUtf8(checksumsData);
    for (const QString& line : checksumsText.split('\n', Qt::SkipEmptyParts)) {
        const QStringList parts =
            line.trimmed().split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
        if (parts.size() >= 2 && parts.last().compare(assetName, Qt::CaseInsensitive) == 0) {
            return parts.first().toLower();
        }
    }
    return QString();
}

QString fileSha256(const QString& filePath) {
    QFile file(filePath);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!file.open(QIODevice::ReadOnly) || !hash.addData(&file)) {
        return QString();
    }
    return QString::fromLatin1(hash.result().toHex());
}

QString replyErrorText(const QNetworkReply* reply) {
    // Nothing here ever calls abort().
    return reply->error() == QNetworkReply::OperationCanceledError
               ? QObject::tr("the server stopped responding")
               : reply->errorString();
}

UpdateDownloader::UpdateDownloader(QObject* parent) : QObject(parent) {
    m_manager = new QNetworkAccessManager(this);
    connect(this, &UpdateDownloader::failed, this, [](const QString& reason) {
        UpdateLog::write(QStringLiteral("download failed: %1").arg(reason));
    });
    connect(this, &UpdateDownloader::finished, this, [](const QString& filePath) {
        UpdateLog::write(QStringLiteral("downloaded and verified: %1").arg(filePath));
    });
}

void UpdateDownloader::download(const QUrl& assetUrl, const QString& assetName,
                                 const QUrl& checksumsUrl) {
#if defined(TRACEVIEW_FLATPAK_BUILD)
    emit failed(tr("Updates are managed by Flatpak. Use 'flatpak update'."));
    return;
#endif
    m_assetUrl = assetUrl;
    m_assetName = assetName;
    m_checksumsUrl = checksumsUrl;
    UpdateLog::write(QStringLiteral("downloading %1").arg(assetName));
    downloadChecksums();
}

QNetworkReply* UpdateDownloader::get(const QUrl& url) {
    QNetworkRequest request{url};
    request.setTransferTimeout(m_transferTimeoutMs);
    return m_manager->get(request);
}

void UpdateDownloader::downloadChecksums() {
    QNetworkReply* reply = get(m_checksumsUrl);
    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError) {
            emit failed(tr("Couldn't download SHA256SUMS.txt: %1").arg(replyErrorText(reply)));
            return;
        }
        // sha256sum/CertUtil line format: "<hex hash>  <filename>".
        const QString expectedHash = findChecksum(reply->readAll(), m_assetName);
        if (expectedHash.isEmpty()) {
            emit failed(tr("%1 is not listed in SHA256SUMS.txt.").arg(m_assetName));
            return;
        }
        downloadAsset(expectedHash);
    });
}

QString UpdateDownloader::targetDirectory() {
    // The user's own folder on every system: Linux's temp folder is shared, so
    // another user could create a fixed name there first and swap the file.
    // On Android this is under files/, which Qt's FileProvider
    // (${applicationId}.qtprovider) can hand to the package installer.
    return QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) +
           QStringLiteral("/TraceViewUpdate");
}

void UpdateDownloader::downloadAsset(const QString& expectedHash) {
    const QString dir = targetDirectory();
    QDir().mkpath(dir);
    QFile::setPermissions(
        dir, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    const QString filePath = dir + QStringLiteral("/") + m_assetName;

    // Only one update is ever kept: drop leftovers of older releases (an APK
    // is tens of MB of the phone's app storage).
    for (const QString& name : QDir(dir).entryList(QDir::Files)) {
        if (name != m_assetName) {
            QFile::remove(dir + QStringLiteral("/") + name);
        }
    }
    // Already downloaded on an earlier launch (the user picked "Later")?
    // Reuse it if it still matches the published hash, instead of pulling
    // the whole asset over mobile data again.
    if (fileSha256(filePath).compare(expectedHash, Qt::CaseInsensitive) == 0) {
        emit finished(filePath, expectedHash);
        return;
    }

    auto* file = new QSaveFile(filePath, this);
    if (!file->open(QIODevice::WriteOnly)) {
        delete file;
        emit failed(tr("Couldn't write %1").arg(filePath));
        return;
    }
    auto hash = std::make_shared<QCryptographicHash>(QCryptographicHash::Sha256);
    auto writeOk = std::make_shared<bool>(true);

    QNetworkReply* reply = get(m_assetUrl);

    auto drain = [reply, file, hash, writeOk]() {
        const QByteArray chunk = reply->readAll();
        if (chunk.isEmpty()) {
            return;
        }
        hash->addData(chunk);
        if (*writeOk && file->write(chunk) != chunk.size()) {
            *writeOk = false;
        }
    };
    connect(reply, &QNetworkReply::readyRead, this, drain);
    connect(reply, &QNetworkReply::finished, this,
            [this, reply, file, hash, writeOk, drain, expectedHash, filePath]() {
                reply->deleteLater();
                file->deleteLater();
                if (reply->error() != QNetworkReply::NoError) {
                    file->cancelWriting();
                    emit failed(
                        tr("Couldn't download %1: %2").arg(m_assetName, replyErrorText(reply)));
                    return;
                }
                drain();  // whatever arrived after the last readyRead
                if (!*writeOk) {
                    file->cancelWriting();
                    emit failed(tr("Couldn't write %1").arg(filePath));
                    return;
                }
                const QString actualHash = QString::fromLatin1(hash->result().toHex());
                if (actualHash.compare(expectedHash, Qt::CaseInsensitive) != 0) {
                    file->cancelWriting();
                    emit failed(tr("Checksum mismatch for %1 -- the download may be corrupted.")
                                    .arg(m_assetName));
                    return;
                }
                if (!file->commit()) {
                    emit failed(tr("Couldn't write %1").arg(filePath));
                    return;
                }
                emit finished(filePath, expectedHash);
            });
}

}  // namespace traceview
