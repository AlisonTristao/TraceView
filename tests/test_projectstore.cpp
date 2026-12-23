#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QtTest>

#include "project/projectstore.h"

using traceview::ProjectStore;

namespace {

// ProjectStore::instance() is a process-wide singleton, so test order
// matters: saveWithoutPathFails() must run first (declaration order == run
// order for QTest) while currentPath() is still empty, before any other
// test calls saveAs()/load() and sets it.
class TestProjectStore : public QObject {
    Q_OBJECT

private slots:
    void saveWithoutPathFails();
    void saveAsWritesFormatVersionMeta();
    void saveDelegatesToCurrentPath();
    void onlyContentAddressesAreWrittenInPlace();
    void aFailedWriteKeepsTheOldFile();
    void aNewerFormatIsRecognized();
    void loadRoundTripsSections();
    void loadInvalidJsonFailsWithoutCorruptingState();
};

void TestProjectStore::saveWithoutPathFails() {
    ProjectStore& store = ProjectStore::instance();
    QVERIFY(store.currentPath().isEmpty());
    QVERIFY(!store.save());
    QVERIFY(!store.lastError().isEmpty());
}

void TestProjectStore::saveAsWritesFormatVersionMeta() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath("format_version.tvproj");

    ProjectStore& store = ProjectStore::instance();
    QVERIFY(store.saveAs(path));
    QCOMPARE(store.currentPath(), path);

    QFile file(path);
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    QVERIFY(doc.isObject());
    QCOMPARE(doc.object().value("traceview").toObject().value("formatVersion").toInt(), 1);
}

void TestProjectStore::saveDelegatesToCurrentPath() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath("delegate.tvproj");

    ProjectStore& store = ProjectStore::instance();
    QVERIFY(store.saveAs(path));

    QJsonObject section;
    section["value"] = "updated";
    store.setSection("test_delegate", section);
    QVERIFY(store.save());  // no path argument -- must reuse `path` from saveAs()

    QFile file(path);
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    QCOMPARE(doc.object().value("test_delegate").toObject().value("value").toString(),
             QString("updated"));
}

void TestProjectStore::onlyContentAddressesAreWrittenInPlace() {
    // What Android's file picker returns; writing it needs Android itself.
    QVERIFY(ProjectStore::writesInPlace(
        "content://com.android.externalstorage.documents/document/primary%3Aa.tvproj"));
    QVERIFY(!ProjectStore::writesInPlace("C:/content/a.tvproj"));
    QVERIFY(!ProjectStore::writesInPlace("/home/user/content:/a.tvproj"));
    QVERIFY(!ProjectStore::writesInPlace("a.tvproj"));
}

void TestProjectStore::aFailedWriteKeepsTheOldFile() {
    QTemporaryDir dir;
    const QString path = dir.filePath("a.bin");
    QString error;
    QVERIFY(ProjectStore::writeFile(path, "longer content", {}, &error));
    QVERIFY(ProjectStore::writeFile(path, "short", {}, &error));
    QFile file(path);
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), QByteArray("short"));
    QVERIFY(!ProjectStore::writeFile(dir.filePath("missing/a.bin"), "x", {}, &error));
    QVERIFY(!error.isEmpty());
}

void TestProjectStore::aNewerFormatIsRecognized() {
    QTemporaryDir dir;
    ProjectStore& store = ProjectStore::instance();
    const auto load = [&](const QByteArray& json) {
        const QString path = dir.filePath("version.tvproj");
        QString error;
        return ProjectStore::writeFile(path, json, {}, &error) && store.load(path);
    };
    QVERIFY(load(R"({"traceview": {"formatVersion": 2}})"));
    QVERIFY(store.isFromNewerVersion());
    // Current, and from before the version was written.
    QVERIFY(load(R"({"traceview": {"formatVersion": 1}})"));
    QVERIFY(!store.isFromNewerVersion());
    QVERIFY(load(R"({"dashboard": {}})"));
    QVERIFY(!store.isFromNewerVersion());
    // Saved by this version, the file is of this version.
    QVERIFY(load(R"({"traceview": {"formatVersion": 2}})"));
    QVERIFY(store.saveAs(dir.filePath("copy.tvproj")));
    QVERIFY(!store.isFromNewerVersion());
    QVERIFY(load(R"({"traceview": {"formatVersion": 2}})"));
    store.reset();
    QVERIFY(!store.isFromNewerVersion());
}

void TestProjectStore::loadRoundTripsSections() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath("roundtrip.tvproj");

    ProjectStore& store = ProjectStore::instance();

    QJsonObject original;
    original["foo"] = "bar";
    store.setSection("test_roundtrip", original);
    QVERIFY(store.saveAs(path));

    QJsonObject mutated;
    mutated["foo"] = "changed";
    store.setSection("test_roundtrip", mutated);
    QCOMPARE(store.section("test_roundtrip"), mutated);

    QVERIFY(store.load(path));
    QCOMPARE(store.currentPath(), path);
    QCOMPARE(store.section("test_roundtrip"), original);
}

void TestProjectStore::loadInvalidJsonFailsWithoutCorruptingState() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString goodPath = dir.filePath("good.tvproj");
    const QString badPath = dir.filePath("bad.tvproj");

    ProjectStore& store = ProjectStore::instance();
    QJsonObject section;
    section["ok"] = true;
    store.setSection("test_invalid_json", section);
    QVERIFY(store.saveAs(goodPath));

    QFile bad(badPath);
    QVERIFY(bad.open(QIODevice::WriteOnly));
    bad.write("{ not valid json");
    bad.close();

    QVERIFY(!store.load(badPath));
    QVERIFY(!store.lastError().isEmpty());
    // A failed load() must not clobber the previously-loaded state.
    QCOMPARE(store.currentPath(), goodPath);
    QCOMPARE(store.section("test_invalid_json"), section);
}

}  // namespace

QTEST_MAIN(TestProjectStore)
#include "test_projectstore.moc"
