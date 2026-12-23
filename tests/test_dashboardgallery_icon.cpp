#include <QDateTime>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QtTest>

#include "project/dashboardgallery.h"
#include "project/projectstore.h"
#include "project/workspacemanager.h"

using traceview::DashboardGallery;
using traceview::GalleryEntryInfo;
using traceview::WorkspaceManager;

namespace {

// The "workspaces" section as the app itself writes it.
QJsonObject workspacesSection(const QVector<QPair<QString, int>>& iconsAndItems) {
    WorkspaceManager& manager = WorkspaceManager::instance();
    manager.reset();
    for (int i = 0; i < iconsAndItems.size(); ++i) {
        const QString id = i == 0 ? manager.activeId() : manager.createWorkspace("w");
        QJsonArray items;
        for (int n = 0; n < iconsAndItems.at(i).second; ++n) {
            items.append(QJsonObject{{"type", "chart"}});
        }
        manager.setDashboardFor(id, QJsonObject{{"items", items}});
        if (!iconsAndItems.at(i).first.isEmpty()) {
            manager.setIconFor(id, iconsAndItems.at(i).first);
        }
    }
    return manager.toJson();
}

QString writeProject(const QTemporaryDir& dir, const QString& name, const QJsonObject& root) {
    const QString path = dir.filePath(name);
    QFile file(path);
    file.open(QIODevice::WriteOnly);
    file.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    return path;
}

QJsonObject readProject(const QString& path) {
    QFile file(path);
    file.open(QIODevice::ReadOnly);
    return QJsonDocument::fromJson(file.readAll()).object();
}

class TestDashboardGalleryIcon : public QObject {
    Q_OBJECT

private slots:
    void infoCountsAndFallsBackToWorkspaceIcon();
    void infoPrefersTheGalleryIcon();
    void infoOfUnreadableFileHasOnlyTheName();
    void setIconRoundTripsAndClears();
    void setIconRefusesBuiltInExample();
    void infoReadsAFileAgainOnlyWhenItChanged();
    void exportReplacesTheTarget();
    void aFailedExportKeepsTheTarget();
};

void TestDashboardGalleryIcon::infoCountsAndFallsBackToWorkspaceIcon() {
    QTemporaryDir dir;
    const QString path = writeProject(
        dir, "demo.tvproj", {{"workspaces", workspacesSection({{"lucide:rocket", 2}, {"lucide:cog", 3}})}});
    const GalleryEntryInfo info = DashboardGallery::infoForPath(path);
    QCOMPARE(info.name, QStringLiteral("demo"));
    QCOMPARE(info.workspaces, 2);
    QCOMPARE(info.widgets, 5);
    QCOMPARE(info.icon, QStringLiteral("lucide:rocket"));
    QVERIFY(!info.iconIsCustom);
}

void TestDashboardGalleryIcon::infoPrefersTheGalleryIcon() {
    QTemporaryDir dir;
    const QString path = writeProject(
        dir, "demo.tvproj",
        {{"gallery", QJsonObject{{"icon", "lucide:star"}}},
         {"workspaces", workspacesSection({{"lucide:cog", 1}})}});
    const GalleryEntryInfo info = DashboardGallery::infoForPath(path);
    QCOMPARE(info.icon, QStringLiteral("lucide:star"));
    QVERIFY(info.iconIsCustom);
}

void TestDashboardGalleryIcon::infoOfUnreadableFileHasOnlyTheName() {
    QTemporaryDir dir;
    const GalleryEntryInfo missing = DashboardGallery::infoForPath(dir.filePath("nope.tvproj"));
    QCOMPARE(missing.name, QStringLiteral("nope"));
    QCOMPARE(missing.workspaces, 0);
    QVERIFY(missing.icon.isEmpty());

    const QString bad = dir.filePath("bad.tvproj");
    QFile file(bad);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write("not json");
    file.close();
    QVERIFY(DashboardGallery::infoForPath(bad).icon.isEmpty());
}

void TestDashboardGalleryIcon::setIconRoundTripsAndClears() {
    QTemporaryDir dir;
    const QJsonObject original{
        {"traceview", QJsonObject{{"formatVersion", 1}}},
        {"workspaces", workspacesSection({{"", 1}})}};
    const QString path = writeProject(dir, "demo.tvproj", original);

    QString error;
    QVERIFY2(DashboardGallery::setIconForPath(path, "lucide:star", &error), qPrintable(error));
    QCOMPARE(DashboardGallery::infoForPath(path).icon, QStringLiteral("lucide:star"));
    QVERIFY(DashboardGallery::infoForPath(path).iconIsCustom);
    QCOMPARE(DashboardGallery::infoForPath(path).widgets, 1);

    QVERIFY(DashboardGallery::setIconForPath(path, QString(), &error));
    QVERIFY(!DashboardGallery::infoForPath(path).iconIsCustom);
    // Back to exactly what it was: no leftover "gallery" object.
    QCOMPARE(readProject(path), original);
}

void TestDashboardGalleryIcon::setIconRefusesBuiltInExample() {
    QString error;
    QVERIFY(!DashboardGallery::setIconForPath(DashboardGallery::kBuiltInExamplePath,
                                              "lucide:star", &error));
    QVERIFY(!error.isEmpty());
}

void TestDashboardGalleryIcon::infoReadsAFileAgainOnlyWhenItChanged() {
    QTemporaryDir dir;
    const auto withIcon = [](const char* icon) {
        return QJsonObject{{"gallery", QJsonObject{{"icon", icon}}}};
    };
    const QDateTime time = QDateTime::currentDateTime().addSecs(-60);
    const auto setTime = [&](const QString& path, const QDateTime& when) {
        QFile file(path);
        return file.open(QIODevice::ReadWrite) &&
               file.setFileTime(when, QFileDevice::FileModificationTime);
    };
    const QString path = writeProject(dir, "demo.tvproj", withIcon("lucide:star"));
    QVERIFY(setTime(path, time));
    QCOMPARE(DashboardGallery::infoForPath(path).icon, QStringLiteral("lucide:star"));
    // Same size and time: taken as the same file, without opening it.
    writeProject(dir, "demo.tvproj", withIcon("lucide:moon"));
    QVERIFY(setTime(path, time));
    QCOMPARE(DashboardGallery::infoForPath(path).icon, QStringLiteral("lucide:star"));
    // A later time: read again.
    QVERIFY(setTime(path, time.addSecs(5)));
    QCOMPARE(DashboardGallery::infoForPath(path).icon, QStringLiteral("lucide:moon"));
    QVERIFY(QFile::remove(path));
    QVERIFY(DashboardGallery::infoForPath(path).icon.isEmpty());
}

void TestDashboardGalleryIcon::exportReplacesTheTarget() {
    QTemporaryDir dir;
    const QJsonObject project{{"gallery", QJsonObject{{"icon", "lucide:star"}}}};
    const QString source = writeProject(dir, "source.tvproj", project);
    const QString target = writeProject(dir, "target.tvproj", {{"old", QString(500, 'x')}});
    QString error;
    QVERIFY2(DashboardGallery::exportTo(source, target, &error), qPrintable(error));
    QCOMPARE(readProject(target), project);
    QCOMPARE(readProject(source), project);
}

void TestDashboardGalleryIcon::aFailedExportKeepsTheTarget() {
    QTemporaryDir dir;
    const QJsonObject old{{"old", 1}};
    const QString target = writeProject(dir, "target.tvproj", old);
    QString error;
    QVERIFY(!DashboardGallery::exportTo(dir.filePath("missing.tvproj"), target, &error));
    QVERIFY(!error.isEmpty());
    QCOMPARE(readProject(target), old);
    // Onto itself, also through another spelling of the path.
    error.clear();
    QVERIFY(!DashboardGallery::exportTo(target, dir.filePath("./target.tvproj"), &error));
    QVERIFY(!error.isEmpty());
    QCOMPARE(readProject(target), old);
}

}  // namespace

QTEST_MAIN(TestDashboardGalleryIcon)
#include "test_dashboardgallery_icon.moc"
