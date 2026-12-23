#include "projectstore.h"

#include <QCoreApplication>
#include <QFile>
#include <QJsonDocument>
#include <QSaveFile>

namespace traceview {

namespace {
constexpr int kFormatVersion = 1;
}  // namespace

ProjectStore& ProjectStore::instance() {
    static ProjectStore store;
    return store;
}

QJsonObject ProjectStore::section(const QString& key) const {
    return m_root.value(key).toObject();
}

void ProjectStore::setSection(const QString& key, const QJsonObject& value) {
    m_root[key] = value;
}

void ProjectStore::removeSection(const QString& key) {
    m_root.remove(key);
}

bool ProjectStore::save() {
    if (m_currentPath.isEmpty()) {
        // ProjectStore is not a QObject, so tr() isn't available here; use
        // QCoreApplication::translate() with an explicit context instead.
        m_lastError = QCoreApplication::translate(
            "ProjectStore", "No project path set yet — use Save Project to choose a file first.");
        return false;
    }
    return saveAs(m_currentPath);
}

bool ProjectStore::saveAs(const QString& filePath) {
    QJsonObject meta;
    meta["formatVersion"] = kFormatVersion;
    m_root["traceview"] = meta;

    if (!writeFile(filePath, QJsonDocument(m_root).toJson(QJsonDocument::Indented),
                   QIODevice::Text, &m_lastError)) {
        return false;
    }

    m_currentPath = filePath;
    m_fromNewerVersion = false;
    return true;
}

bool ProjectStore::writesInPlace(const QString& filePath) {
    return filePath.startsWith(QLatin1String("content:"), Qt::CaseInsensitive);
}

bool ProjectStore::writeFile(const QString& filePath, const QByteArray& data,
                             QIODevice::OpenMode extraMode, QString* error) {
    QSaveFile file(filePath);
    QIODevice::OpenMode mode = QIODevice::WriteOnly | extraMode;
    if (writesInPlace(filePath)) {
        file.setDirectWriteFallback(true);
        // Written over the old content, not beside it: without this a
        // shorter file would keep the tail of the longer one it replaces.
        mode |= QIODevice::Truncate;
    }
    bool ok = file.open(mode);
    if (ok) {
        file.write(data);
        ok = file.commit();
    }
    if (!ok && error != nullptr) {
        *error = file.errorString();
    }
    return ok;
}

bool ProjectStore::load(const QString& filePath) {
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        m_lastError = file.errorString();
        return false;
    }

    QJsonParseError parseError{};
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
        m_lastError = parseError.errorString();
        return false;
    }

    m_root = doc.object();
    m_currentPath = filePath;
    // Files from before the version was written count as the first one.
    m_fromNewerVersion =
        section("traceview").value("formatVersion").toInt(kFormatVersion) > kFormatVersion;
    return true;
}

void ProjectStore::reset() {
    m_root = QJsonObject();
    m_currentPath.clear();
    m_fromNewerVersion = false;
    m_lastError.clear();
}

}  // namespace traceview
