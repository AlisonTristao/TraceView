#pragma once

#include <QByteArray>
#include <QHash>
#include <QString>
#include <QVector>
#include <QtGlobal>

namespace traceview {

// Storage for BTP's manifest cache (btp::NodeConfig::manifest_load()/store()/
// evict(), BTP docs/library.md 16.4): btp::Node decides when, this decides
// where. One file per source_id (and Origin) under directory(), holding the raw
// MANIFEST_DATA payload; the Node validates it before use, so a corrupt file
// is evicted, never applied.
//
// Shared by every BtpBackend in the process, so the same robot over serial,
// hub or TCP/BLE finds the same entry. GUI thread only.
class ManifestStore {
public:
    static ManifestStore& instance();

    ManifestStore() = default;
    ManifestStore(const ManifestStore&) = delete;
    ManifestStore& operator=(const ManifestStore&) = delete;

    // Default: QStandardPaths::AppDataLocation + "/manifests". Changing it
    // drops what is held in memory (tests point this at a temp dir).
    QString directory() const;
    void setDirectory(const QString& directory);

    // Off: the Node sees no cache and asks for the whole manifest every session.
    bool enabled() const {
        return m_enabled;
    }
    void setEnabled(bool enabled) {
        m_enabled = enabled;
    }

    // btp::Node::set_manifest_skip_on_hello(): on a direct TCP/BLE session,
    // trust the cache without asking when HELLO_RESULT's config_revision
    // matches it. Off by default -- and off is the recommendation: the
    // NOT_MODIFIED that skipping saves is ~60 bytes and is the only thing that
    // refreshes source_info (firmware version etc.).
    bool skipOnHello() const {
        return m_skipOnHello;
    }
    void setSkipOnHello(bool skip) {
        m_skipOnHello = skip;
    }

    // Who vouches for a manifest. Direct: the device itself, on its own
    // session. Relayed: a dongle, unsealed, about a robot behind it. Kept
    // apart so that a relayed one, which anybody on that path can alter,
    // never becomes what a direct session trusts; a direct one replaces it.
    enum class Origin { Direct, Relayed };

    // The stored payload for `sourceId`, or nullptr. Origin::Relayed takes
    // either kind, the relayed one first: it is the newer. The pointer stays
    // valid until the next store()/evict()/clear()/setDirectory() -- which is
    // what NodeConfig::manifest_load()'s view contract needs.
    const QByteArray* find(quint32 sourceId, Origin origin = Origin::Direct);
    // Kept in memory either way; false, with `error` set, when it could not be
    // written to disk.
    bool store(quint32 sourceId, const QByteArray& payload, Origin origin = Origin::Direct,
               QString* error = nullptr);
    // Origin::Relayed leaves a direct one in place.
    void evict(quint32 sourceId, Origin origin = Origin::Direct);

    // Removes every stored manifest (Settings -> "Clear manifest cache").
    void clear();
    // Devices with an entry on disk right now.
    int count() const;
    // The source_id of each of them, in no particular order.
    QVector<quint32> sourceIds() const;

private:
    QString fileFor(quint32 sourceId, Origin origin) const;
    const QByteArray* load(quint32 sourceId, Origin origin);
    static quint64 keyFor(quint32 sourceId, Origin origin) {
        return (origin == Origin::Relayed ? quint64(1) << 32 : 0) | sourceId;
    }

    QString m_directory;  // empty until first use -> the default
    bool m_enabled = true;
    bool m_skipOnHello = false;
    // Loaded lazily, one file at a time; a cached miss is not remembered, so
    // a file dropped in by another instance is still found.
    QHash<quint64, QByteArray> m_loaded;  // keyFor() -> payload
};

}  // namespace traceview
