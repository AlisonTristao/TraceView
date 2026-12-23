#pragma once

#include <QString>
#include <QStringList>

namespace traceview {

// What a gallery card shows of one dashboard, read straight from its file.
struct GalleryEntryInfo {
    QString name;
    QString path;
    // Lucide id: the gallery's own icon, else the first workspace's, else
    // empty (the card then draws the default dashboard glyph).
    QString icon;
    bool iconIsCustom = false;  // `icon` came from the "gallery" section
    int workspaces = 0;
    int widgets = 0;
};

// Dashboards kept inside the app: ordinary .tvproj files in the app data
// directory, named by base name. One may be the startup dashboard; without
// it the app opens the built-in example (kBuiltInExamplePath), which cannot
// be edited or removed. UI: core/dashboardgallerydialog.h.
class DashboardGallery {
public:
    static const QString kBuiltInExamplePath;

    // Created on first use.
    static QString directory();

    // Sorted case-insensitively.
    static QStringList names();
    static QString pathFor(const QString& name);
    static bool contains(const QString& name);

    // Empty when path isn't a gallery entry (the built-in example included).
    static QString nameForPath(const QString& path);
    static bool isBuiltInExample(const QString& path) {
        return path == kBuiltInExamplePath;
    }

    // Empty means the built-in example.
    static QString defaultName();
    static void setDefaultName(const QString& name);

    // The gallery's default entry when it still exists, else the built-in
    // example.
    static QString startupPath();

    // A name has to work as a file name on every platform TraceView ships on.
    static bool isValidName(const QString& name, QString* error = nullptr);

    // Reads the file cheaply (no ProjectStore), and only again once its time
    // or size changed; an unreadable one gives just
    // the name and path. The ...ForPath forms take any project file path,
    // the built-in example included.
    static GalleryEntryInfo info(const QString& name);
    static GalleryEntryInfo infoForPath(const QString& path);

    // Stored in the entry's file ("gallery": {"icon": ...}); empty removes
    // it. Refuses the built-in example. Updates the open project too.
    static bool setIcon(const QString& name, const QString& iconId, QString* error = nullptr);
    static bool setIconForPath(const QString& path, const QString& iconId,
                               QString* error = nullptr);

    // Copies a dashboard (a gallery entry's path or the built-in example) to a
    // file outside the app, replacing it. A failure leaves an existing
    // target as it was.
    static bool exportTo(const QString& sourcePath, const QString& target,
                         QString* error = nullptr);

    // Both keep the default pointer in step (renamed along / cleared).
    static bool rename(const QString& oldName, const QString& newName, QString* error = nullptr);
    static bool remove(const QString& name, QString* error = nullptr);
};

}  // namespace traceview
