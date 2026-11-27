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

}  // namespace traceview
