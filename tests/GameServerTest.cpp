#include "modules/retro/GamePortCatalog.h"
#include "modules/retro/RetroBackend.h"
#include "modules/retro/RetroControls.h"
#include <QtTest>
#include <QQmlEngine>
#include <QQmlContext>
#include <QQmlComponent>
#include <QQuickWindow>
#include <QQuickItem>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTcpSocket>

namespace {
    static void save(const QString &path, const QByteArray &data) {
        QVERIFY(QDir().mkpath(QFileInfo(path).absolutePath()));
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        QCOMPARE(f.write(data), data.size());
    }
    static QByteArray read(const QString &path) {
        QFile f(path);
        return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
    }
    static void config(const QString &dir, const QString &player, QJsonObject retro = {},
                       QString base = qEnvironmentVariable("TATER_GAME_FIXTURE", "localhost")) {
        const QJsonObject tube{{"tater_server_url", base + "/api/"},
                               {"tater_server_token", player}};
        const QJsonObject modules{{"com.240mp.usenet", tube}, {"com.240mp.retro", retro}};
        save(dir + "/config.json", QJsonDocument(QJsonObject{{"modules", modules}}).toJson());
    }
}
class GameServerTest : public QObject {
    Q_OBJECT
public:
    Q_INVOKABLE QVariantMap get_module_info(const QString &) { return {}; }
    Q_INVOKABLE QVariant get_setting(const QString &,const QString &) { return false; }
    Q_INVOKABLE void recordTaterActivity(QString,QString,QString,QString,QVariant) {}
signals:
    void moduleSettingChanged(QString,QString,QVariant);
private slots:
    void sourceAndContainment();
    void emulatorMovement();
    void extendedSystems();
    void qmlScreens();
    void pairedPlayers();
};

void GameServerTest::emulatorMovement()
{
    QTemporaryDir dir;
    const QString id(64, 'a'), other(64, 'b');
    const QString psx = "pcsx_rearmed_libretro.so";
    RetroBackend backend(dir.path(), dir.path());
    auto cfg = [&](QString system, QString game = {}, QString core = {}, QString native = {}) {
        QString text;
        QTextStream out(&text);
        RetroControls::write(out, dir.path(), system, game, core, native);
        out.flush();
        return text;
    };
    QVERIFY(cfg("nes").contains("input_autodetect_enable = \"true\""));
    QVERIFY(!backend.saveMovement("ports", {}, "dpad"));
    QVERIFY(!backend.saveMovement("nes", id, "dualshock"));
    QVERIFY(!backend.saveMovement("psx", "invalid", "dualshock"));
    auto bind = [](QString token, QString value) {
        const bool axis = value.startsWith('+') || value.startsWith('-');
        return QJsonObject{{"inputToken",token},{"retroType",axis ? "axis" : "btn"},{"retroValue",value}};
    };
    const QJsonObject pad{{"left",bind("dpleft","h0left")},{"right",bind("dpright","h0right")},
        {"up",bind("dpup","h0up")},{"down",bind("dpdown","h0down")},
        {"b",bind("a","0")},{"a",bind("b","1")},{"x",bind("y","3")},{"y",bind("x","2")}};
    auto xbox = pad;
    xbox["l_x_minus"] = bind("leftx-","-0"); xbox["l_x_plus"] = bind("leftx+","+0");
    xbox["l_y_minus"] = bind("lefty-","-1"); xbox["l_y_plus"] = bind("lefty+","+1");
    xbox["r_x_minus"] = bind("rightx-","-3"); xbox["r_x_plus"] = bind("rightx+","+3");
    xbox["l2"] = bind("lefttrigger+","+2");
    const auto map = dir.filePath("controller-map.json");
    save(map, QJsonDocument(QJsonObject{{"bindings",xbox}}).toJson());
    const auto digital = cfg("psx",id,psx);
    for (int i = 1; i <= 4; ++i) {
        QVERIFY(digital.contains(QString("input_player%1_analog_dpad_mode = \"3\"").arg(i)));
        QVERIFY(digital.contains(QString("input_libretro_device_p%1 = \"1\"").arg(i)));
    }
    QVERIFY(digital.contains("input_player1_left_btn = \"h0left\""));
    QVERIFY(digital.contains("input_player1_l_x_minus_axis = \"-0\""));
    QVERIFY(digital.contains("input_player1_b_btn = \"0\""));
    QVERIFY(digital.contains("input_player1_x_btn = \"3\""));
    for (const auto &system : {"snes","snesmsu1","nes","gb","gba","genesis","pce","neogeo"})
        QCOMPARE(cfg(system),digital);
    QVERIFY(backend.saveMovement("psx", id, "dualshock"));
    const auto dual = cfg("psx",id,psx);
    QVERIFY(dual.contains("input_libretro_device_p1 = \"517\""));
    QVERIFY(dual.contains("input_player1_analog_dpad_mode = \"0\""));
    QVERIFY(dual.contains("input_player1_r_x_plus_axis = \"+3\""));
    QVERIFY(cfg("psx",id,"swanstation_libretro.so").contains("input_libretro_device_p1 = \"261\""));
    QCOMPARE(cfg("psx",other,psx),digital);
    QVERIFY(backend.saveMovement("psx", {}, "dualshock"));
    QVERIFY(backend.saveMovement("psx", id, "dpad"));
    QCOMPARE(cfg("psx",id,psx),digital);
    QCOMPARE(cfg("psx",other,psx),dual);
    QVERIFY(backend.saveMovement("psx", id, "inherit"));
    QCOMPARE(cfg("psx",id,psx),dual);
    QVERIFY(backend.saveMovement("psx", {}, "dpad"));
    QCOMPARE(cfg("psx",id,psx),digital);

    const auto analog = cfg("n64");
    QVERIFY(analog.contains("input_player1_analog_dpad_mode = \"1\""));
    QVERIFY(analog.contains("input_player1_l_x_minus_btn = \"nul\""));
    QVERIFY(backend.saveMovement("n64", id, "stick"));
    const auto stick = cfg("n64",id);
    QVERIFY(stick.contains("input_player1_l_x_minus_btn = \"h0left\""));
    QVERIFY(stick.contains("input_player1_l_x_minus_axis = \"-0\""));
    QVERIFY(stick.contains("input_player1_left_btn = \"nul\""));
    QVERIFY(stick.contains("input_player1_l2_axis = \"+2\""));
    QCOMPARE(cfg("n64",other),analog);
    QCOMPARE(cfg("dreamcast",id),analog);
    if (const auto output = qEnvironmentVariable("TATER_GAME_PREVIEW"); !output.isEmpty()) {
        save(output+"digital.cfg",digital.toUtf8()); save(output+"dualshock.cfg",dual.toUtf8());
        save(output+"analog.cfg",analog.toUtf8()); save(output+"stick.cfg",stick.toUtf8());
    }

    auto custom = pad;
    custom["left"] = bind("dpright","h0right"); custom["right"] = bind("dpleft","h0left");
    const QJsonObject builtIn{{"bindings",custom},{"name","muOS-Keys"},{"joystick_index",0}};
    const QJsonObject external{{"bindings",xbox},{"name","Xbox"},{"joystick_index",1}};
    save(map,QJsonDocument(QJsonObject{{"bindings",xbox},{"players",QJsonArray{external,builtIn}}}).toJson());
    const auto native = dir.filePath("device.cfg");
    save(native, "input_player1_reserved_device = \"muOS-Keys\"\ninput_player1_b_btn = \"1\"\n"
                 "input_player1_left_btn = \"h0left\"\ninput_player1_right_btn = \"h0right\"\n");
    const auto players = cfg("n64",id,{},native);
    QVERIFY(players.contains("input_player1_joypad_index = \"1\""));
    QVERIFY(players.contains("input_player1_device_reservation_type = \"0\""));
    QVERIFY(players.contains("input_player2_joypad_index = \"0\""));
    QVERIFY(players.contains("input_player2_b_btn = \"1\""));
    QVERIFY(players.contains("input_player2_l_x_minus_btn = \"h0right\""));
    QVERIFY(players.contains("input_player2_l_x_minus_axis = \"nul\""));
    QVERIFY(cfg("n64").contains("input_player2_l_x_minus_btn = \"h0right\""));
    QVERIFY(backend.saveMovement("n64", {}, "separate"));
    QVERIFY(cfg("n64").contains("input_player2_l_x_minus_btn = \"nul\""));
}

void GameServerTest::sourceAndContainment() {
        QTemporaryDir d;
        config(d.path(),"one");
        const GameServer paired(d.path());
        QVERIFY(paired.paired());
        for (const auto &source : {"RetroNAS", "Local Storage", "Automatic"}) {
            config(d.path(),"one",{{"local_path","/tmp/roms"},{"retronas_host","nas"},{"game_source",source}});
            QVERIFY(GameServer(d.path()).samePlayer(paired));
        }
        config(d.path(),"one",{{"local_path","/tmp/roms"},{"game_source","Tater Tube Server"},{"game_sync",false}});
        GameServer server(d.path());
        QVERIFY(server.paired() && !server.cloud);
        for (const auto &bad : {"../save", "x/../../save", "/etc/file", "a\\b", "C:/other", "a//b", "x\nname", ".hidden"})
            QVERIFY(!GameServer::safePath(bad));
        QVERIFY(GameServer::safePath("disc 2/track.bin"));
        const auto id = QString(64, 'b');
        QVERIFY(server.enqueue(id, "favorite", true));
        QVERIFY(server.activity(false).value(id).toMap().value("favorite").toBool());
        const QVariantMap file{{"id",id},{"size",1},{"name","../no.nes"}};
        const QVariantMap game{{"id",id},{"files",QVariantList{file}}};
        QVERIFY(server.prepare(game,{}, {}, {}, {}, {}).contains("error"));
        const auto check = [&](const QString &system, const QString &name, int size) {
            QVariantList files{
                QVariantMap{{"id",id},{"size",1},{"name","Game.sfc"}},
                QVariantMap{{"id",id},{"size",0},{"name","Game.msu"}},
                QVariantMap{{"id",id},{"size",size},{"name",name}}};
            const QVariantMap entry{{"id",id},{"system",system},{"files",files}};
            return server.prepare(entry,{}, {}, {}, {}, {}).value("error").toString();
        };
        QCOMPARE(check("snes", "Game-1.pcm", 10), "INVALID GAME OR BIOS FILE");
        QCOMPARE(check("snesmsu1", "Game-1.pcm", 0), "INVALID GAME OR BIOS FILE");
        QCOMPARE(check("snesmsu1", "Other-1.pcm", 10), "INVALID MSU-1 TRACK");
        QCOMPARE(check("snesmsu1", "Game-65536.pcm", 10), "INVALID MSU-1 TRACK");
    }

void GameServerTest::extendedSystems() {
    const bool testMode = QStandardPaths::isTestModeEnabled();
    QStandardPaths::setTestModeEnabled(true);
    auto restoreMode = qScopeGuard([testMode]{ QStandardPaths::setTestModeEnabled(testMode); });
    struct Platform { QString id, folder, ext, core; };
    const QList<Platform> platforms{
        {"3do", "Panasonic 3DO", "cue", "opera"},
        {"amiga", "Commodore Amiga", "adf", "puae"},
        {"amstradcpc", "CPC", "dsk", "cap32"},
        {"atari800", "Atari 800", "atr", "atari800"},
        {"atarist", "Atari ST", "st", "hatari"},
        {"jaguar", "Atari Jaguar", "j64", "virtualjaguar"},
        {"c64", "C64", "d64", "vice_x64"},
        {"dreamcast", "Sega Dreamcast", "gdi", "flycast"},
        {"neogeocd", "NeoCD", "chd", "neocd"},
        {"nds", "Nintendo DS", "nds", "desmume2015"},
        {"pcecd", "TurboGrafx-CD", "chd", "mednafen_pce_fast"},
        {"pcfx", "PC-FX", "chd", "mednafen_pcfx"},
        {"saturn", "Saturn", "chd", "yabasanshiro"},
        {"psp", "PlayStation Portable", "cso", "ppsspp"},
        {"snes", "nintendo/superfamicom", "smc", "snes9x"},
        {"snesmsu1", "nintendo/superfamicom/msu1", "sfc", "snes9x"},
        {"zxspectrum", "ZX Spectrum", "tzx", "fuse"},
    };
    QTemporaryDir runtime, data;
    const bool external = qEnvironmentVariableIsSet("TATER_EXTENDED_CONSOLES")
                          && !qEnvironmentVariableIsEmpty("TATER_GAME_FIXTURE");
    QJsonArray games;
    QHash<QByteArray, QByteArray> files;
    bool stallFile = false, waitingForFile = false;
    QTcpServer api;
    if (external) config(data.path(), "one");
    else {
        QVERIFY(api.listen(QHostAddress::LocalHost));
        config(data.path(), "one", {{"game_sync", false}}, "http://127.0.0.1:" + QString::number(api.serverPort()));
        connect(&api, &QTcpServer::newConnection, &api, [&] {
            auto *socket = api.nextPendingConnection();
            connect(socket, &QTcpSocket::readyRead, socket, [&, socket] {
                if (!socket->canReadLine()) return;
                const auto route = socket->readLine().split(' ').value(1);
                socket->readAll();
                QByteArray body = R"({"data":{}})";
                if (route.endsWith("/catalog")) {
                    const QJsonObject data{{"games", games}, {"bios", QJsonObject{}}};
                    body = QJsonDocument(QJsonObject{{"data", data}}).toJson();
                } else if (route.contains("/files/")) {
                    if (stallFile) { waitingForFile = true; return; }
                    body = files.value(route.split('/').last());
                }
                socket->write("HTTP/1.1 200 OK\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body);
                socket->disconnectFromHost();
            });
        });
    }
    const auto bin = runtime.filePath("vendor/retroarch/bin");
    const auto log = runtime.filePath("launch.log");
    save(bin + "/retroarch", ("#!/bin/sh\nprintf '%s\\n' \"$@\" > '" + log + "'\n").toUtf8());
    QVERIFY(QFile::setPermissions(bin + "/retroarch", QFile::ReadOwner|QFile::WriteOwner|QFile::ExeOwner));
    const auto env = qgetenv("PATH");
    qputenv("PATH", bin.toUtf8()+":"+env);
    auto resetPath = qScopeGuard([env]{qputenv("PATH",env);});
    for (const auto &p : platforms) {
        save(runtime.filePath("vendor/retroarch/cores/" + p.core + "_libretro.so"), "fixture");
        QJsonArray parts;
        auto add = [&](QString name, QByteArray body) {
            const auto id = QByteArray::number(files.size()+1,16).rightJustified(64,'0');
            files.insert(id,body);
            parts.append(QJsonObject{{"id",QString::fromLatin1(id)}, {"name",name}, {"size",body.size()}});
        };
        if (p.id == "3do") {
            add("Game.cue", "FILE \"track.bin\" BINARY\n");
            add("track.bin", "game");
        } else if (p.id == "dreamcast") {
            add("Game.gdi", "1\n1 0 4 2352 track.bin 0\n");
            add("track.bin", "game");
        } else if (p.id == "snesmsu1") {
            add("Game.sfc", "game");
            add("Game.msu", "");
            add("Game-1.pcm", "audio");
        } else add("Game." + p.ext, "game");
        games.append(QJsonObject{{"id", parts.first().toObject()["id"]}, {"system",p.id}, {"title","Game"},
                                 {"folder",p.folder}, {"files", parts}});
    }
    // A system without a core must stay out of the list.
    auto unsupported = games.first().toObject();
    unsupported["system"] = "nes";
    unsupported["files"] = QJsonArray{QJsonObject{{"name","NoCore.nes"}}};
    games.append(unsupported);
    const auto bios = data.filePath("retroarch/system/");
    save(bios + "PPSSPP/ppge_atlas.zim", "asset");
    if (!external) {
        for (const auto &name : {"syscard3.pce","pcfx.rom","saturn_bios.bin","tos.img"})
            save(bios + name, "firmware");
    }
    RetroBackend backend(runtime.path(), data.path());
    QSignalSpy systems(&backend, &RetroBackend::systemsLoaded);
    QSignalSpy loaded(&backend, &RetroBackend::gamesLoaded);
    QSignalSpy failed(&backend, &RetroBackend::errorOccurred);
    QSignalSpy finished(&backend, &RetroBackend::gameFinished);
    QSignalSpy progress(&backend, &RetroBackend::downloadProgress);
    backend.load_systems();
    QTRY_VERIFY(!systems.isEmpty() || !failed.isEmpty());
    if (!failed.isEmpty()) QFAIL(qPrintable(failed.first().first().toString()));
    QCOMPARE(systems.last().first().toList().size(), platforms.size());
    for (const auto &p : platforms) {
        backend.load_games(p.id);
        auto games = loaded.last().first().toList();
        QCOMPARE(games.size(), 1);
        const auto path = games.first().toMap().value("path").toString();
        if (!external && p.id == "3do") {
            backend.launch_game(p.id, path);
            QTRY_COMPARE(failed.size(), 1);
            QVERIFY(failed.takeFirst().first().toString().contains("panafz1.bin"));
            save(bios + "panafz10.bin", "firmware");
        }
        if (!external && p.id == "amiga") {
            stallFile = true;
            progress.clear();
            backend.launch_game(p.id, path);
            QTRY_VERIFY(waitingForFile && !progress.isEmpty());
            QCOMPARE(progress.first().first().toLongLong(), 0);
            QVERIFY(backend.isRunning());
            backend.stop_game(); // Home action during a stalled transfer.
            QVERIFY(!backend.isRunning());
            QCOMPARE(finished.size(), 1);
            QVERIFY(QThreadPool::globalInstance()->waitForDone(3000));
            QCoreApplication::processEvents();
            QVERIFY(failed.isEmpty());
            finished.clear();
            stallFile = false;
        }
        progress.clear();
        backend.launch_game(p.id, path);
        QTRY_VERIFY_WITH_TIMEOUT(!finished.isEmpty() || !failed.isEmpty(), 8000);
        if (!failed.isEmpty()) QFAIL(qPrintable(failed.first().first().toString()));
        finished.clear();
        if (!external && p.id == "dreamcast") {
            // A multi-file disc dials once. Replaying from cache stays silent.
            QVERIFY(progress.size() >= 2);
            QCOMPARE(progress.first().first().toLongLong(), 0);
            QVERIFY(progress.first().at(1).toLongLong() > 0);
            for (const auto &event : progress.mid(1)) QVERIFY(event.first().toLongLong() > 0);
            QCOMPARE(progress.last().first(), progress.first().at(1));
            progress.clear();
            backend.launch_game(p.id, path);
            QTRY_VERIFY_WITH_TIMEOUT(!finished.isEmpty() || !failed.isEmpty(), 8000);
            QVERIFY(failed.isEmpty());
            QVERIFY(progress.isEmpty());
            finished.clear();
        }
        const auto args = read(log);
        QVERIFY2(args.contains((p.core + "_libretro.so").toUtf8()), qPrintable(p.id));
        QVERIFY2(args.contains(("Game." + p.ext).toUtf8()), qPrintable(p.id));
        if (p.id == "snesmsu1" || p.id == "snes") {
            const auto main = QString::fromUtf8(args.trimmed().split('\n').last());
            const auto folder = QFileInfo(main).dir();
            QCOMPARE(folder.exists("Game.msu"), p.id == "snesmsu1");
            if (p.id == "snesmsu1") {
                QCOMPARE(QFileInfo(folder.filePath("Game.msu")).size(), 0);
                QCOMPARE(read(folder.filePath("Game-1.pcm")), "audio");
                QVERIFY(!folder.exists("Other-1.pcm"));
            }
        }
        if (p.id == "dreamcast" || p.id == "3do") {
            const auto main = QString::fromUtf8(args.trimmed().split('\n').last());
            QCOMPARE(read(QFileInfo(main).dir().filePath("track.bin")), "game");
        }
    }
    QThreadPool::globalInstance()->waitForDone(5000);
}

void GameServerTest::qmlScreens() {
        QTemporaryDir temp;
        config(temp.path(),"",{{"game_source","Tater Tube Server"}});
        RetroBackend backend(temp.path(),temp.path());
        QQmlEngine engine;
        engine.rootContext()->setContextProperty("appCore",this);
        engine.rootContext()->setContextProperty("retroBackend",&backend);
        engine.rootContext()->setContextProperty("menuSoundPlayer",QVariant::fromValue<QObject *>(nullptr));
        engine.rootContext()->setContextProperty("qtQuickEffectsAvailable",false);
        engine.addImportPath(TATER_TUBE_TEST_APP_ROOT "/views");
        QQmlComponent component(&engine);
        component.setData(R"QML(import QtQuick
Item {
 id: root
 width: 640; height: 480
 property real sw: width
 property real sh: height
 property bool handheldUi: true
 property bool menuAnimationsActive: true
 property real contentLeft: sw*0.05
 property real contentTop: sh*0.18
 property real contentHeight: sh*0.65
 property real contentWidth: sw*0.90
 property real headerLeft: contentLeft
 property real headerTop: sh*0.05
 property real menuRowHeight: sh*0.08
 property color primaryColor: "white"
 property color secondaryColor: "#bbbbbb"
 property color tertiaryColor: "#777777"
 property color surfaceColor: "#111111"
 property color accentColor: "#ff8800"
 property string currentTheme: "Off Air"
 property bool staticBackgroundEnabled: false
 FontLoader { id: vcr; source: "assets/fonts/VCR_OSD_MONO_1.001.ttf" }
 property string globalFont: vcr.name
 property var hints: ({select:"A", back:"B"})
 property string vcrClockText: "8:44 PM"
 property var platformCapabilities: ({})
 function uiFont(scale) { return sh*scale*1.25 }
 property alias page: loader.item
 Loader { id: loader; anchors.fill: parent; source: "modules/retro/views/Root.qml" }
})QML", QUrl::fromLocalFile(TATER_TUBE_TEST_APP_ROOT "/wrapper.qml"));
        QVERIFY2(component.isReady(),qPrintable(component.errorString()));
        QScopedPointer<QObject> obj(component.create()); QVERIFY(obj);
        auto *page = obj->property("page").value<QObject*>(); QVERIFY(page);
        QCOMPARE(page->property("mode").toString(),"message");
        auto *item = qobject_cast<QQuickItem *>(obj.data());
        QQuickWindow window;
        item->setParentItem(window.contentItem());
        const auto out = qEnvironmentVariable("TATER_GAME_PREVIEW");
        auto *list = page->findChild<QQuickItem *>("systemList");
        QVERIFY(list);
        const QVariantList homeRows{
            QVariantMap{{"symbol","picks"},{"label","Tater's Picks"}},
            QVariantMap{{"symbol","tube"},{"label","The Tube"}},
            QVariantMap{{"symbol","air"},{"label","Over the Air"}},
            QVariantMap{{"symbol","public"},{"label","Public Access"}},
            QVariantMap{{"symbol","tape"},{"label","Tape Deck"}},
            QVariantMap{{"symbol","games"},{"label","Game Center"}},
            QVariantMap{{"symbol","pc"},{"label","PC Link"}}};
        page->setProperty("navParams", QVariantMap{{"homeRows",homeRows}});
        obj->setProperty("menuAnimationsActive", false);
        page->setProperty("statusText","LOADING GAME LIBRARY");
        window.resize(640,480);
        window.show();
        QTest::qWait(40);
        page->setProperty("mode","loading");
        auto *link = page->findChild<QQuickItem *>("cartridgeLink");
        QVERIFY(link);
        QVERIFY(link->isVisible());
        QVERIFY(!page->findChild<QQuickItem *>("romDownload"));
        auto *cart = link->findChild<QQuickItem *>("linkCartridge");
        auto *label = link->findChild<QQuickItem *>("linkStatus");
        QVERIFY(cart && label);
        QCOMPARE(label->property("text").toString(), "LOADING GAME LIBRARY");
        for (const QSize size : {QSize(640,480), QSize(1024,768), QSize(720,720), QSize(1280,720)}) {
            obj->setProperty("handheldUi", size.width()!=1280);
            obj->setProperty("accentColor", QColor(size.width()==1024 ? "#ff7000" : "#ff4a00"));
            window.resize(size); item->setSize(size); window.show(); QTest::qWait(95);
            QVERIFY(list->boundingRect().contains(link->mapRectToItem(list,link->boundingRect())));
            QCOMPARE(link->property("accentColor").value<QColor>(),obj->property("accentColor").value<QColor>());
            QCOMPARE(link->property("frame").toInt(),8);
            QVERIFY(label->property("contentWidth").toDouble() <= label->width()+1);
            const auto shot = window.grabWindow();
            QVERIFY(!shot.isNull());
            if (!out.isEmpty()) QVERIFY(shot.save(out + "link-" + QString::number(size.width()) + ".png"));
        }
        obj->setProperty("menuAnimationsActive",true);
        page->setProperty("loadingFrame",0);
        const auto start = cart->x();
        QTRY_VERIFY_WITH_TIMEOUT(cart->x() > start, 1000);
        QSignalSpy back(page,SIGNAL(goBack()));
        QKeyEvent escape(QEvent::KeyPress,Qt::Key_Escape,Qt::NoModifier);
        QCoreApplication::sendEvent(page,&escape);
        QCOMPARE(back.count(),1);
        const QVariantList systems{
            QVariantMap{{"id","sfc"},{"label","Super Famicom - MSU-1"},{"gameCount",12345}},
            QVariantMap{{"id","nes"},{"label","Nintendo Entertainment System"},{"gameCount",824}},
            QVariantMap{{"id","snes"},{"label","Super Nintendo"},{"gameCount",0}},
            QVariantMap{{"id","n64"},{"label","Nintendo 64"}},
            QVariantMap{{"id","gba"},{"label","Game Boy Advance"},{"gameCount",310}},
            QVariantMap{{"id","psx"},{"label","PlayStation"},{"gameCount",57}},
            QVariantMap{{"id","ports"},{"label","Ports"},{"gameCount",8}}};
        {
            emit backend.systemsLoaded(systems);
            QCOMPARE(page->property("mode").toString(),"systems");
            QVERIFY(!page->property("showingLibrary").toBool());
            for (const QSize size : {QSize(640,480), QSize(1024,768), QSize(1280,720)}) {
                obj->setProperty("handheldUi",size.width()!=1280);
                window.resize(size); item->setSize(size); window.show(); QTest::qWait(80);
                QCOMPARE(list->width(), size.width() - 2*list->x());
                auto *content = list->property("contentItem").value<QQuickItem *>();
                QVERIFY(content);
                QStringList counts;
                for (auto *row : content->childItems()) {
                    auto *detail = row->findChild<QQuickItem *>("rowDetail");
                    if (!detail) continue;
                    counts << detail->property("text").toString();
                    QVERIFY(detail->width() >= detail->implicitWidth()-1);
                    QVERIFY(detail->mapToItem(list,QPointF(0,0)).x() + detail->width() <= list->width());
                }
                QVERIFY(counts.contains(QLocale().toString(12345)));
                QVERIFY(counts.contains("0"));
                QVERIFY(counts.contains("--"));
                if (!out.isEmpty()) QVERIFY(window.grabWindow().save(out + "systems-" + QString::number(size.width()) + ".png"));
            }
        }
        obj->setProperty("handheldUi",true);
        window.resize(640,480); item->setSize({640,480});
        const auto press = [page](int code) {
            QKeyEvent event(QEvent::KeyPress,code,Qt::NoModifier);
            QCoreApplication::sendEvent(page,&event);
        };
        list->setProperty("currentIndex",5);
        press(Qt::Key_X);
        QCOMPARE(page->property("mode").toString(),"controls");
        press(Qt::Key_Down);
        QTest::qWait(50);
        if (!out.isEmpty()) QVERIFY(window.grabWindow().save(out + "psx-controls.png"));
        press(Qt::Key_Return);
        QCOMPARE(page->property("mode").toString(),"systems");
        QCOMPARE(list->property("currentIndex").toInt(),5);
        QCOMPARE(backend.movementOptions("psx",{}).value("selected").toString(),"dualshock");
        press(Qt::Key_X);
        press(Qt::Key_Up);
        press(Qt::Key_Escape);
        QCOMPARE(backend.movementOptions("psx",{}).value("selected").toString(),"dualshock");
        list->setProperty("currentIndex",6);
        press(Qt::Key_X);
        QCOMPARE(page->property("mode").toString(),"systems");
        list->setProperty("currentIndex",0);
        page->setProperty("selectedSystemTitle","Nintendo Entertainment System");
        page->setProperty("statusText","LOADING Nintendo Entertainment System");
        page->setProperty("mode","loading");
        QVERIFY(list->isVisible() && !list->property("interactive").toBool());
        link = page->findChild<QQuickItem *>("cartridgeLink");
        QVERIFY(link && link->isVisible());
        QTest::qWait(105);
        if (!out.isEmpty()) QVERIFY(window.grabWindow().save(out + "link-system.png"));
        QKeyEvent cancel(QEvent::KeyPress,Qt::Key_Escape,Qt::NoModifier);
        QCoreApplication::sendEvent(page,&cancel);
        QCOMPARE(page->property("mode").toString(),"systems");
        QCOMPARE(back.count(),1);
        QVERIFY(list->property("interactive").toBool());
        emit backend.systemsLoaded({QVariantMap{{"id","nes"},{"label","NES"},{"gameCount",2}}});
        emit backend.gamesLoaded({QVariantMap{{"id",QString(64,'a')},{"title","A Test Game"},{"system","nes"},
            {"systemName","NES"},{"year","1991"},{"genre","Adventure"},{"seconds",4620},{"recent",123},
            {"description","Explore a forest and find the missing key."}},QVariantMap{{"title","B Test Game"}}});
        QCOMPARE(page->property("mode").toString(),"games");
        press(Qt::Key_X);
        QCOMPARE(page->property("mode").toString(),"controls");
        press(Qt::Key_Down); press(Qt::Key_Down); press(Qt::Key_Return);
        QCOMPARE(page->property("mode").toString(),"games");
        QCOMPARE(backend.movementOptions("nes",QString(64,'a')).value("selected").toString(),"separate");
        QCOMPARE(backend.movementOptions("nes",{}).value("selected").toString(),"dpad");
        auto *games = page->findChild<QQuickItem *>("gameList");
        QVERIFY(games);
        const auto art = QUrl::fromLocalFile(TATER_TUBE_TEST_APP_ROOT "/assets/images/sections/games.png").toString();
        for (const QSize size : {QSize(640,480), QSize(1024,768), QSize(1280,800)}) {
            obj->setProperty("handheldUi",size.width()!=1280);
            window.resize(size);item->setSize(size);window.show();QTest::qWait(100);
            // Keep all rows available while waiting for a cover and when moving off it.
            QCOMPARE(games->height(),list->height());
            QCOMPARE(games->width(),list->width());
            auto frame = window.grabWindow(); QVERIFY(!frame.isNull());
            if (!out.isEmpty()) QVERIFY(frame.save(out + QString::number(size.width()) + ".png"));
            QVERIFY(page->setProperty("cover",art));
            QTRY_VERIFY_WITH_TIMEOUT(games->width() < list->width(),1500);
            QCOMPARE(games->height(),list->height());
            if (!out.isEmpty()) {
                QTest::qWait(60);
                QVERIFY(window.grabWindow().save(out + "cover-" + QString::number(size.width()) + ".png"));
            }
            games->setProperty("currentIndex",1);
            QCOMPARE(games->width(),list->width());
            QCOMPARE(games->height(),list->height());
            games->setProperty("currentIndex",0);
        }
        QVERIFY(QMetaObject::invokeMethod(page,"toggleFavorite"));
        QVERIFY(page->property("focusedGame").value<QJSValue>().property("favorite").toBool());
        emit backend.gamesLoaded({QVariantMap{{"id","cover-test"},{"title","Box art"},
                                              {"system","nes"},{"art","original"},{"pixelArt","pixel"}}});
        // Ignore obsolete artwork fields and late responses from older servers.
        emit backend.artworkReady("pixel","obsolete");
        QVERIFY(page->property("cover").toString().isEmpty());
        emit backend.artworkReady("original",art);
        QCOMPARE(page->property("cover").toString(),art);
        emit backend.artworkReady("pixel","obsolete");
        QCOMPARE(page->property("cover").toString(),art);

        QVariantList library;
        for (const auto title : {"Moon Circuit","Motor Club","Neon Rally '98","Night Patrol","Orbit Shift",
                                 "Outpost X","Pixel League","Pocket Racers","Pulse"}) {
            library << QVariantMap{{"id",title},{"title",title},{"system","psx"},{"systemName","PlayStation"}};
        }
        emit backend.gamesLoaded(library);
        page->setProperty("selectedSystemTitle", "PlayStation");
        games->setProperty("currentIndex", 2);
        page->setProperty("cover", art);
        emit backend.gamePreparing("Neon Rally '98");
        QVERIFY(page->property("showingTransfer").toBool());
        QVERIFY(!page->property("showingLibrary").toBool());
        QVERIFY(!games->property("interactive").toBool());
        emit backend.downloadProgress(120LL<<20, 200LL<<20, 16LL<<20);
        auto *transfer = page->findChild<QQuickItem *>("romDownload");
        QVERIFY(transfer);
        QCOMPARE(transfer->property("remaining").toString(), "0:05 LEFT");
        for (const QSize size : {QSize(640,480), QSize(1024,768), QSize(720,720), QSize(1280,720)}) {
            obj->setProperty("handheldUi",size.width()!=1280);
            obj->setProperty("accentColor",QColor(size.width()==1024 ? "#ff7000" : "#ff4a00"));
            window.resize(size);
            item->setSize(size);
            QTest::qWait(80);
            const auto bounds = transfer->mapRectToItem(list, transfer->boundingRect());
            QVERIFY(list->boundingRect().contains(bounds));
            if (!out.isEmpty())
                QVERIFY(window.grabWindow().save(out + "dial-" + QString::number(size.width()) + ".png"));
        }
        emit backend.portSetupProgress("PREPARING PORT DATA", 1, 4);
        QCOMPARE(transfer->property("phase").toString(), "PREPARING PORT DATA");
        QVERIFY(transfer->property("remaining").toString().isEmpty());
        emit backend.gameFinished();
        QVERIFY(!page->property("showingTransfer").toBool());
        QVERIFY(games->property("interactive").toBool());
        QCOMPARE(games->property("currentIndex").toInt(), 2);
    }

void GameServerTest::pairedPlayers() {
        if (qEnvironmentVariableIsEmpty("TATER_GAME_FIXTURE")) QSKIP("Run from TestGamePlayerLibrary with TATER_GAME_TEST_CLIENT");
        QTemporaryDir a,b;
        config(a.path(),"one");config(b.path(),"two");
        GameServer one(a.path()), two(b.path());
        const auto catalog = one.catalog();
        QVERIFY2(!catalog.contains("error"),qPrintable(catalog.value("error").toString()));
        QCOMPARE(catalog.value("games").toList().size(),1);
        const auto cached = one.catalog();
        QCOMPARE(cached.value("games").toList().size(),1);
        QVERIFY(!cached.value("offline").toBool());
        QVERIFY(one.catalog(false).value("offline").toBool());
        auto game = catalog.value("games").toList().first().toMap();
        const auto id = game.value("id").toString();
        const auto bios = catalog.value("bios").toMap().value("shared").toList();
        const auto core = a.filePath("core");
        save(core,"fixture");
        auto launch = [&](GameServer &server) { return server.prepare(game,bios,core,{}, {}, {}); };
        auto s = launch(one);
        QVERIFY2(!s.contains("error"), qPrintable(s.value("error").toString()));
        QCOMPARE(read(s.value("path").toString()),"example game");
        QCOMPARE(read(s.value("biosRoot").toString()+"/test.bin"),"example bios");
        const auto stamp = QFileInfo(s.value("path").toString()).lastModified();
        QCOMPARE(QFileInfo(launch(one).value("path").toString()).lastModified(), stamp);
        const auto first = s.value("saves").toString()+"/Fixture.srm";
        save(first,"one");
        save(s.value("states").toString()+"/Fixture.state1","state");
        save(s.value("saves").toString()+"/untouched.cfg","private");
        QCOMPARE(one.sync(s,true),QString());
        auto t = launch(two);
        const auto second = t.value("saves").toString()+"/Fixture.srm";
        QCOMPARE(read(second),"one");
        QCOMPARE(read(t.value("states").toString()+"/Fixture.state1"),"state");
        QVERIFY(!QFile::exists(t.value("saves").toString()+"/untouched.cfg"));
        save(first,"updated");save(second,"other");
        QCOMPARE(one.sync(s,true),QString());
        QVERIFY(two.sync(t,true).contains("CONFLICT"));
        QCOMPARE(read(second),"other");
        save(core,"different");
        QVERIFY(!QFile::exists(launch(two).value("states").toString()+"/Fixture.state1"));
        save(a.filePath("controller-map.json"),R"({"bindings":{}})");
        QVERIFY(one.profile(false).contains("BACKED UP"));
        QVERIFY(two.profile(true).contains("NO BACKUP"));
        QVERIFY(one.profile(true).contains("RESTORED"));

        // Launch both routes through the real backend. Executables just record
        // their input, so no emulator, ROM or external server is needed.
        QTemporaryDir runtime;
        const auto bin = runtime.filePath("vendor/retroarch/bin");
        const auto log = runtime.filePath("launch.log");
        const auto probe = ("#!/bin/sh\nprintf '%s\\n' \"$@\" >> '" + log + "'\n").toUtf8();
        save(bin + "/retroarch",probe);
        const auto original = a.filePath("ports/fixture/user/save.dat");
        save(original, "local-only");
        save(runtime.filePath("vendor/ports/fixture-engine"), probe +
            "printf server-save > \"$TATER_TUBE_PORT_USER_ROOT/save.dat\"\n");
        for (auto path : {bin + "/retroarch", runtime.filePath("vendor/ports/fixture-engine")})
            QVERIFY(QFile::setPermissions(path,QFile::ReadOwner|QFile::WriteOwner|QFile::ExeOwner));
        save(runtime.filePath("vendor/retroarch/cores/nestopia_libretro.so"),"fixture");
        auto manifest = QJsonDocument::fromJson(R"JSON({
          "schemaVersion":1,"id":"fixture","title":"Native fixture","romFolders":["NES"],
          "romNameHints":["fixture"],"romValidation":"name","romExtensions":["nes"],
          "romRequirements":[{"label":"fixture","fileName":"fixture.nes"}],
          "launchArguments":["{romPath}"]
        })JSON").object();
        manifest["executables"] = QJsonObject{{GamePortCatalog::currentPlatformKey(),QJsonArray{"fixture-engine"}}};
        save(runtime.filePath("modules/retro/ports/fixture.json"),QJsonDocument(manifest).toJson());
        const auto env = qgetenv("PATH");
        qputenv("PATH",bin.toUtf8()+":"+env);
        auto resetPath = qScopeGuard([env]{qputenv("PATH",env);});
        RetroBackend backend(runtime.path(),a.path());
        QSignalSpy systems(&backend,&RetroBackend::systemsLoaded);
        QSignalSpy failed(&backend,&RetroBackend::errorOccurred);
        QSignalSpy finished(&backend,&RetroBackend::gameFinished);
        QSignalSpy loaded(&backend,&RetroBackend::gamesLoaded);
        const QVariantMap unsupported{{"id", "not-on-this-device"}};
        const QVariantMap supported{{"id", id}, {"reason", "More adventures like River Walk."}};
        backend.setCoreGamePicks(QVariantList{unsupported, supported, supported});
        backend.load_systems();
        QTRY_VERIFY(!systems.isEmpty() || !failed.isEmpty());
        QVERIFY(failed.isEmpty());
        QCOMPARE(backend.gamePicks().size(), 1);
        QCOMPARE(backend.gamePicks().first().toMap().value("reason").toString(), "More adventures like River Walk.");
        backend.setCoreGamePicks(QVariantList{unsupported});
        QVERIFY(backend.gamePicks().isEmpty());
        backend.setCoreGamePicks(QVariantList{supported});
        QCOMPARE(backend.gamePicks().size(), 1);
        QVERIFY(one.enqueue(id,"seconds",123));
        QVERIFY(one.enqueue(id,"favorite",true));
        one.activity();
        const auto activity = two.activity().value(id).toMap();
        QCOMPARE(activity.value("seconds").toInt(),123);
        QVERIFY(activity.value("favorite").toBool());
        systems.clear();
        backend.load_systems();
        QTRY_VERIFY(!systems.isEmpty() || !failed.isEmpty());
        QVERIFY(backend.gamePicks().isEmpty());
        for (const auto &system : {"nes","ports"}) {
            backend.load_games(system);
            const auto games = loaded.last().first().toList();
            QCOMPARE(games.size(),1);
            backend.launch_game(system,games.first().toMap().value("path").toString());
            QTRY_VERIFY_WITH_TIMEOUT(!finished.isEmpty() || !failed.isEmpty(),8000);
            if (!failed.isEmpty()) QFAIL(qPrintable(failed.first().first().toString()));
            finished.clear();
        }
        QVERIFY(read(log).contains("Fixture.nes"));
        QVERIFY(read(log).contains("fixture.nes"));
        const auto cfg = read(a.filePath("retroarch/retroarch-240mp.cfg"));
        QVERIFY(cfg.contains(s.value("saves").toString().toUtf8()));
        QVERIFY(cfg.contains(s.value("biosRoot").toString().toUtf8()));
        QThreadPool::globalInstance()->waitForDone(5000);


        QCOMPARE(read(original), "local-only");
        QVERIFY(!QFileInfo::exists(a.filePath("ports/fixture/user/fixture.nes")));
        const auto otherPort = two.prepare(game, {}, {}, "fixture", {}, {});
        QVERIFY2(!otherPort.contains("error"),qPrintable(otherPort.value("error").toString()));
        QCOMPARE(read(otherPort.value("portRoot").toString() + "/save.dat"), "server-save");
        auto portActivity = two.activity().value(id + ":fixture").toMap();
        QVERIFY(portActivity.value("recent").toLongLong() > 0);
        config(b.path(),"revoked");
        QVERIFY(GameServer(b.path()).catalog().contains("error"));
    }
QTEST_MAIN(GameServerTest)
#include "GameServerTest.moc"
