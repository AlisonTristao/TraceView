#pragma once

#include <QRegularExpression>
#include <QString>

namespace traceview {

// Robot text as plain text: ANSI sequences (even a truncated one) and
// carriage returns removed. Widgets that render colours (terminal, robot
// log) take the raw text instead.
inline QString plainText(const QString& text) {
    static const QRegularExpression ansi(QStringLiteral("\\x1B(\\[[0-9;?]*[A-Za-z]?)?"));
    QString clean = text;
    clean.remove(ansi);
    clean.remove(QLatin1Char('\r'));
    return clean;
}

// A name a robot advertises (mDNS, BLE, USB), cleaned for display: one line,
// with no control characters nor the marks that reorder the text around them.
inline QString advertisedName(const QString& name) {
    static const QRegularExpression unwanted(
        QStringLiteral("[\\x{0000}-\\x{001F}\\x{007F}-\\x{009F}\\x{200E}\\x{200F}"
                       "\\x{2028}-\\x{202E}\\x{2066}-\\x{2069}]+"));
    QString clean = plainText(name);
    clean.replace(unwanted, QStringLiteral(" "));
    return clean.trimmed();
}

}  // namespace traceview
