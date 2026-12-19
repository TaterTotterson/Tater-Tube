#include "modules/usenet/UsenetBackend.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQmlExpression>
#include <QTcpServer>
#include <QTcpSocket>
#include <QUrlQuery>
#include <QtTest>

// Exercise the real backend, response parser, guide, timers and channel surfacing.
// Only the HTTP server and mpv are stand-ins. All times are server-relative.
class TubeTvModeTest : public QObject {
    Q_OBJECT

    static QJsonObject program(QString name, double start, double end, double offset = 0) {
        return {{"kind", "movie"}, {"title", name}, {"start", start}, {"end", end},
                {"mediaOffset", offset}, {"duration", end - start},
                {"streamUrl", "http://fixture/" + name + "?token=test"}};
    }

    static QJsonObject channel(QString number, QJsonArray schedule) {
        return {{"number", number}, {"title", "Station " + number}, {"schedule", schedule},
                {"totalDuration", 43200}};
    }

    static QJsonObject lineup(int elapsed, QJsonArray channels) {
        const auto start = QDateTime::fromString("2025-01-02T12:00:00Z", Qt::ISODate);
        return {{"channels", channels}, {"startedAt", start.toString(Qt::ISODate)},
                {"serverNow", start.addSecs(elapsed).toString(Qt::ISODate)},
                {"settings", QJsonObject{{"auto_channels", false}, {"commercials_enabled", false}}}};
    }

private slots:
    void playerWindow() {
        QTemporaryDir data;
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost, 0));
        const auto url = QString("http://127.0.0.1:%1/api").arg(server.serverPort());
        QFile config(data.filePath("config.json"));
        QVERIFY(config.open(QIODevice::WriteOnly));
        config.write(QJsonDocument(QJsonObject{{"modules", QJsonObject{{"com.240mp.usenet", QJsonObject{
            {"tater_server_url", url}, {"tater_server_token", "fixture"}
        }}}}}).toJson());
        config.close();

        auto show = program("show", 1000, 1100, 30);
        auto next = program("next", 1100, 1200);
        auto other = channel("03", {program("other", 1000, 1600)});
        auto response = lineup(1025, {other, channel("02", {show, next})});
        int status = 200;
        int requests = 0;
        connect(&server, &QTcpServer::newConnection, this, [&] {
            auto *socket = server.nextPendingConnection();
            connect(socket, &QTcpSocket::readyRead, socket, [&, socket] {
                if (!socket->peek(socket->bytesAvailable()).contains("\r\n\r\n")) return;
                const auto request = socket->readAll();
                if (request.startsWith("GET /api/tater/streams/active ")) {
                    socket->write("HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: 2\r\n\r\n[]");
                    socket->disconnectFromHost();
                    return;
                }
                QVERIFY(request.startsWith("GET /api/tater/tv/lineup?window=player HTTP/"));
                QVERIFY(request.toLower().contains("authorization: bearer fixture"));
                ++requests;
                const auto json = QJsonDocument(QJsonObject{{"data", response}}).toJson();
                socket->write("HTTP/1.1 " + QByteArray::number(status) + " Test\r\nConnection: close\r\n"
                              "Content-Type: application/json\r\nContent-Length: " +
                              QByteArray::number(json.size()) + "\r\n\r\n" + json);
                socket->disconnectFromHost();
            });
        });

        const QString base = QStringLiteral(TATER_TUBE_TEST_APP_ROOT);
        UsenetBackend backend(base, data.path());
        QQmlEngine engine;
        engine.addImportPath(base + "/views");
        engine.rootContext()->setContextProperty("usenetBackend", &backend);
        QQmlComponent ui(&engine);
        ui.setData(R"QML(
import QtQuick
import "modules/usenet/views" as Tube
Item {
    id: root
    width: 640; height: 480
    property real sw: width
    property real sh: height
    property color primaryColor: "orange"
    property color secondaryColor: "white"
    property string globalFont: "DejaVu Sans"
    property string currentTheme: "Broadcast Test"
    function uiFont(scale) { return Math.round(scale * sh) }
    property var menuSoundPlayer: null
    property QtObject appCore: QtObject {
        property string appVersion: "Fixture"
        property bool services: true
        function get_setting(moduleId, key) {
            if (key === "tater_bumpers_live_tv") return "OFF"
            if (key === "tube_tv_guide_channel" || key === "tube_tv_teletext") return services
            return ""
        }
    }
    property QtObject mpvController: QtObject {
        property int loads: 0
        property string lastUrl: ""
        property bool running: false
        signal positionChanged(int ms)
        signal playbackFinishedNaturally(int position, int duration)
        signal playbackFinished(int position, int duration)
        signal playbackFailed()
        signal scriptMessageReceived(string message, string arg)
        function setViewingContext(context) {}
        function sendScriptMessage(message, arg) {}
        function loadAndPlay(url) { lastUrl = url; ++loads; running = true }
        function stop() { running = false; playbackFinished(0, 0) }
    }
    property alias tv: screen
    Tube.TubeTvMode { id: screen; anchors.fill: parent; tuneDelayMs: 5 }
}
)QML", QUrl::fromLocalFile(base + "/TubeTvTest.qml"));
        QVERIFY2(ui.isReady(), qPrintable(ui.errorString()));
        QScopedPointer<QObject> root(ui.create());
        QVERIFY2(root, qPrintable(ui.errorString()));
        const auto js = [&](const QString &code) {
            QQmlExpression expression(qmlContext(root.data()), root.data(), code);
            const auto result = expression.evaluate();
            if (expression.hasError())
                QTest::qFail(qPrintable(expression.error().toString()), __FILE__, __LINE__);
            return result;
        };
        const auto loads = [&] { return js("mpvController.loads").toInt(); };
        const auto urlPlaying = [&] { return QUrl(js("mpvController.lastUrl").toString()); };
        QTRY_COMPARE(loads(), 1);
        QCOMPARE(requests, 1);
        QCOMPARE(urlPlaying().path(), "/show");
        // 25 seconds into a resumed segment with 30 seconds of media offset.
        const double seek = QUrlQuery(urlPlaying()).queryItemValue("start").toDouble();
        QVERIFY(seek >= 55 && seek < 58);
        QCOMPARE(js("tv.channels.map(c => c.number).join(',')").toString(),
                 "03,02,100,101,200,300,400,500,600,888,999");
        QCOMPARE(js("tv.guideDisplayChannels.length").toInt(), 2);
        QCOMPARE(js("tv.guideNextRows(tv.selectedChannel(), 1, 2).length").toInt(), 0);
        QVERIFY(js("tv.findScheduleItem(tv.selectedChannel(), tv.startedAtMs + 1200000) === null").toBool());

        // Reorder channels while the current program is still active.
        response = lineup(1040, {channel("02", {show, next}), other});
        js("tv.refreshServerLineup()");
        QTRY_VERIFY(!js("tv.refreshingServerLineup").toBool());
        QCOMPARE(js("tv.currentIndex").toInt(), 0);
        QCOMPARE(loads(), 1);
        status = 503;
        js("tv.refreshServerLineup()");
        QTRY_VERIFY(!js("tv.refreshingServerLineup").toBool());
        QCOMPARE(loads(), 1);
        QVERIFY(!js("tv.noSignalVisible").toBool());

        // A late refresh has dropped the old row. Join the current program
        // instead of skipping it or restarting the first row in the old window.
        status = 200;
        response = lineup(1120, {channel("02", {next}), other});
        js("tv.refreshServerLineup()");
        QTRY_COMPARE(loads(), 2);
        QCOMPARE(urlPlaying().path(), "/next");
        QVERIFY(QUrlQuery(urlPlaying()).queryItemValue("start").toDouble() >= 20);
        // A late EOF for the previous file cannot skip the newly tuned one.
        js("mpvController.playbackFinishedNaturally(100000, 100000)");
        QVERIFY(js("tv.streamStarted").toBool());
        js("mpvController.scriptMessageReceived('240mp-ota-file-loaded', '')");
        js("mpvController.playbackFinishedNaturally(80000, 100000)");
        QTRY_VERIFY(!js("tv.refreshingServerLineup").toBool());
        QVERIFY(js("tv.waitingForLineup").toBool());
        QCOMPARE(loads(), 2);
        auto third = program("third", 1200, 1400);
        response = lineup(1201, {channel("02", {third}), other});
        js("tv.refreshServerLineup()");
        QTRY_COMPARE(loads(), 3);
        QCOMPARE(urlPlaying().path(), "/third");

        js("tv.tuneIndex(tv.channelIndex('200'), true)");
        QVERIFY(js("tv.teletextVisible").toBool());
        response = lineup(1204, {other, channel("02", {third})});
        js("tv.refreshServerLineup()");
        QTRY_VERIFY(!js("tv.refreshingServerLineup").toBool());
        QCOMPARE(js("tv.selectedChannel().number").toString(), "200");
        QCOMPARE(js("tv.channels[tv.previousIndex].number").toString(), "02");
        QVERIFY(js("tv.teletextGuideRows().some(line => line.text.includes('THIRD'))").toBool());
        QVERIFY(js("tv.teletextStatusRows().some(line => line.text.includes('COMMERCIALS ..... OFF'))").toBool());
        QCOMPARE(loads(), 3);
        js("tv.tuneIndex(tv.channelIndex('999'), true)");
        QVERIFY(js("tv.guideChannelVisible").toBool());
        js("tv.tuneLastChannel()");
        QTRY_VERIFY(js("tv.teletextVisible").toBool());
        js("appCore.services = false");
        js("tv.refreshServerLineup()");
        QTRY_COMPARE(loads(), 4);
        QCOMPARE(js("tv.channels.length").toInt(), 2);
        QCOMPARE(js("tv.selectedChannel().number").toString(), "02");

        // A commercial uses its server URL. Advance on the wall clock even if
        // the decoder hasn't reached EOF, skipping only the disabled bumper.
        const QJsonObject spot{{"kind", "commercial"}, {"start", 1600}, {"end", 1600.65},
                               {"url", "http://fixture/spot"}};
        const QJsonObject bumper{{"kind", "tater_bumper"}, {"start", 1600.65}, {"end", 1605},
                                 {"url", "http://fixture/bumper"}};
        response = lineup(1600, {channel("02", {spot, bumper, program("resume", 1605, 1800, 250)})});
        js("tv.refreshServerLineup()");
        QTRY_COMPARE(loads(), 5);
        QCOMPARE(urlPlaying().path(), "/spot");
        QTRY_COMPARE(loads(), 6);
        QCOMPARE(urlPlaying().path(), "/resume");
        QCOMPARE(QUrlQuery(urlPlaying()).queryItemValue("start").toDouble(), 250.);

        // No playable successor is available yet. A disabled bumper at the end
        // must not recursively restart the same window or spin on the network.
        response = lineup(1601, {channel("02", {bumper})});
        js("tv.tuneIndex(0, true)");
        js("tv.refreshServerLineup()");
        QTRY_VERIFY(!js("tv.refreshingServerLineup").toBool());
        QVERIFY(js("tv.waitingForLineup").toBool());
        const int before = requests;
        QTest::qWait(100);
        QCOMPARE(requests, before);
        QVERIFY(js("tv.noSignalVisible").toBool());
    }
};
QTEST_MAIN(TubeTvModeTest)
#include "TubeTvModeTest.moc"
