#pragma once

#include <QtGlobal>

namespace traceview {

// Severity carried in a LOG frame's object_id. Hand-kept copy of bally_OS's
// lib/Logger/LogTypes.h `logType`: LOG has no manifest to discover it from.
enum class LogSeverity : quint8 {
    None = 0,
    Info = 1,
    Warn = 2,
    Error = 3,
    Debug = 4,
    Command = 5,
};

inline const char* logSeverityToString(LogSeverity severity) {
    switch (severity) {
        case LogSeverity::Info:
            return "INFO";
        case LogSeverity::Warn:
            return "WARN";
        case LogSeverity::Error:
            return "ERRO";
        case LogSeverity::Debug:
            return "DEBG";
        case LogSeverity::Command:
            return "CMDO";
        case LogSeverity::None:
            return "NONE";
    }
    return "UNKN";
}

}  // namespace traceview
