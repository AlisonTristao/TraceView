#include "protocol/manifeststore.h"

#include <QDir>
#include <QFile>
#include <QSaveFile>
#include <QStandardPaths>

namespace traceview {

namespace {

constexpr char kSuffix[] = ".btpm";
constexpr char kRelayedSuffix[] = ".relayed.btpm";  // also matches *kSuffix

// A MANIFEST_DATA payload is bounded by the logical-payload ceilings BTP
// negotiates (a few KB); anything far past that on disk is not ours.
constexpr qint64 kMaxFileBytes = 256 * 1024;

}  // namespace

ManifestStore& ManifestStore::instance() {
    static ManifestStore store;
    return store;
}

QString ManifestStore::directory() const {
    if (!m_directory.isEmpty()) {
        return m_directory;
    }
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) +
           QStringLiteral("/manifests");
}

void ManifestStore::setDirectory(const QString& directory) {
    m_directory = directory;
    m_loaded.clear();
}

QString ManifestStore::fileFor(quint32 sourceId, Origin origin) const {
    return directory() + QLatin1Char('/') +
           QStringLiteral("%1").arg(sourceId, 8, 16, QChar('0')).toUpper() +
           QLatin1String(origin == Origin::Relayed ? kRelayedSuffix : kSuffix);
}

const QByteArray* ManifestStore::find(quint32 sourceId, Origin origin) {
    if (origin == Origin::Relayed) {
        if (const QByteArray* relayed = load(sourceId, Origin::Relayed)) {
            return relayed;
        }
    }
    return load(sourceId, Origin::Direct);
}

const QByteArray* ManifestStore::load(quint32 sourceId, Origin origin) {
    const auto it = m_loaded.constFind(keyFor(sourceId, origin));
    if (it != m_loaded.constEnd()) {
        return &it.value();
    }
    QFile file(fileFor(sourceId, origin));
    if (!file.open(QIODevice::ReadOnly) || file.size() <= 0 || file.size() > kMaxFileBytes) {
        return nullptr;
    }
    const QByteArray bytes = file.readAll();
    if (bytes.isEmpty()) {
        return nullptr;
    }
    return &m_loaded.insert(keyFor(sourceId, origin), bytes).value();
}

bool ManifestStore::store(quint32 sourceId, const QByteArray& payload, Origin origin,
                          QString* error) {
    if (payload.isEmpty() || payload.size() > kMaxFileBytes) {
        return true;  // not a manifest: nothing was meant to be kept
    }
    if (origin == Origin::Direct) {
        evict(sourceId, Origin::Relayed);
    }
    m_loaded.insert(keyFor(sourceId, origin), payload);
    if (!QDir().mkpath(directory())) {
        if (error != nullptr) {
            *error = directory();
        }
        return false;  // still served from memory for the rest of this run
    }
    // All-or-nothing on disk: a crash mid-write leaves the previous file, never
    // a truncated one (which the Node would reject anyway, costing a refetch).
    QSaveFile file(fileFor(sourceId, origin));
    if (!file.open(QIODevice::WriteOnly) || file.write(payload) != payload.size() ||
        !file.commit()) {
        if (error != nullptr) {
            *error = QStringLiteral("%1: %2").arg(file.fileName(), file.errorString());
        }
        return false;
    }
    return true;
}

void ManifestStore::evict(quint32 sourceId, Origin origin) {
    m_loaded.remove(keyFor(sourceId, Origin::Relayed));
    QFile::remove(fileFor(sourceId, Origin::Relayed));
    if (origin == Origin::Direct) {
        m_loaded.remove(keyFor(sourceId, Origin::Direct));
        QFile::remove(fileFor(sourceId, Origin::Direct));
    }
}

void ManifestStore::clear() {
    m_loaded.clear();
    QDir dir(directory());
    const QStringList files =
        dir.entryList({QStringLiteral("*") + QLatin1String(kSuffix)}, QDir::Files);
    for (const QString& name : files) {
        dir.remove(name);
    }
}

int ManifestStore::count() const {
    return int(sourceIds().size());
}

QVector<quint32> ManifestStore::sourceIds() const {
    QVector<quint32> out;
    const QStringList files = QDir(directory()).entryList(
        {QStringLiteral("*") + QLatin1String(kSuffix)}, QDir::Files);
    for (const QString& name : files) {
        bool ok = false;
        const quint32 id = name.section(QLatin1Char('.'), 0, 0).toUInt(&ok, 16);
        if (ok && !out.contains(id)) {
            out.append(id);
        }
    }
    return out;
}

}  // namespace traceview
