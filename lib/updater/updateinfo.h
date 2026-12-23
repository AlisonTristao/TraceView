#pragma once

#include <QString>
#include <QUrl>

namespace traceview {

// A release found for this platform. asset* is the one matching this OS (an
// invalid assetUrl means none: only releaseUrl is useful). checksumsUrl is
// its SHA256SUMS.txt.
struct UpdateInfo {
    QString version;        // e.g. "2.5.0", without the tag's leading "v"
    QString releaseNotes;   // the release body, Markdown as GitHub stores it
    QUrl releaseUrl;        // the release's own GitHub page (html_url)
    QUrl assetUrl;          // browser_download_url of the matching installer/archive
    QString assetName;
    qint64 assetSize = 0;
    QUrl checksumsUrl;      // browser_download_url of SHA256SUMS.txt
    bool prerelease = false;
    QString sha256;         // of the downloaded asset, once it matched SHA256SUMS.txt
};

}  // namespace traceview
