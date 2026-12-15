#pragma once

#include <QMetaType>

namespace traceview {

// Severity of a status message: a presentation hint for the toast colour and
// the notification filters. Chosen at the emit site (default Info), never
// inferred from the text, which is translated.
enum class StatusSeverity { Info, Success, Warning, Error };

inline const char* statusSeverityKey(StatusSeverity severity) {
    switch (severity) {
        case StatusSeverity::Info:
            return "info";
        case StatusSeverity::Success:
            return "success";
        case StatusSeverity::Warning:
            return "warning";
        case StatusSeverity::Error:
            return "error";
    }
    return "info";
}

}  // namespace traceview

Q_DECLARE_METATYPE(traceview::StatusSeverity)
