#pragma once

#include <QByteArray>
#include <QColor>
#include <QHash>
#include <QIcon>
#include <QString>
#include <QStringList>
#include <QVector>

namespace traceview {

// The Lucide icon set (https://lucide.dev, ISC), vendored by
// tools/import_lucide.py into resources/icons/lucide/lucide.json. Ids are
// "lucide:<name>"; an unknown id is !contains() and callers use a default.
// Singleton, parsed on first use.
class IconLibrary {
public:
    static IconLibrary& instance();

    // Every id, sorted by name.
    QStringList ids() const;
    bool contains(const QString& id) const;
    // "arrow-up-right" -> "arrow up right"; empty for an unknown id.
    QString displayName(const QString& id) const;
    // True when every whitespace-separated word of `query` is a substring
    // (case-insensitive) of the icon's name or one of its tags. An empty
    // query matches everything.
    bool matches(const QString& id, const QString& query) const;

    // Tinted to `color`; null for an unknown id. Pixmaps go through
    // QPixmapCache.
    QIcon icon(const QString& id, const QColor& color, int size) const;
    // Same, with a second color for QIcon::On -- buttons have no checked
    // fill (see stylesheet.cpp), so a checkable button marks its active
    // state by tinting the glyph (e.g. accent) instead.
    QIcon icon(const QString& id, const QColor& color, const QColor& checkedColor, int size) const;

private:
    struct Entry {
        QString name;
        QStringList tags;
        QByteArray body;
    };

    IconLibrary() = default;
    void ensureLoaded() const;
    const Entry* find(const QString& id) const;
    QPixmap pixmap(const Entry& entry, const QColor& color, int size) const;

    mutable bool m_loaded = false;
    mutable QVector<Entry> m_entries;
    mutable QHash<QString, int> m_indexByName;
};

}  // namespace traceview
