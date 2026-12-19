#include "modules/youtube_playlist/YouTubePlaylistBackend.h"
#include <QtTest>
#include <QTcpServer>
#include <QTcpSocket>
#include <QNetworkReply>

class YouTubePlaylistTest : public QObject {
    Q_OBJECT
    static void configure(const QString &dir, const QString &base) {
        QFile f(dir + "/config.json");
        QVERIFY(f.open(QIODevice::WriteOnly));
        const QJsonObject tube{{"enabled",false},{"tater_server_url", base},{"tater_server_token","one"}};
        const QJsonObject local{{"playlist_input","PLlegacy1234567"}};
        const QJsonObject modules{{"com.240mp.youtube_playlist",local},{"com.240mp.usenet",tube}};
        f.write(QJsonDocument(QJsonObject{{"modules",modules}}).toJson());
    }
private slots:
    void serverPlaylists() {
        QTemporaryDir data;
        QTcpServer api;
        const auto fixture = qEnvironmentVariable("TATER_PUBLIC_FIXTURE");
        QString base = fixture;
        if (base.isEmpty()) {
            QVERIFY(api.listen(QHostAddress::LocalHost));
            base = "http://127.0.0.1:" + QString::number(api.serverPort());
            connect(&api,&QTcpServer::newConnection,&api,[&] {
                auto *socket=api.nextPendingConnection();
                connect(socket,&QTcpSocket::readyRead,socket,[socket] {
                    const auto req=socket->peek(socket->bytesAvailable());
                    if (!req.contains("\r\n\r\n")) return;
                    socket->readAll();
                    // Qt versions differ in how they capitalize HTTP field names.
                    QByteArray authorization;
                    for (const auto &line : req.split('\n')) {
                        const auto colon = line.indexOf(':');
                        if (colon > 0 && line.left(colon).compare("Authorization", Qt::CaseInsensitive) == 0)
                            authorization = line.mid(colon + 1).trimmed();
                    }
                    QCOMPARE(authorization, QByteArray("Bearer one"));
                    QVERIFY(req.startsWith("GET /api/v1/player/public-access"));
                    const auto path=req.split(' ').at(1);
                    QByteArray reply;
                    if (path.endsWith("/public-access"))
                        reply=R"({"playlists":[{"id":"PLfixture123456","title":"Cartoons"}]})";
                    else if (path.endsWith("/PLfixture123456/items"))
                        reply=R"({"items":[{"id":"abcdefghijk","title":"Pilot","duration":60,"url":"http://invalid/"}]})";
                    else {
                        QVERIFY(path.endsWith("/PLfixture123456/abcdefghijk/resolve?quality=480"));
                        reply=R"({"ready":true,"url":"https://invalid/"})";
                    }
                    reply="{\"success\":true,\"data\":"+reply+"}";
                    socket->write("HTTP/1.1 200 OK\r\nContent-Length: "+ QByteArray::number(reply.size())+"\r\n\r\n"+reply);
                    socket->disconnectFromHost();
                });
            });
        }
        configure(data.path(),base+"/api/");
        YouTubePlaylistBackend backend("",data.path());
        QSignalSpy library(&backend,&YouTubePlaylistBackend::libraryLoaded);
        QSignalSpy loaded(&backend,&YouTubePlaylistBackend::playlistLoaded);
        QSignalSpy resolved(&backend,&YouTubePlaylistBackend::videoStreamResolved);
        QSignalSpy errors(&backend,&YouTubePlaylistBackend::errorOccurred);
        backend.load_library();
        QTRY_COMPARE(library.size(),1);
        const auto rows=library.first().at(0).toList();
        QCOMPARE(rows.size(),1);
        QCOMPARE(rows.first().toMap()["title"].toString(),"Cartoons");
        backend.load_playlist(rows.first().toMap()["input"].toString());
        QTRY_COMPARE(loaded.size(),1);
        const auto video=loaded.first().at(1).toList().first().toMap();
        QCOMPARE(video["duration"].toInt(),60);
        QCOMPARE(video["url"].toString(),"PLfixture123456/abcdefghijk");
        backend.resolve_video_stream("first",video["url"].toString(),"480p");
        backend.cancel_video_stream_resolve();
        backend.resolve_video_stream("second",video["url"].toString(),"480p");
        QTRY_COMPARE(resolved.size(),1);
        QCOMPARE(resolved.first().first().toString(),"second");
        const auto result=resolved.first().at(1).toMap();
        QCOMPARE(result["url"].toString(),base+"/api/v1/player/public-access/PLfixture123456/abcdefghijk/stream?quality=480");
        QCOMPARE(result["headers"].toString(),"Authorization: Bearer one");
        QVERIFY(errors.isEmpty());
        if (!fixture.isEmpty()) {
            QNetworkAccessManager manager;
            QNetworkRequest req(QUrl(result["url"].toString()));
            req.setRawHeader("Authorization","Bearer one");
            req.setRawHeader("Range","bytes=2-6");
            QNetworkReply *stream=manager.get(req);
            QSignalSpy finished(stream,&QNetworkReply::finished);
            QTRY_COMPARE(finished.count(),1);
            QCOMPARE(stream->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(),206);
            QCOMPARE(stream->readAll(),"23456");
            return;
        }
        api.close();
        backend.load_library();
        QTRY_COMPARE(errors.count(),1);
        QVERIFY(errors.first().first().toString().contains("CANNOT REACH"));
        QCOMPARE(library.count(),1);
        configure(data.path(),{});
        backend.load_library();
        QCOMPARE(errors.count(),2);
        QVERIFY(errors.last().first().toString().contains("PAIR"));
        backend.resolve_video_stream("bad","https://www.youtube.com/watch?v=abcdefghijk","360p");
        QVERIFY(!resolved.last().at(1).toMap()["ok"].toBool());
    }
};

QTEST_GUILESS_MAIN(YouTubePlaylistTest)
#include "YouTubePlaylistTest.moc"
