#include <QtTest>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTimer>

#include "modules/youtube_playlist/YouTubePlaylistBackend.h"

class YouTubePlaylistTest : public QObject {
    Q_OBJECT
    QByteArray originalPath;

    void tool(const QString &directory, const QString &name, const QByteArray &body)
    {
        QDir().mkpath(directory + "/bin");
        QFile file(directory + "/bin/" + name);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("#!/bin/sh\n" + body);
        file.close();
        QVERIFY(file.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner
                                    | QFile::ReadGroup | QFile::ExeGroup
                                    | QFile::ReadOther | QFile::ExeOther));
        qputenv("PATH", (directory + "/bin:").toUtf8() + originalPath);
    }

private slots:
    void init() { originalPath = qgetenv("PATH"); }
    void cleanup() { qputenv("PATH", originalPath); }

    void uncachedPlaylistKeepsEventLoopResponsive()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        tool(directory.path(), "yt-dlp", "sleep 0.3\nprintf '%s' '{\"title\":\"Fixture\",\"entries\":[{\"id\":\"abcdefghijk\",\"title\":\"Video\",\"duration\":120}]}'\n");
        YouTubePlaylistBackend backend(directory.path(), directory.path());
        QSignalSpy loaded(&backend, &YouTubePlaylistBackend::playlistLoaded);
        int ticks = 0;
        QTimer heartbeat;
        connect(&heartbeat, &QTimer::timeout, [&ticks]() { ++ticks; });
        heartbeat.start(10);
        QElapsedTimer elapsed;
        elapsed.start();
        backend.load_playlist("PLfixture");
        QVERIFY2(elapsed.elapsed() < 100, "Playlist loading blocked the menu thread");
        QTRY_COMPARE_WITH_TIMEOUT(loaded.count(), 1, 3000);
        QVERIFY(ticks >= 5);
        QCOMPARE(loaded.at(0).at(0).toString(), QString("Fixture"));
        QCOMPARE(loaded.at(0).at(1).toList().size(), 1);
    }

    void leavingPlaylistDiscardsPendingResult()
    {
        QTemporaryDir directory;
        tool(directory.path(), "yt-dlp", "sleep 0.4\nprintf '%s' '{\"title\":\"Late\",\"entries\":[{\"id\":\"abcdefghijk\"}]}'\n");
        YouTubePlaylistBackend backend(directory.path(), directory.path());
        QSignalSpy loaded(&backend, &YouTubePlaylistBackend::playlistLoaded);
        QSignalSpy errors(&backend, &YouTubePlaylistBackend::errorOccurred);
        backend.load_playlist("PLcancel");
        QTest::qWait(50);
        backend.cancel_playlist_load();
        QTest::qWait(600);
        QCOMPARE(loaded.count(), 0);
        QCOMPARE(errors.count(), 0);
    }

    void failedExtractorUsesHtmlFallback()
    {
        QTemporaryDir directory;
        tool(directory.path(), "yt-dlp", "exit 1\n");
        tool(directory.path(), "curl", "cat <<'HTML'\n<meta property=\"og:title\" content=\"Fallback\"><script>var ytInitialData={\"contents\":{\"playlistVideoRenderer\":{\"videoId\":\"abcdefghijk\",\"title\":{\"simpleText\":\"Video\"}}}};</script>\nHTML\n");
        YouTubePlaylistBackend backend(directory.path(), directory.path());
        QSignalSpy loaded(&backend, &YouTubePlaylistBackend::playlistLoaded);
        backend.load_playlist("PLfallback");
        QTRY_COMPARE_WITH_TIMEOUT(loaded.count(), 1, 3000);
        QCOMPARE(loaded.at(0).at(1).toList().size(), 1);
    }
};

QTEST_GUILESS_MAIN(YouTubePlaylistTest)
#include "YouTubePlaylistTest.moc"
