#include "crash/crashreport.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSysInfo>
#include <QUrl>

#include "core/updatelog.h"
#include "crash/crashhandler.h"

namespace traceview {

namespace {

// Where "Open issue" sends the user. The destination is still to be decided
// (GitHub issues / e-mail / AQTech server); change only this constant.
constexpr char kIssueBaseUrl[] = "https://github.com/AlisonTristao/TraceView/issues/new";

// Percent-encoded lengths. GitHub refuses links over about 8000 characters,
// and its sign-in page encodes the link once more, so stay well below.
constexpr int kMaxIssueUrlLength = 4000;
constexpr int kMaxIssueDescriptionLength = 1500;

constexpr qint64 kTailWindowBytes = 256 * 1024;

QString systemName() {
    return QStringLiteral("%1 (%2)").arg(QSysInfo::prettyProductName(),
                                         QSysInfo::currentCpuArchitecture());
}

QString readTextFile(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    return QString::fromUtf8(file.readAll());
}

int encodedLength(const QString& text) {
    return static_cast<int>(QUrl::toPercentEncoding(text).size());
}

// Adds `lines` as a code block, as many as keep the encoded `body` within
// `budget`: the newest ones of a log, the first ones (top frames) of a stack.
void appendFittingLines(QString& body, int budget, const QString& heading,
                        const QStringList& lines, bool keepNewest) {
    const QString open = QStringLiteral("\n### %1\n\n```\n").arg(heading);
    const QString close = QStringLiteral("```\n");
    int left = budget - encodedLength(body) - encodedLength(open) - encodedLength(close);
    QStringList kept;
    for (int i = 0; i < lines.size(); ++i) {
        const QString line = lines.at(keepNewest ? lines.size() - 1 - i : i) + QLatin1Char('\n');
        left -= encodedLength(line);
        if (left < 0) {
            break;
        }
        if (keepNewest) {
            kept.prepend(line);
        } else {
            kept.append(line);
        }
    }
    if (!kept.isEmpty()) {
        body += open + kept.join(QString()) + close;
    }
}

// Reports end up on a public page: no user folder names in them.
void maskUserNames(CrashReport& report) {
    report.stackTrace = CrashReport::maskUserName(report.stackTrace);
    report.updateProblem = CrashReport::maskUserName(report.updateProblem);
    for (QStringList* lines : {&report.logTail, &report.updateLogTail}) {
        for (QString& line : *lines) {
            line = CrashReport::maskUserName(line);
        }
    }
}

void addUpdateLog(CrashReport& report) {
    report.updateLogFilePath = UpdateLog::filePath();
    report.updateLogTail =
        CrashReport::readTail(report.updateLogFilePath, CrashReport::kUpdateLogTailLines);
}

}  // namespace

CrashReport CrashReport::fromCrashedSession(const SessionInfo& previous) {
    CrashReport report;
    report.crashed = true;
    report.appVersion = previous.version;
    report.osName = systemName();
    report.when = previous.startedAt;
    report.updatedFrom = previous.updatedFrom;
    report.logFilePath = previous.logFilePath;
    report.logTail = readTail(previous.logFilePath, kLogTailLines);
    addUpdateLog(report);
    if (!previous.crashDir.isEmpty()) {
        const QDir dir(previous.crashDir);
        const QString stackPath = dir.filePath(CrashHandler::stackFileName());
        if (QFileInfo::exists(stackPath)) {
            report.stackTrace = readTextFile(stackPath).trimmed();
        }
        const QString dumpPath = dir.filePath(CrashHandler::dumpFileName());
        if (QFileInfo::exists(dumpPath)) {
            report.dumpFilePath = dumpPath;
        }
    }
    maskUserNames(report);
    return report;
}

CrashReport CrashReport::fromCurrentSession(const SessionInfo& current) {
    CrashReport report;
    report.crashed = false;
    report.appVersion = QCoreApplication::applicationVersion();
    report.osName = systemName();
    report.when = QDateTime::currentDateTime();
    report.logFilePath = current.logFilePath;
    report.logTail = readTail(current.logFilePath, kLogTailLines);
    addUpdateLog(report);
    maskUserNames(report);
    return report;
}

CrashReport CrashReport::fromFailedUpdate(const SessionInfo& current, const QString& problem) {
    CrashReport report = fromCurrentSession(current);
    report.updateProblem = maskUserName(problem);
    return report;
}

QString CrashReport::maskUserName(const QString& text) {
    static const QRegularExpression userFolder(
        QStringLiteral(R"(([\\/](?:Users|home)[\\/]+)[^\\/\r\n"]+(?=[\\/]))"),
        QRegularExpression::CaseInsensitiveOption);
    QString masked = text;
    masked.replace(userFolder, QStringLiteral("\\1[user]"));
    // The folder itself, with nothing after it.
    const QString name = QDir::home().dirName();
    if (!name.isEmpty()) {
        const QRegularExpression ownFolder(
            QStringLiteral(R"(([\\/](?:Users|home)[\\/]+)%1(?![\w.-]))")
                .arg(QRegularExpression::escape(name)),
            QRegularExpression::CaseInsensitiveOption);
        masked.replace(ownFolder, QStringLiteral("\\1[user]"));
    }
    return masked;
}

QStringList CrashReport::readTail(const QString& filePath, int count) {
    if (filePath.isEmpty() || count <= 0) {
        return {};
    }
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    const qint64 start = qMax<qint64>(0, file.size() - kTailWindowBytes);
    file.seek(start);
    const QString text = QString::fromUtf8(file.readAll());
    QStringList lines = text.split(QLatin1Char('\n'));
    if (start > 0 && !lines.isEmpty()) {
        lines.removeFirst();  // cut mid-line by the seek
    }
    for (QString& line : lines) {
        if (line.endsWith(QLatin1Char('\r'))) {
            line.chop(1);
        }
    }
    if (!lines.isEmpty() && lines.last().isEmpty()) {
        lines.removeLast();  // the file's final newline
    }
    if (lines.size() > count) {
        lines = lines.mid(lines.size() - count);
    }
    return lines;
}

QString CrashReport::toText() const {
    QString out;
    out += crashed ? QStringLiteral("## TraceView crash report\n\n")
                   : QStringLiteral("## TraceView bug report\n\n");
    out += QStringLiteral("- Version: %1\n").arg(appVersion);
    out += QStringLiteral("- System: %1\n").arg(osName);
    out += QStringLiteral("- When: %1\n")
               .arg(when.isValid() ? when.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"))
                                   : QStringLiteral("unknown"));
    if (!updatedFrom.isEmpty()) {
        out += QStringLiteral("- Updated from: %1\n").arg(updatedFrom);
    }
    if (!updateProblem.isEmpty()) {
        out += QStringLiteral("- Update problem: %1\n").arg(updateProblem);
    }
    out += QStringLiteral("\n### What I was doing\n\n");
    const QString description = userDescription.trimmed();
    out += description.isEmpty() ? QStringLiteral("(not filled in)") : description;
    out += QLatin1Char('\n');
    if (!stackTrace.trimmed().isEmpty()) {
        out += QStringLiteral("\n### Stack trace\n\n```\n%1\n```\n").arg(stackTrace.trimmed());
    }
    if (!updateLogTail.isEmpty()) {
        out += QStringLiteral("\n### Update log (last %1 lines)\n\n```\n%2\n```\n")
                   .arg(QString::number(updateLogTail.size()),
                        updateLogTail.join(QLatin1Char('\n')));
    }
    out += QStringLiteral("\n### Log (last %1 lines)\n\n```\n%2\n```\n")
               .arg(logTail.size())
               .arg(logTail.join(QLatin1Char('\n')));
    return out;
}

QString CrashReport::saveToFolder(const QString& parentDir, QString* error) const {
    const auto fail = [error](const QString& message) {
        if (error) {
            *error = message;
        }
        return QString();
    };

    const QString name =
        QStringLiteral("TraceView-report-%1")
            .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss")));
    const QDir parent(parentDir);
    if (!parent.mkpath(name)) {
        return fail(QStringLiteral("Could not create the folder %1").arg(parent.filePath(name)));
    }
    const QDir folder(parent.filePath(name));

    QFile reportFile(folder.filePath(QStringLiteral("report.txt")));
    if (!reportFile.open(QIODevice::WriteOnly | QIODevice::Truncate) ||
        reportFile.write(toText().toUtf8()) < 0) {
        return fail(
            QStringLiteral("Could not write report.txt: %1").arg(reportFile.errorString()));
    }
    reportFile.close();

    if (!logFilePath.isEmpty() && QFileInfo::exists(logFilePath)) {
        if (!QFile::copy(logFilePath, folder.filePath(QStringLiteral("traceview.log")))) {
            return fail(QStringLiteral("Could not copy the log file"));
        }
    }
    if (!updateLogFilePath.isEmpty() && QFileInfo::exists(updateLogFilePath)) {
        if (!QFile::copy(updateLogFilePath, folder.filePath(QStringLiteral("update.log")))) {
            return fail(QStringLiteral("Could not copy the update log"));
        }
    }
    if (!dumpFilePath.isEmpty() && QFileInfo::exists(dumpFilePath)) {
        if (!QFile::copy(dumpFilePath, folder.filePath(QFileInfo(dumpFilePath).fileName()))) {
            return fail(QStringLiteral("Could not copy the crash dump"));
        }
    }
    return folder.absolutePath();
}

QString CrashReport::issueUrl() const {
    const QString title = (crashed                    ? QStringLiteral("Crash in v%1")
                           : !updateProblem.isEmpty() ? QStringLiteral("Update problem in v%1")
                                                      : QStringLiteral("Bug report v%1"))
                              .arg(appVersion);
    const QString start =
        QStringLiteral("%1?title=%2&labels=bug&body=")
            .arg(QLatin1String(kIssueBaseUrl), QString::fromLatin1(QUrl::toPercentEncoding(title)));
    return start + QString::fromLatin1(
                       QUrl::toPercentEncoding(issueBody(kMaxIssueUrlLength - start.size())));
}

QString CrashReport::issueBody(int maxEncodedLength) const {
    QString body = QStringLiteral("- Version: %1\n- System: %2\n- When: %3\n")
                       .arg(appVersion, osName,
                            when.isValid() ? when.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"))
                                           : QStringLiteral("unknown"));
    if (!updatedFrom.isEmpty()) {
        body += QStringLiteral("- Updated from: %1\n").arg(updatedFrom);
    }
    if (!updateProblem.isEmpty()) {
        body += QStringLiteral("- Update problem: %1\n").arg(updateProblem);
    }

    QString description = userDescription.trimmed();
    if (encodedLength(description) > kMaxIssueDescriptionLength) {
        const QString cut = QStringLiteral("... (cut, use Save for the full report)");
        while (encodedLength(description) + encodedLength(cut) > kMaxIssueDescriptionLength) {
            description.chop(1);
        }
        if (!description.isEmpty() && description.back().isHighSurrogate()) {
            description.chop(1);
        }
        description += cut;
    }
    body += QStringLiteral("\n### What I was doing\n\n%1\n")
                .arg(description.isEmpty() ? QStringLiteral("(not filled in)") : description);

    // Whatever explains this kind of report first; the rest fills what is left.
    if (!stackTrace.trimmed().isEmpty()) {
        // Half of the room, so the log still gets a part.
        appendFittingLines(body, (encodedLength(body) + maxEncodedLength) / 2,
                           QStringLiteral("Stack trace"),
                           stackTrace.trimmed().split(QLatin1Char('\n')), false);
    }
    const QString logHeading = QStringLiteral("Log (last lines)");
    const QString updateLogHeading = QStringLiteral("Update log (last lines)");
    if (!updateProblem.isEmpty()) {
        appendFittingLines(body, maxEncodedLength, updateLogHeading, updateLogTail, true);
        appendFittingLines(body, maxEncodedLength, logHeading, logTail, true);
    } else {
        appendFittingLines(body, maxEncodedLength, logHeading, logTail, true);
        appendFittingLines(body, maxEncodedLength, updateLogHeading, updateLogTail, true);
    }
    return body;
}

}  // namespace traceview
