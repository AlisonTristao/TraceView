#include <QtTest/QtTest>

#include <QFile>
#include <QTemporaryDir>

#include "core/updatelog.h"

using namespace traceview;

class TestUpdateLog : public QObject {
    Q_OBJECT
private slots:
    void appendsLines() {
        QTemporaryDir dir;
        qputenv("TRACEVIEW_UPDATE_LOG", dir.filePath("new folder/update.log").toUtf8());
        UpdateLog::write("first");
        UpdateLog::write("second");
        QFile file(UpdateLog::filePath());
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QList<QByteArray> lines = file.readAll().trimmed().split('\n');
        QCOMPARE(lines.size(), 2);
        QVERIFY(lines.first().trimmed().endsWith("first"));
        QVERIFY(lines.last().trimmed().endsWith("second"));
    }

    void dropsOldestLinesWhenLarge() {
        QTemporaryDir dir;
        qputenv("TRACEVIEW_UPDATE_LOG", dir.filePath("update.log").toUtf8());
        QFile file(UpdateLog::filePath());
        QVERIFY(file.open(QIODevice::WriteOnly));
        for (int i = 0; i < 30000; ++i) file.write("line " + QByteArray::number(i) + "\n");
        file.close();
        UpdateLog::write("newest");
        QVERIFY(file.size() < 200 * 1024);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QByteArray text = file.readAll();
        QVERIFY(text.startsWith("line "));
        QVERIFY(text.contains("line 29999\n"));
        QVERIFY(text.trimmed().endsWith("newest"));
    }
};

QTEST_MAIN(TestUpdateLog)
#include "test_updatelog.moc"
