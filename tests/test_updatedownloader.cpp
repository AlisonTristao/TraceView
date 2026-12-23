#include <QtTest/QtTest>
#include <QCryptographicHash>
#include <QDir>
#include <QHash>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTcpSocket>

#include "updater/updatedownloader.h"

using namespace traceview;

// findChecksum() is the parsing half of UpdateDownloader's integrity check --
// pulled out into a free function so it's testable without a live download,
// same reasoning as test_updatechecker.cpp's own comment. Covers the exact
// regression release.yml shipped once: a Windows checksum line written with
// no trailing newline gets glued onto the next line by the publish job's
// `cat`, and the parser must still refuse rather than silently match.

namespace {

// Answers GET requests on 127.0.0.1 with the given bodies. A path in
// `stalled` gets its headers and half its body, then nothing more.
class FakeServer : public QTcpServer {
public:
    QHash<QByteArray, QByteArray> files;
    QByteArray stalled;

    FakeServer() {
        listen(QHostAddress::LocalHost);
        connect(this, &QTcpServer::newConnection, this, [this] {
            QTcpSocket* socket = nextPendingConnection();
            connect(socket, &QTcpSocket::readyRead, this, [this, socket] {
                m_requests[socket] += socket->readAll();
                if (!m_requests[socket].contains("\r\n\r\n")) {
                    return;
                }
                const QByteArray path = m_requests.take(socket).split(' ').value(1);
                const QByteArray body = files.value(path);
                socket->write("HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: " +
                              QByteArray::number(body.size()) + "\r\n\r\n");
                if (path == stalled) {
                    socket->write(body.left(body.size() / 2));
                    return;
                }
                socket->write(body);
                socket->disconnectFromHost();
            });
        });
    }
    QUrl url(const QString& path) const {
        return QUrl(QStringLiteral("http://127.0.0.1:%1%2").arg(serverPort()).arg(path));
    }

private:
    QHash<QTcpSocket*, QByteArray> m_requests;
};

class TestUpdateDownloader : public QObject {
    Q_OBJECT

    static QByteArray sha256(const QByteArray& data) {
        return QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex();
    }

private slots:
    void initTestCase();
    void cleanup();
    void savesInTheUsersOwnFolder();
    void givesUpWhenTheServerGoesSilent_data();
    void givesUpWhenTheServerGoesSilent();
    void findsMatchingLine();
    void isCaseInsensitiveOnFilename();
    void returnsEmptyWhenNotListed();
    void returnsEmptyWhenLinesAreRunTogether();
};

void TestUpdateDownloader::initTestCase() {
    QStandardPaths::setTestModeEnabled(true);
    cleanup();
}

void TestUpdateDownloader::cleanup() {
    QDir(UpdateDownloader::targetDirectory()).removeRecursively();
}

// Not a fixed name in the temp folder, which every user of a Linux machine
// shares.
void TestUpdateDownloader::savesInTheUsersOwnFolder() {
    FakeServer server;
    server.files = {{"/app", "new version"}, {"/sums", sha256("new version") + "  app.bin\n"}};
    UpdateDownloader downloader;
    QSignalSpy finished(&downloader, &UpdateDownloader::finished);
    downloader.download(server.url("/app"), "app.bin", server.url("/sums"));
    QVERIFY(finished.wait(5000));
    const QString path = finished.first().first().toString();
    QVERIFY(path.startsWith(
        QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + '/'));
#if defined(Q_OS_UNIX)
    const auto others = QFileDevice::ReadGroup | QFileDevice::WriteGroup | QFileDevice::ExeGroup |
                        QFileDevice::ReadOther | QFileDevice::WriteOther | QFileDevice::ExeOther;
    QVERIFY(!(QFileInfo(UpdateDownloader::targetDirectory()).permissions() & others));
#endif
    QFile file(path);
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), QByteArray("new version"));
}

void TestUpdateDownloader::givesUpWhenTheServerGoesSilent_data() {
    QTest::addColumn<QByteArray>("stalled");
    QTest::newRow("checksums") << QByteArray("/sums");
    QTest::newRow("asset") << QByteArray("/app");
}

void TestUpdateDownloader::givesUpWhenTheServerGoesSilent() {
    QFETCH(QByteArray, stalled);
    FakeServer server;
    server.files = {{"/app", "new version"}, {"/sums", sha256("new version") + "  app.bin\n"}};
    server.stalled = stalled;
    UpdateDownloader downloader;
    downloader.setTransferTimeout(300);
    QSignalSpy finished(&downloader, &UpdateDownloader::finished);
    QSignalSpy failed(&downloader, &UpdateDownloader::failed);
    downloader.download(server.url("/app"), "app.bin", server.url("/sums"));
    QVERIFY(failed.wait(5000));
    QCOMPARE(finished.count(), 0);
    // Nothing half-written is left under the final name.
    QVERIFY(!QFile::exists(UpdateDownloader::targetDirectory() + "/app.bin"));
}

void TestUpdateDownloader::findsMatchingLine() {
    const QByteArray sums =
        "abc123  TraceView-2.5.3-windows-x64.exe\n"
        "def456  TraceView-2.5.3-linux-x64.tar.gz\n";
    QCOMPARE(findChecksum(sums, QStringLiteral("TraceView-2.5.3-windows-x64.exe")),
             QStringLiteral("abc123"));
    QCOMPARE(findChecksum(sums, QStringLiteral("TraceView-2.5.3-linux-x64.tar.gz")),
             QStringLiteral("def456"));
}

void TestUpdateDownloader::isCaseInsensitiveOnFilename() {
    const QByteArray sums = "ABC123  TraceView-2.5.3-windows-x64.exe\n";
    QCOMPARE(findChecksum(sums, QStringLiteral("traceview-2.5.3-windows-x64.exe")),
             QStringLiteral("abc123"));
}

void TestUpdateDownloader::returnsEmptyWhenNotListed() {
    const QByteArray sums = "abc123  TraceView-2.5.3-linux-x64.tar.gz\n";
    QVERIFY(findChecksum(sums, QStringLiteral("TraceView-2.5.3-windows-x64.exe")).isEmpty());
}

void TestUpdateDownloader::returnsEmptyWhenLinesAreRunTogether() {
    // Reproduces the exact release.yml bug: `Out-File -NoNewline` on the
    // Windows line meant `cat sha256-windows.txt sha256-linux.txt` glued the
    // two together with no separator -- the Windows filename ends up in the
    // MIDDLE of the resulting single line, not as its last token, so it must
    // not match, even though a human skimming the file might think it's there.
    const QByteArray sums =
        "abc123  TraceView-2.5.3-windows-x64.exedef456  TraceView-2.5.3-linux-x64.tar.gz\n";
    QVERIFY(findChecksum(sums, QStringLiteral("TraceView-2.5.3-windows-x64.exe")).isEmpty());
    // The merged line's last token IS the Linux filename, so that lookup
    // still "succeeds" -- but with the Windows line's hash (its own first
    // token), not the Linux one's. Documenting this (not asserting it's
    // fine) is the point: a merged SHA256SUMS.txt is a correctness hazard
    // release.yml must never produce again, not just a lookup miss.
    QCOMPARE(findChecksum(sums, QStringLiteral("TraceView-2.5.3-linux-x64.tar.gz")),
             QStringLiteral("abc123"));
}

}  // namespace

QTEST_MAIN(TestUpdateDownloader)
#include "test_updatedownloader.moc"
