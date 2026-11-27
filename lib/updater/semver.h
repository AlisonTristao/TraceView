#pragma once

#include <QString>

#include <optional>

namespace traceview {

// MAJOR.MINOR.PATCH, ignoring a leading "v" and any pre-release/build suffix
// ("v2.4.0-beta.1" -> {2, 4, 0}).
struct SemVer {
    int major = 0;
    int minor = 0;
    int patch = 0;
};

std::optional<SemVer> parseSemVer(const QString& text);

inline bool operator<(const SemVer& a, const SemVer& b) {
    if (a.major != b.major) return a.major < b.major;
    if (a.minor != b.minor) return a.minor < b.minor;
    return a.patch < b.patch;
}

inline bool operator==(const SemVer& a, const SemVer& b) {
    return a.major == b.major && a.minor == b.minor && a.patch == b.patch;
}

}  // namespace traceview
