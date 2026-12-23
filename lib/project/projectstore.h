#pragma once

#include <QByteArray>
#include <QIODevice>
#include <QJsonObject>
#include <QString>

namespace traceview {

// Holds the on-disk project file as a set of independent top-level JSON
// sections (e.g. "dashboard"). Adding a new kind of persisted config later
// is just calling setSection() with a new key — this class never needs to
// change. See docs/DASHBOARD.md for the current section layout.
class ProjectStore {
public:
    static ProjectStore& instance();

    QJsonObject section(const QString& key) const;
    void setSection(const QString& key, const QJsonObject& value);
    void removeSection(const QString& key);

    // Writes to the last path used by saveAs()/load(). Returns false (and
    // sets lastError()) if no path is known yet.
    bool save();
    bool saveAs(const QString& filePath);
    bool load(const QString& filePath);

    // Writes a whole file so that a failure leaves the old one as it was
    // (QSaveFile), except where writesInPlace(). `extraMode` adds e.g.
    // QIODevice::Text.
    static bool writeFile(const QString& filePath, const QByteArray& data,
                          QIODevice::OpenMode extraMode, QString* error);
    // True for the content:// address Android's file picker returns: no
    // temporary file can be put beside it and renamed, so it has to be
    // written directly.
    static bool writesInPlace(const QString& filePath);

    // True while the open file was written by a newer TraceView, whose format
    // this one does not fully know: saving over it would drop what only the
    // newer one understands. Cleared by a successful save, which leaves a
    // file of this version.
    bool isFromNewerVersion() const {
        return m_fromNewerVersion;
    }

    // Drops all sections and the current path, as if the app had just
    // started — used by New Project to start from a blank slate.
    void reset();

    QString currentPath() const {
        return m_currentPath;
    }
    // Repoints (or, with an empty path, forgets) where save() writes without
    // touching the loaded sections -- for when the file itself was renamed or
    // deleted out from under the open project (see DashboardGalleryDialog).
    void setCurrentPath(const QString& filePath) {
        m_currentPath = filePath;
    }
    QString lastError() const {
        return m_lastError;
    }

private:
    ProjectStore() = default;

    QJsonObject m_root;
    QString m_currentPath;
    QString m_lastError;
    bool m_fromNewerVersion = false;
};

}  // namespace traceview
