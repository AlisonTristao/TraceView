#include "core/updatelog.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>

#include "core/applog.h"

namespace traceview {

namespace {
constexpr qint64 kMaxBytes = 256 * 1024;
constexpr qint64 kKeptBytes = 128 * 1024;

// Drops the oldest lines once the file grows past kMaxBytes.
void trim(const QString& path) {
    QFile file(path);
    if (file.size() <= kMaxBytes || !file.open(QIODevice::ReadWrite)) {
        return;
    }
    file.seek(file.size() - kKeptBytes);
    file.readLine();  // cut mid-line by the seek
    const QByteArray kept = file.readAll();
    file.resize(0);
    file.seek(0);
    file.write(kept);
}
}  // namespace

QString UpdateLog::filePath() {
    const QString overridden = qEnvironmentVariable("TRACEVIEW_UPDATE_LOG");
    return overridden.isEmpty() ? QDir(AppLog::logDirectory()).filePath("update.log") : overridden;
}

void UpdateLog::write(const QString& message) {
    const QString path = filePath();
    QDir().mkpath(QFileInfo(path).absolutePath());
    trim(path);
    QFile file(path);
    if (!file.open(QIODevice::Append)) {
        return;
    }
    const QString line = QStringLiteral("%1 [v%2] %3\n")
                             .arg(QDateTime::currentDateTime().toString(Qt::ISODate),
                                  QCoreApplication::applicationVersion(), message);
    file.write(line.toUtf8());
}

}  // namespace traceview
