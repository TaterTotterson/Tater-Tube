#include "AppCore.h"
#include "audio/MenuCue.h"
#include "audio/MenuSoundPlayer.h"
#include "modules/retro/RetroBackend.h"
#include "modules/usenet/UsenetBackend.h"
#include "modules/youtube_playlist/YouTubePlaylistBackend.h"
#include <QFontDatabase>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTcpServer>
#include <QTcpSocket>
#include <QtTest>

class FeatureSettingsTest : public QObject {
    Q_OBJECT
    void exerciseScreens(bool layouts);
private slots:
    void rapidMenuCues();
    void downloadCue();
    void picks();
    void layouts_data();
    void layouts();
    void features_data();
    void features();
};

void FeatureSettingsTest::rapidMenuCues()
{
    // Consecutive taps can interrupt a sound with either speaker far from zero.
    const qint16 previous[] = {0, 0, 12000, -12000};
    const qint16 incoming[] = {-12000, 12000};
    QByteArray playing(reinterpret_cast<const char *>(previous), sizeof(previous));
    const QByteArray next = QByteArray(reinterpret_cast<const char *>(incoming),
                                       sizeof(incoming)).repeated(110);
    playing.append(playing.mid(4).repeated(109));
    const auto mixed = MenuCue::transition(playing, 4, next, 48000);
    const auto *samples = reinterpret_cast<const qint16 *>(mixed.constData());
    for (int frame = 0; frame <= 96; ++frame) {
        QCOMPARE(samples[2 * frame], 12000 - 250 * frame);
        QCOMPARE(samples[2 * frame + 1], -12000 + 250 * frame);
    }
    QCOMPARE(mixed.mid(96 * 4), next.mid(96 * 4));
    QCOMPARE(MenuCue::transition(playing, playing.size(), next, 48000), next);
    QCOMPARE(MenuCue::transition(playing, 0, next, 48000), next);
    QCOMPARE(MenuCue::transition(playing, playing.size() - 4, next, 48000).mid(4), next.mid(4));
    QCOMPARE(next.left(4), QByteArray(reinterpret_cast<const char *>(incoming), 4));
}

void FeatureSettingsTest::downloadCue()
{
    QTemporaryDir data;
    const QString base = QStringLiteral(TATER_TUBE_TEST_APP_ROOT);
    const auto previous = qgetenv("SDL_AUDIODRIVER");
    const auto restore = qScopeGuard([previous] {
        if (previous.isNull()) qunsetenv("SDL_AUDIODRIVER");
        else qputenv("SDL_AUDIODRIVER", previous);
    });
    qputenv("SDL_AUDIODRIVER","dummy");
    AppCore core(base, data.path());
    MenuSoundPlayer player(base, &core);
    QCOMPARE(core.menuSoundPack(), "Sunset Arcade");
    QVERIFY(core.save_setting("", "menu_sound_pack", "rental-night"));
    QCOMPARE(core.menuSoundPack(), "Rental Night");
    QVERIFY(core.save_setting("", "menu_sound_pack", "../unknown"));
    QCOMPARE(core.menuSoundPack(), "Sunset Arcade");
    QVERIFY(!QFile::exists(base + "/assets/audio/startup/sunset-arcade/boot.wav"));
    for (const auto &pack : core.menuSoundPacks()) {
        QVERIFY(core.save_setting("", "menu_sound_pack", pack));
        QCOMPARE(core.menuSoundPack(), pack);
        const auto dir = base + "/assets/audio/menu/" + pack.toLower().replace(' ', '-');
        for (const auto *name : {"move", "page", "back", "select"}) {
            QFile cue(dir + "/" + name + ".wav");
            QVERIFY2(cue.open(QIODevice::ReadOnly), qPrintable(cue.fileName()));
            QVERIFY(cue.size() > 44 && cue.read(4) == "RIFF");
        }
    }
    QVERIFY(core.save_setting("", "menu_sounds_enabled", false));
    QVERIFY(!player.playDownloadCue());
    QVERIFY(core.save_setting("", "menu_sounds_enabled", true));
    player.setContextActive("qml:retro-game", true);
    player.setContextActive("retroarch", true);
    QVERIFY(!player.playDownloadCue());
    QVERIFY(core.save_setting("", "rom_dialup_sound", true));
    player.setNarrationMuted(true);
    QVERIFY(!player.playDownloadCue());
    player.setNarrationMuted(false);
    QVERIFY(player.playDownloadCue());
    QVERIFY(!player.playDownloadCue());
    player.setSystemSuspended(true);
    QVERIFY(!player.playDownloadCue());
    player.setSystemSuspended(false);
    QVERIFY(player.playDownloadCue());
    // A wake token alone must discard a pre-sleep device too.
    player.setSystemSuspended(false);
    QVERIFY(player.playDownloadCue());
    player.setPlaybackActive(true);
    player.setSystemSuspended(true);
    player.setSystemSuspended(false);
    QVERIFY(!player.playDownloadCue());
    player.setPlaybackActive(false);
    QVERIFY(player.playDownloadCue());
    player.setContextActive("retroarch", false);
    QVERIFY(!player.playDownloadCue());
    player.setContextActive("retroarch", true);
    QVERIFY(player.playDownloadCue());
    QVERIFY(core.save_setting("", "menu_sounds_enabled", false));
    QVERIFY(!player.playDownloadCue());
}

void FeatureSettingsTest::features_data()
{
    QTest::addColumn<QSize>("size");
    QTest::addColumn<bool>("handheld");
    QTest::addColumn<bool>("wide");
    QTest::newRow("small") << QSize(640, 480) << true << false;
    QTest::newRow("brick") << QSize(1024, 768) << true << false;
    QTest::newRow("wide") << QSize(1280, 800) << false << true;
}

void FeatureSettingsTest::layouts_data()
{
    features_data();
    QTest::newRow("composite") << QSize(720, 480) << false << false;
    QTest::newRow("smart-pro") << QSize(1280, 720) << true << true;
    QTest::newRow("tv") << QSize(1920, 1080) << false << true;
}

void FeatureSettingsTest::layouts() { exerciseScreens(true); }
void FeatureSettingsTest::features() { exerciseScreens(false); }

void FeatureSettingsTest::exerciseScreens(bool layouts)
{
    QFETCH(QSize, size);
    QFETCH(bool, handheld);
    QFETCH(bool, wide);
    QTemporaryDir data;
    const QString base = QStringLiteral(TATER_TUBE_TEST_APP_ROOT);
    const QString games = "com.240mp.retro", tube = "com.240mp.usenet", youtube = "com.240mp.youtube_playlist";
    AppCore core(base, data.path());
    UsenetBackend pairing(base, data.path());
    YouTubePlaylistBackend playlists(base, data.path());
    RetroBackend retro(base, data.path());
    QQmlEngine engine;
    auto *ctx = engine.rootContext();
    core.registerModule(tube, "usenetBackend", &pairing, ctx);
    core.registerModule(youtube, "youtubePlaylistBackend", &playlists, ctx);
    core.registerModule(games, "retroBackend", &retro, ctx);
    ctx->setContextProperty("appCore", &core);
    ctx->setContextProperty("testHandheld", handheld);
    ctx->setContextProperty("qtQuickEffectsAvailable", false);
    ctx->setContextProperty("menuSoundPlayer", QVariant::fromValue<QObject *>(nullptr));
    const int fontId = QFontDatabase::addApplicationFont(base + "/assets/fonts/VCR_OSD_MONO_1.001.ttf");
    ctx->setContextProperty("testFont", QFontDatabase::applicationFontFamilies(fontId).value(0));
    engine.addImportPath(base + "/views");
    QQmlComponent ui(&engine);
    ui.setData(R"QML(import QtQuick
import Components
Item {
    id: root
    property real sw: width
    property real sh: height
    property bool handheldUi: testHandheld
    property bool staticBackgroundEnabled: false
    property string currentTheme: "Off Air"
    property string appVersion: "Test"
    property bool themeLightingAvailable: false
    property bool themeLightingEnabled: true
    property int themeLightingBrightness: 30
    property bool musicPulseEnabled: true
    property bool menuAnimationsActive: true
    property int pulses: 0
    property int restores: 0
    function clampInt(value, lo, hi, fallback) { return value === undefined ? fallback : Math.max(lo,Math.min(hi,value)) }
    property string vcrClockText: "8:44 PM"
    function isBackKey(key) { return key === Qt.Key_Escape }
    property QtObject deviceSettingsBackend: QtObject {
        property int batteryPercent: 85
        property bool charging: false
        function setMusicLevel(level) { if (level === 0.7) root.pulses++ }
        function stopMusicPulse() { root.restores++ }
    }
    property QtObject systemToolsBackend: QtObject {
        property var wifi: ({available:root.handheldUi,connected:true,strength:85})
    }
    property var platformCapabilities: ({})
    property string globalFont: testFont
    property color surfaceColor: "#111111"
    property color accentColor: "#ff4a00"
    property color primaryColor: "white"
    property color secondaryColor: "#dddddd"
    property color tertiaryColor: "#bbbbbb"
    property var hints: ({"back":"B","select":"A","change":"L/R"})
    property real headerTop: sh*(handheldUi ? 0.05 : 0.125)
    property real headerLeft: sw*(handheldUi ? 0.05 : 0.125)
    property real contentTop: sh*(handheldUi ? 0.175 : 0.25)
    property real contentLeft: sw*(handheldUi ? 0.0375 : 0.115625)
    property real contentWidth: sw*(handheldUi ? 0.925 : 0.76875)
    property real contentHeight: sh*(handheldUi ? 0.72 : 0.525)
    property real menuRowHeight: sh*(handheldUi ? 0.0791667 : 0.0583333)
    property real footerBottom: sh*(handheldUi ? 0.0333333 : 0.1041667)
    property alias screen: loader.item
    property alias keys: keyboard
    property alias player: mpvController
    function uiFont(f) { return Math.round(sh*f*(handheldUi ? 1.25 : 1)) }
    function openTaterKeyboard(target, label, password, accept, cancel) {
        keyboard.open(target, label, password, accept, cancel)
    }
    QtObject { id: moduleRoot; property string moduleName: "The Tube" }
    QtObject {
        id: moonlightBackend
        property bool running: false
        function cancel_pairing() {}
        function get_setup_status() {return {moonlightAvailable:false}}
        signal appsLoaded(var items)
        signal pairCodeReady(string code)
        signal pairFinished(bool ok, string message)
        signal pairStatusChanged(string message)
        signal streamStarted(string title)
        signal streamFinished()
        signal errorOccurred(string message)
    }
    QtObject { id: hdhomerunDiscovery; function discover() {} signal devicesFound(var devices) }
    QtObject {
        id: mpvController
        property string lastUrl: ""
        property string lastHeaders: ""
        property bool allowedDirect: false
        property int plays: 0
        function setViewingContext(ctx) {}
        function loadAndPlay(url,start,a,b,c,d,e,f,headers,mute,osc,shuffle,title,audio,allow,fmt) {
            lastUrl = url
            lastHeaders = headers
            allowedDirect = allow
            plays++
        }
        property bool running: false
        property real position: 0
        property real audioLevel: 0
        property real volume: 65
        property bool muted: false
        property real duration: 180000
        function loadAudioAndPlay(url,start,headers,title) { lastUrl=url; plays++; running=true }
        function togglePause() { pausedChanged(true) }
        function seekTo(ms) { position=ms }
        function stop() {}
        signal playbackFinished(int finalPositionMs, int finalDurationMs)
        signal playbackFinishedNaturally(int finalPositionMs, int finalDurationMs)
        signal playbackFailed()
        signal pausedChanged(bool value)
        signal scriptMessageReceived(string message, string arg)
    }
    function showPage(id) {
        loader.source = ""
        if (id === "first" || id === "server")
            loader.setSource("views/ModuleSettings.qml",{navParams:{serverSettings:true,firstSetup:id==="first"}})
        else if (id.endsWith(".qml")) loader.setSource(id)
        else if (id === "") loader.setSource("views/Settings.qml", {navListState:{sectionKey:"features"}})
        else loader.setSource("views/ModuleSettings.qml", {navParams:{moduleId:id}})
    }
    Loader { id: loader; anchors.fill: parent; focus: true; onLoaded: item.forceActiveFocus() }
    TaterKeyboard { id: keyboard; anchors.fill: parent; fontFamily: root.globalFont; handheldLayout: root.handheldUi }
})QML", QUrl::fromLocalFile(base + "/feature-test.qml"));
    QVERIFY2(ui.isReady(), qPrintable(ui.errorString()));
    QQuickWindow window;
    window.resize(size);
    window.setColor(QColor("#111111"));
    QScopedPointer<QObject> wrapper(ui.create());
    QVERIFY(wrapper);
    auto *root = qobject_cast<QQuickItem *>(wrapper.data());
    root->setParentItem(window.contentItem());
    root->setSize(size);
    window.show();
    QObject *page = nullptr;
    auto show = [&](const QString &id) {
        QVERIFY(QMetaObject::invokeMethod(root, "showPage", Q_ARG(QVariant, id)));
        QCoreApplication::processEvents();
        page = root->property("screen").value<QObject *>();
        QVERIFY(page);
    };
    auto shot = [&](const QString &label) {
        auto dir = qEnvironmentVariable("TATER_FEATURE_SHOTS");
        if (dir.isEmpty()) return;
        QTest::qWait(layouts ? 230 : 45);
        const auto resolution = QString::number(size.width()) + "x" + QString::number(size.height());
        QVERIFY(window.grabWindow().save(dir + "/" + label + "-" + resolution + ".png"));
    };
    auto key = [&](Qt::Key k) {
        QTest::keyClick(&window, k);
        QCoreApplication::processEvents();
    };
    auto prop = [&](const char *k) { return page->property(k).toString(); };
    if (layouts) {
        show("views/Components/StartupScreen.qml");
        QVERIFY(QMetaObject::invokeMethod(page, "present"));
        auto *bootArt = page->findChild<QQuickItem *>("startupArt");
        QVERIFY(bootArt);
        QTRY_COMPARE(bootArt->property("status").toInt(), 1);
        QVERIFY(bootArt->property("source").toUrl().path().endsWith("/startup/sunset-arcade-tv.png"));
        QVERIFY(bootArt->property("paintedWidth").toReal() >= size.width() - 1);
        QVERIFY(bootArt->property("paintedHeight").toReal() >= size.height() - 1);
        shot("startup-tv");
        key(Qt::Key_Return);
        // Neither legacy preference should hide or replace the pixel artwork.
        QVERIFY(core.save_setting("", "home_artwork", "Mascots"));
        QVERIFY(core.save_setting("", "show_module_mascots", false));
        show("views/Settings.qml");
        QVERIFY(page);
        QVERIFY(QMetaObject::invokeMethod(page, "buildSectionModel", Q_ARG(QVariant, "appearance"), Q_ARG(QVariant, 0)));
        const auto appearance = page->property("settingsItems").value<QJSValue>().toVariant().toList();
        QStringList options;
        for (const auto &row : appearance)
            options.append(row.toMap().value("key").toString());
        QVERIFY(options.contains("color_scheme") && options.contains("off_air_highlight_color"));
        QVERIFY(!options.contains("home_artwork") && !options.contains("show_module_mascots"));
        QVERIFY(!options.contains("music_pulse_enabled"));
        if (root->property("handheldUi").toBool()) {
            root->setProperty("themeLightingAvailable", true);
            QVERIFY(QMetaObject::invokeMethod(page, "buildSectionModel", Q_ARG(QVariant, "appearance"), Q_ARG(QVariant, 0)));
            auto rowFor = [&](const QString &name) {
                const auto items = page->property("settingsItems").value<QJSValue>().toVariant().toList();
                for (int i = 0; i < items.size(); ++i)
                    if (items[i].toMap()["key"] == name) return i;
                return -1;
            };
            const auto toggle = [&](const QString &name, bool enabled) {
                const int i = rowFor(name);
                QVERIFY(i >= 0);
                const auto item = page->property("settingsItems").value<QJSValue>().toVariant().toList()[i];
                QVERIFY(QMetaObject::invokeMethod(page, "setToggleValue", Q_ARG(QVariant, i),
                                                 Q_ARG(QVariant, item), Q_ARG(QVariant, enabled)));
            };
            toggle("music_pulse_enabled", false);
            toggle("theme_lighting_enabled", false);
            QCOMPARE(rowFor("music_pulse_enabled"), -1);
            toggle("theme_lighting_enabled", true);
            const int pulse = rowFor("music_pulse_enabled");
            QVERIFY(pulse >= 0);
            QCOMPARE(page->property("settingsItems").value<QJSValue>().toVariant().toList()[pulse].toMap()["value"], "OFF");
            toggle("music_pulse_enabled", true);
        }
        shot("appearance");
        QVERIFY(QMetaObject::invokeMethod(page, "buildSectionModel", Q_ARG(QVariant, "menu_sounds"), Q_ARG(QVariant, 0)));
        auto soundRows = [&] { return page->property("settingsItems").value<QJSValue>().toVariant().toList(); };
        QCOMPARE(soundRows().last().toMap()["key"].toString(), "rom_dialup_sound");
        QCOMPARE(soundRows().last().toMap()["value"].toString(), "OFF");
        key(Qt::Key_Down);
        const QStringList packs = {"Sunset Arcade", "Channel 03", "Star Cadet",
                                   "Soft Touch", "Rental Night", "Haunted Tape"};
        QCOMPARE(core.menuSoundPacks(), packs);
        shot("menu-sounds");
        auto selectedSoundPack = [&] {
            for (const auto &item : soundRows()) {
                const auto row = item.toMap();
                if (row["key"] == "menu_sound_pack")
                    return row["value"].toString();
            }
            return QString();
        };
        for (const auto &name : packs) {
            QCOMPARE(selectedSoundPack(), name);
            QCOMPARE(core.menuSoundPack(), name);
            key(Qt::Key_Right);
        }
        QCOMPARE(core.menuSoundPack(), "Sunset Arcade");
        key(Qt::Key_Down);
        key(Qt::Key_Return);
        QVERIFY(core.get_setting("", "rom_dialup_sound").toBool());
        shot("dial-up-setting");
        show("views/ModuleList.qml");
        QVERIFY(page);
        QVariantList modules;
        const QStringList ids = {"picks","usenet","ota","youtube_playlist","audio_tapes","retro","moonlight"};
        const QStringList names = {"Tater's Picks","The Tube","Over the Air","Public Access","Tape Deck","Game Center","PC Link"};
        for (int i=0; i<ids.size(); ++i)
            modules << QVariantMap{{"id", i==0 ? "com.tater.picks" : "com.240mp."+ids[i]},
                                   {"name",names[i]},{"entry_point","modules/"+ids[i]+"/views/Root.qml"}};
        emit core.modulesLoaded(modules);
        auto *home = page->findChild<QQuickItem *>("homeSections");
        QVERIFY(home);
        QCOMPARE(home->property("count").toInt(), int(ids.size()));
        QTRY_VERIFY(home->property("currentItem").value<QQuickItem *>());
        auto *homeRow = home->property("currentItem").value<QQuickItem *>();
        QCOMPARE(homeRow->height() * (wide ? 7 : 9), home->height());
        if (!handheld)
            QCOMPARE(home->x(), size.width() * (wide ? .032 : .115625 * .78));
        auto *art = page->findChild<QQuickItem *>("sectionIllustration");
        auto *pad = page->findChild<QQuickItem *>("picksController");
        QVERIFY(art && pad);
        const QStringList sprites = {"tube","tube","air","public","tape","games","pc"};
        const auto splitWidth = home->width();
        QVERIFY(splitWidth > 0 && splitWidth < size.width()*0.6);
        for (int i=0; i<sprites.size(); ++i) {
            home->setProperty("currentIndex",i);
            const auto expected = QUrl::fromLocalFile(base + "/assets/images/sections/" + sprites[i] + ".png");
            QCOMPARE(qmlContext(art)->resolvedUrl(art->property("source").toUrl()),expected);
            QTRY_COMPARE_WITH_TIMEOUT(art->property("status").toInt(),1,1000);
            if (i == 0) {
                QTRY_COMPARE_WITH_TIMEOUT(pad->property("status").toInt(),1,1000);
                shot("picks-home");
            } else {
                QVERIFY(pad->property("source").toUrl().isEmpty());
            }
        }
        home->setProperty("currentIndex",0);
        key(Qt::Key_Down);
        QCOMPARE(home->property("currentIndex").toInt(), 1);
        const auto tubeArt = art->property("source").toUrl();
        QSignalSpy opened(page,SIGNAL(navigateTo(QString,QVariant,QVariant)));
        key(Qt::Key_Y);
        QCOMPARE(opened.count(),0);
        QCOMPARE(art->property("source").toUrl(),tubeArt);
        QCOMPARE(home->width(),splitWidth);
        shot("home");
        key(Qt::Key_X);
        QCOMPARE(opened.count(),1);
        QCOMPARE(opened.takeFirst().first().toString(),"views/ModuleSettings.qml");
        for (int i=2; i<ids.size(); ++i) {
            home->setProperty("currentIndex",i);
            key(Qt::Key_Return);
            QCOMPARE(opened.size(),1);
            const bool shared = ids[i] == "audio_tapes" || ids[i] == "retro" || ids[i] == "youtube_playlist";
            QCOMPARE(opened.takeFirst().first().toString(), shared ? QString("views/ModuleSettings.qml")
                                                                   : modules[i].toMap().value("entry_point").toString());
        }
        home->setProperty("currentIndex",1);
        core.save_setting(tube,"tater_server_url","http://127.0.0.1:1");
        core.save_setting(tube,"tater_server_token","paired");
        QVERIFY(!core.needs_server_setup());
        key(Qt::Key_X);
        QCOMPARE(opened.count(),1);
        QCOMPARE(opened.first().first().toString(),"modules/usenet/views/Root.qml");
        core.save_setting(tube,"tater_server_token","");
        show("modules/usenet/views/Browse.qml");
        QVERIFY(page);
        auto *categories = page->findChild<QQuickItem *>("tubeCategories");
        auto *items = page->findChild<QQuickItem *>("tubeItems");
        QVERIFY(categories && items);
        emit pairing.categoriesLoaded({QVariantMap{{"title","Local library"},{"type","localRoot"}},
                                       QVariantMap{{"title","Movies"},{"count",5}},
                                       QVariantMap{{"title","TV Shows"},{"count",3}},
                                       QVariantMap{{"title","Tube TV"}}});
        QVERIFY(categories->isVisible());
        QCOMPARE(categories->width(), size.width()-2*categories->x());
        shot("tube-categories");

        const QUrl cover = QUrl::fromLocalFile(base + "/assets/images/sections/vod.png");
        const QUrl missing = QUrl::fromLocalFile(base + "/no-such-poster.png");
        emit pairing.itemsLoaded("Recently added", {
            QVariantMap{{"title","The Long Way Home"},{"durationDisplay","44 min"}},
            QVariantMap{{"title","Night Shift"},{"poster",cover}},
            QVariantMap{{"title","Pacific Avenue"},{"poster",missing}}});
        QVERIFY(items->isVisible());
        const qreal full = size.width()-2*items->x();
        QCOMPARE(items->width(), full);
        shot("tube-text");
        key(Qt::Key_Down);
        QTRY_VERIFY_WITH_TIMEOUT(items->width() < full, 1500);
        shot("tube-art");
        key(Qt::Key_Down);
        QTest::qWait(300); // Let the delayed image request fail.
        QCOMPARE(items->width(), full);
        key(Qt::Key_Up);
        QTRY_VERIFY_WITH_TIMEOUT(items->width() < full, 1500);
        key(Qt::Key_Up);
        QCOMPARE(items->width(), full);

        page->setProperty("showShortcut",true);
        const QVariantList children{QVariantMap{{"type","local"},{"id","local:tv"},{"title","TV Shows"}}};
        emit pairing.categoriesLoaded({QVariantMap{{"type","localRoot"},{"title","Local"},{"children",children}}});
        QCOMPARE(prop("currentCategoryTitle"), "TV Shows");
        QVariantList series,films,episodes;
        const QStringList titles = {"Night Shift","Pacific Avenue","Moon Patrol","The Long Way Home","Racing the Sun","Satellite City"};
        for (auto title : titles) {
            series << QVariantMap{{"title",title},{"type","localFolder"},{"mediaType","show"}};
            films << QVariantMap{{"title",title},{"type","localFile"},{"mediaType","movie"},{"year",1987},
                                 {"durationDisplay","1h 45m"},{"viewOffset",1500000},{"durationSeconds",6300}};
            episodes << QVariantMap{{"title",title},{"type","localFile"},{"streamUrl","test"},
                                    {"durationDisplay","24 min"},{"viewOffset",episodes.size()==1 ? 870000 : 0},{"durationSeconds",1440}};
        }
        emit pairing.itemsLoaded("TV Shows",series);
        QVERIFY(page->property("browsingSeries").toBool());
        key(Qt::Key_Down);
        QCOMPARE(page->property("currentItemIndex").toInt(),1);
        shot("series");
        emit pairing.itemsLoaded("Movies",films);
        QVERIFY(items->isVisible());
        QCOMPARE(items->width(), full);
        key(Qt::Key_Down);
        key(Qt::Key_Return);
        QVERIFY(page->property("movieDetails").toBool());
        key(Qt::Key_Escape);
        QCOMPARE(page->property("currentItemIndex").toInt(),1);
        auto firstFilm = films.first().toMap();
        // Cached catalogs from older servers may still include a pixel poster.
        const QUrl pixelCover = QUrl::fromLocalFile(base + "/assets/images/sections/games.png");
        firstFilm.insert("pixelPoster",pixelCover);
        films[0] = firstFilm;
        emit pairing.itemsLoaded("Movies",films);
        QVERIFY(!page->property("useMovieShelf").toBool());
        firstFilm.insert("poster",cover);
        films[0] = firstFilm;
        emit pairing.itemsLoaded("Movies",films);
        QVERIFY(page->property("browsingMovies").toBool());
        key(Qt::Key_Right);
        QCOMPARE(page->property("currentItemIndex").toInt(),1);
        shot("movies");
        auto *shelf = page->findChild<QQuickItem *>("movieShelf");
        QVERIFY(shelf);
        const int columns = wide ? 5 : 4;
        QTRY_VERIFY(shelf->property("currentItem").value<QQuickItem *>());
        const auto sleeveWidth = shelf->property("currentItem").value<QQuickItem *>()->width();
        const auto spacing = shelf->property("spacing").toReal();
        QCOMPARE(sleeveWidth * columns + spacing * (columns - 1), shelf->width());
        auto *firstPoster = shelf->property("contentItem").value<QQuickItem *>();
        QVERIFY(firstPoster);
        auto coverVisible = [&](const QUrl &expected) {
            for (auto *row : firstPoster->childItems()) {
                auto *poster = row->findChild<QQuickItem *>("moviePoster");
                if (poster && poster->property("source").toUrl() == expected && poster->property("status").toInt()==1)
                    return true;
            }
            return false;
        };
        QTRY_VERIFY_WITH_TIMEOUT(coverVisible(cover),1500);
        QVERIFY(!coverVisible(pixelCover));
        firstFilm.remove("pixelPoster");
        films[0] = firstFilm;
        emit pairing.itemsLoaded("Movies",films);
        QTRY_VERIFY_WITH_TIMEOUT(coverVisible(cover),1500);
        if (page->property("currentItemIndex").toInt()==0) key(Qt::Key_Right);
        key(Qt::Key_PageDown);
        QCOMPARE(page->property("currentItemIndex").toInt(),5);
        // The six-film fixture clamps page-down from index 1 to the same last
        // film for either layout. Page-up must move exactly one visible shelf.
        key(Qt::Key_PageUp);
        QCOMPARE(page->property("currentItemIndex").toInt(), 5 - columns);
        key(Qt::Key_PageDown);
        QCOMPARE(page->property("currentItemIndex").toInt(), 5);
        QSignalSpy play(page,SIGNAL(navigateTo(QString,QVariant,QVariant)));
        key(Qt::Key_Return);
        QVERIFY(page->property("movieDetails").toBool());
        shot("movie");
        key(Qt::Key_X);
        QCOMPARE(play.count(),1);
        auto restart = play.takeFirst().at(1).value<QJSValue>();
        QCOMPARE(restart.property("item").property("viewOffset").toInt(),0);
        key(Qt::Key_Escape);
        QVERIFY(!page->property("movieDetails").toBool());
        key(Qt::Key_X);
        QCOMPARE(play.count(),1);
        QCOMPARE(play.first().first().toString(),"LocalPlayer.qml");
        const auto resumed = play.first().at(1).value<QJSValue>();
        QCOMPARE(resumed.property("item").property("viewOffset").toInt(),1500000);
        show("modules/usenet/views/LocalShow.qml");
        QVERIFY(page);
        page->setProperty("item",series.first());
        emit pairing.itemsLoaded("Night Shift",{QVariantMap{{"title","Season 1"},{"type","localFolder"}}});
        shot("seasons");
        show("modules/usenet/views/LocalSeason.qml");
        QVERIFY(page);
        page->setProperty("navParams",QVariantMap{{"showTitle","Night Shift"},{"item",QVariantMap{{"title","Season 1"}}}});
        emit pairing.itemsLoaded("Season 1",episodes);
        key(Qt::Key_Down);
        key(Qt::Key_Down);
        QCOMPARE(page->property("focusRow").toInt(),1);
        shot("episodes");
        QSignalSpy watch(page,SIGNAL(navigateTo(QString,QVariant,QVariant)));
        key(Qt::Key_Return);
        QCOMPARE(watch.count(),1);
        QCOMPARE(watch.first().first().toString(),"LocalPlayer.qml");
        show("modules/audio_tapes/views/Root.qml");
        QVERIFY(page);
        page->setProperty("tracks",episodes);
        page->setProperty("currentAlbumTitle","Last Train");
        page->setProperty("currentAlbumArtist","South Station");
        page->setProperty("mode","tracks");
        key(Qt::Key_Down);
        shot("tracks");
        auto *audio = root->property("player").value<QObject *>();
        audio->setProperty("running", true);
        const auto sample = [&] {
            QVERIFY(QMetaObject::invokeMethod(audio, "scriptMessageReceived", Q_ARG(QString, "240mp-audio-level"),
                                             Q_ARG(QString, "0.700")));
        };
        sample();
        QCOMPARE(root->property("pulses").toInt(), 0);
        QVariantList songs;
        for (const auto &title : {"First Light", "Midnight Drive", "Blue Hour", "Static Bloom", "Radio Waves", "Last Exit", "Another track with a very long name"}) {
            songs << QVariantMap{{"title",title},{"artist","Sunset FM"},{"album","Coastline '86"},
                                 {"streamUrl","test://music/" + QString(title)},{"ratingKey",title},{"durationDisplay","3:00"}};
        }
        page->setProperty("tracks", songs);
        QVERIFY(QMetaObject::invokeMethod(page,"playTrack",Q_ARG(QVariant,1)));
        QVERIFY(page->findChild<QObject *>("mixtape"));
        audio->setProperty("position",65000);
        auto *strip = page->findChild<QObject *>("audioStrip");
        QVERIFY(strip);
        const auto spectrum = [&](const QString &bands) {
            QVERIFY(QMetaObject::invokeMethod(audio, "scriptMessageReceived",
                                             Q_ARG(QString, "240mp-audio-bands"), Q_ARG(QString, bands)));
        };
        const auto levels = [&] { return strip->property("levels").value<QJSValue>().toVariant().toList(); };
        const QString bass = "0,100,0,0,0,0,0,0,0,0,0,0,0,0";
        spectrum(bass);
        const auto fixed = levels();
        QCOMPARE(fixed.size(), 40);
        QCOMPARE(fixed.at(3).toList().first().toInt(), 12);
        for (int i=0; i<10; ++i) spectrum(bass);
        QCOMPARE(levels(), fixed);
        spectrum("0,0,0,0,0,0,0,0,0,0,0,100,0,0");
        QCOMPARE(levels().at(33).toList().first().toInt(), 12);
        QCOMPARE(levels().at(3).toList().first().toInt(), 9);
        page->setProperty("paused", true);
        spectrum(bass);
        QVERIFY(levels().isEmpty());
        page->setProperty("paused", false);
        spectrum("57,88,46,68,42,77,65,39,72,56,33,55,38,12");
        shot("mixtape");
        key(Qt::Key_X);
        QVERIFY(page->property("queueVisible").toBool());
        key(Qt::Key_Down);
        QCOMPARE(page->property("queueIndex").toInt(), 2);
        QCOMPARE(page->property("trackIndex").toInt(), 1);
        key(Qt::Key_Y);
        QCOMPARE(page->property("repeatMode").toInt(), 1);
        shot("mixtape-queue");
        key(Qt::Key_Return);
        QCOMPARE(page->property("trackIndex").toInt(), 2);
        QVERIFY(!page->property("queueVisible").toBool());
        key(Qt::Key_Left);
        QCOMPARE(page->property("trackIndex").toInt(), 1);
        key(Qt::Key_Y);
        QVERIFY(page->property("shuffled").toBool());
        QCOMPARE(page->property("queuePosition").toInt(),0);
        key(Qt::Key_Y);
        QCOMPARE(page->property("queuePosition").toInt(),1);
        QTest::keyPress(&window,Qt::Key_Right);
        QTRY_VERIFY_WITH_TIMEOUT(page->property("fastForwarding").toBool(),700);
        QTest::keyRelease(&window,Qt::Key_Right);
        QVERIFY(audio->property("position").toInt() > 65000);
        QCOMPARE(page->property("trackIndex").toInt(),1);
        root->setProperty("restores",0);
        sample();
        const bool hasLeds = root->property("themeLightingAvailable").toBool();
        QCOMPARE(root->property("pulses").toInt(), hasLeds ? 1 : 0);
        if (hasLeds) {
            for (const auto *key : {"themeLightingEnabled", "musicPulseEnabled", "menuAnimationsActive"}) {
                root->setProperty(key, false);
                sample();
                root->setProperty(key, true);
            }
            page->setProperty("paused", true);
            sample();
            page->setProperty("paused", false);
            audio->setProperty("muted", true);
            sample();
            audio->setProperty("muted", false);
            audio->setProperty("volume", 0);
            sample();
            audio->setProperty("volume", 65);
            QCOMPARE(root->property("pulses").toInt(), 1);
            QCOMPARE(root->property("restores").toInt(), 6);
            sample();
            QCOMPARE(root->property("pulses").toInt(), 2);
        }
        show("modules/youtube_playlist/views/Root.qml");
        QCOMPARE(root->property("restores").toInt(), hasLeds ? 7 : 0);
        audio->setProperty("running", false);
        QVERIFY(page);
        QCOMPARE(prop("mode"), "message");
        QVERIFY(prop("statusText").contains("PAIR"));
        emit playlists.libraryLoaded({QVariantMap{{"title","Saturday cartoons"},{"input","PLfixture1234"}}});
        QCOMPARE(prop("mode"), "library");
        shot("playlists");
        for (const auto &name : {"usenet/views/TubeTvMenu",
                                 "moonlight/views/Root","ota/views/Root"}) {
            show(QStringLiteral("modules/")+name+".qml");
            QVERIFY2(page,name);
        }
        page->setProperty("hdhomerunSetupVisible",false);
        page->setProperty("channels",QVariantList{QVariantMap{{"name","Station One"},{"number","2.1"}},
                                                 QVariantMap{{"name","Station Two"},{"number","14.3"}}});
        page->setProperty("choosingStation",true);
        shot("channels");
        return;
    }
    auto keys = [&] {
        QStringList result;
        for (const auto &row : page->property("rows").value<QJSValue>().toVariant().toList())
            result << row.toMap()["key"].toString();
        return result;
    };
    auto choose = [&](QString target) {
        const auto names = keys();
        const int index = names.indexOf(target);
        QVERIFY2(index >= 0, qPrintable(target + " absent in " + names.join(",")));
        int from = names.indexOf(prop("selectedKey"));
        for (int i = 0; i < qAbs(index-from); ++i)
            key(index > from ? Qt::Key_Down : Qt::Key_Up);
        QCOMPARE(prop("selectedKey"), target);
        key(Qt::Key_Return);
    };

    QVERIFY(core.needs_server_setup());
    auto checkServerRow = [&](const QString &status) {
        show("views/Settings.qml");
        QVERIFY(page);
        const auto rows = page->property("settingsItems").value<QJSValue>().toVariant().toList();
        for (const auto &row : rows)
            QVERIFY(row.toMap()["action"].toString() != "startup");
        QCOMPARE(rows.value(0).toMap()["action"].toString(), "server");
        QCOMPARE(rows.value(0).toMap()["value"].toString(), status);
        QCOMPARE(rows.value(1).toMap()["sectionKey"].toString(), "appearance");
        shot(status == "PAIRED" ? "settings-paired" : "settings-setup");
        QSignalSpy open(page, SIGNAL(navigateTo(QString,QVariant,QVariant)));
        key(Qt::Key_Return);
        QCOMPARE(open.count(), 1);
        QCOMPARE(open.first().at(0).toString(), "views/ModuleSettings.qml");
        QVERIFY(open.first().at(1).value<QJSValue>().property("serverSettings").toBool());
        QCOMPARE(open.first().at(2).value<QJSValue>().property("currentIndex").toInt(), 0);
        key(Qt::Key_Down);
        key(Qt::Key_Return);
        QCOMPARE(prop("activeSection"), "appearance");
        key(Qt::Key_Escape);
        QCOMPARE(prop("settingsMode"), "main");
    };
    checkServerRow("SET UP");
    auto modules = core.get_installed_modules().toList();
    QCOMPARE(modules.size(), 6);
    for (const auto &entry : modules) {
        const auto id = entry.toMap()["id"].toString();
        QVERIFY(!id.endsWith("emby_jellyfin") && !id.endsWith("local_files"));
    }
    core.save_setting(games, "retronas_host", "library.local");
    core.save_setting(games, "game_source", "RetroNAS");
    show("first");
    QVERIFY(page);
    QCOMPARE(prop("page"),"pair");
    QSignalSpy skipped(page, SIGNAL(goBack()));
    choose("later");
    QCOMPARE(skipped.count(), 1);
    QVERIFY(!core.needs_server_setup());
    core.save_setting("", "server_setup_complete", false);
    show("");
    QVERIFY(page);
    QCOMPARE(prop("activeSection"), "features");
    const auto first = page->property("settingsItems").value<QJSValue>().toVariant().toList().value(0).toMap();
    const auto firstId = first["moduleId"].toString();
    QVERIFY(!firstId.isEmpty());
    key(Qt::Key_Left);
    QCOMPARE(core.get_setting(firstId,"enabled").toBool(),false);
    key(Qt::Key_Right);
    QVERIFY(core.get_setting(firstId,"enabled").toBool());
    shot("features");
    core.save_setting(tube,"enabled",false);
    show(games);
    QVERIFY(page);
    QVERIFY(!keys().contains("game_source") && !keys().contains("retronas_host"));
    QVERIFY(!keys().contains("local_path") && !keys().contains("game_sync"));
    key(Qt::Key_Left);
    QCOMPARE(keys(), QStringList{"enabled"});
    key(Qt::Key_Right);
    choose("pair");
    QCOMPARE(prop("page"), "pair");
    key(Qt::Key_Escape);
    QCOMPARE(prop("page"),"main");
    show("first");
    QVERIFY(page && keys().contains("later"));
    QSignalSpy finished(page, SIGNAL(goBack()));
    shot("pair");
    choose("connect");
    QCOMPARE(prop("selectedKey"), "address");

    QTcpServer api;
    QVERIFY2(api.listen(QHostAddress::LocalHost), qPrintable(api.errorString()));
    const QString url = "http://127.0.0.1:" + QString::number(api.serverPort());
    int attempts = 0;
    int playlistReads = 0;
    connect(&api, &QTcpServer::newConnection, &api, [&] {
        auto *socket = api.nextPendingConnection();
        connect(socket, &QTcpSocket::readyRead, socket, [&,socket] {
            auto bytes = socket->property("partial").toByteArray() + socket->readAll();
            socket->setProperty("partial", bytes);
            if (!bytes.contains("\r\n\r\n")) return;
            if (bytes.startsWith("GET /api/v1/player/games/catalog ")) {
                // Older servers serve the dashboard for routes they don't implement.
                socket->write("HTTP/1.1 200 OK\r\nContent-Type: text/html\r\nContent-Length: 6\r\n\r\n<html>");
            } else if (bytes.startsWith("GET /api/v1/player/public-access")) {
                QVERIFY(bytes.contains("Bearer test-pairing"));
                const auto path = bytes.split(' ').at(1);
                QByteArray body = R"({"success":true,"data":{"playlists":[{"id":"PLfixture0001","title":"Cartoons"},{"id":"PLfixture0002","title":"Films"}]}})";
                if (path.contains("/items")) {
                    ++playlistReads;
                    body = R"({"success":true,"data":{"items":[{"id":"abcdefghijk","title":"Pilot","duration":180}]}})";
                }
                if (path.contains("/resolve?"))
                    body = R"({"success":true,"data":{"ready":true}})";
                socket->write("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: "
                              + QByteArray::number(body.size()) + "\r\n\r\n" + body);
            } else if (!bytes.startsWith("POST /api/tater/players/pair ")) {
                socket->write("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: 2\r\n\r\n{}");
            } else {
                if (!bytes.contains("\"pin\":\"012345\"")) return;
                ++attempts;
                if (attempts == 1) return; // Back while the first request is in flight.
                QByteArray answer = attempts == 2 ? "HTTP/1.1 401 Unauthorized\r\n" : "HTTP/1.1 200 OK\r\n";
                QByteArray body = attempts == 2 ? "{}" : R"({"success":true,"data":{"token":"test-pairing"}})";
                socket->write(answer + "Content-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body);
            }
            socket->disconnectFromHost();
        });
    });
    auto enterAddress = [&] {
        choose("address");
        for (const QChar ch : url.mid(7)) key(Qt::Key(ch.unicode()));
        key(Qt::Key_Return);
        QCOMPARE(prop("address"),url.mid(7));
        QCOMPARE(prop("selectedKey"),"code");
    };
    auto enterCode = [&] {
        choose("code");
        auto *keyboard = root->property("keys").value<QObject *>();
        QVERIFY(keyboard && keyboard->property("digitsOnly").toBool());
        if (attempts == 2) {
            shot("keypad");
            for (auto k : {Qt::Key_Down, Qt::Key_Down, Qt::Key_Down, Qt::Key_Right, Qt::Key_Return,
                           Qt::Key_Up, Qt::Key_Up, Qt::Key_Up, Qt::Key_Left, Qt::Key_Return,
                           Qt::Key_Right, Qt::Key_Return, Qt::Key_Right, Qt::Key_Return,
                           Qt::Key_Down, Qt::Key_Left, Qt::Key_Left, Qt::Key_Return, Qt::Key_Right, Qt::Key_Return})
                key(k);
        } else {
            for (auto digit : {Qt::Key_0, Qt::Key_1, Qt::Key_2, Qt::Key_3, Qt::Key_4, Qt::Key_5})
                key(digit);
        }
        key(Qt::Key_Return);
        QCOMPARE(prop("code"), "012345");
        QCOMPARE(prop("selectedKey"), "connect");
        key(Qt::Key_Return);
    };
    enterAddress();
    shot("code");
    enterCode();
    QTRY_COMPARE(attempts, 1);
    key(Qt::Key_Escape);
    QVERIFY(core.get_setting(tube,"tater_server_token").toString().isEmpty());
    QVERIFY(core.needs_server_setup());
    QCOMPARE(prop("selectedKey"),"later");
    QCOMPARE(prop("address"),url.mid(7));
    QVERIFY(prop("code").isEmpty());
    enterCode();
    QTRY_COMPARE(attempts, 2);
    QTRY_VERIFY(!page->property("pairing").toBool());
    QCOMPARE(prop("page"), "pair");
    QVERIFY(core.needs_server_setup());
    QVERIFY(prop("code").isEmpty());
    bool consistent = true;
    const auto monitor = connect(&core, &AppCore::moduleSettingChanged, &api, [&](QString id,QString, QVariant) {
        if (id == tube) consistent &= core.get_setting(tube,"tater_server_token") == "test-pairing"
                                    && core.get_setting(tube,"tater_server_url") == url
                                    && !core.needs_server_setup();
    });
    enterCode();
    QTRY_COMPARE(finished.count(),1);
    disconnect(monitor);
    QVERIFY(consistent && !core.needs_server_setup());
    show(games);
    QVERIFY(page && page->property("paired").toBool());
    QVERIFY(keys().contains("game_sync") && !keys().contains("retronas_host"));
    QCOMPARE(retro.get_auth_state(), "authed");
    shot("paired");
    choose("refresh_game_cache");
    QTRY_VERIFY(prop("status").contains("UPDATE TATER TUBE SERVER"));
    QVERIFY(!core.needs_server_setup());
    choose("advanced");
    QVERIFY(keys().contains("restore_game_controller"));
    key(Qt::Key_Escape);
    QCOMPARE(prop("selectedKey"),"advanced");
    QVERIFY(!keys().contains("game_source") && !keys().contains("pair"));
    QCOMPARE(core.get_setting(games, "retronas_host").toString(), "library.local");
    QCOMPARE(prop("page"),"main");
    QCOMPARE(attempts,3);
    QVERIFY(!core.get_setting(tube,"enabled").toBool());
    core.save_setting(tube,"enabled",true);
    show(tube);
    QVERIFY(page);
    QVERIFY(!keys().contains("tater_server_token") && !keys().contains("tater_server_url"));
    QVERIFY(page->property("paired").toBool());
    shot("tube");

    // Normal playback and TV channel switches must both go through the paired server.
    auto *player = root->property("player").value<QObject *>();
    QVERIFY(player);
    const auto publicBase = url + "/api/v1/player/public-access/PLfixture";
    show("modules/youtube_playlist/views/Root.qml");
    QTRY_COMPARE(prop("mode"),"library");
    key(Qt::Key_Down);
    key(Qt::Key_Return);
    QTRY_COMPARE(prop("mode"),"list");
    key(Qt::Key_Return);
    QTRY_COMPARE(player->property("plays").toInt(),1);
    QVERIFY(player->property("lastUrl").toString().startsWith(publicBase + "0001/abcdefghijk/stream?"));
    QCOMPARE(player->property("lastHeaders").toString(),"Authorization: Bearer test-pairing");
    QVERIFY(!player->property("allowedDirect").toBool());

    show("modules/youtube_playlist/views/Root.qml");
    QTRY_COMPARE(prop("mode"),"library");
    key(Qt::Key_Return);
    QCOMPARE(prop("mode"),"tvmenu");
    key(Qt::Key_Return);
    QTRY_COMPARE(player->property("plays").toInt(),2);
    QCOMPARE(playlistReads,2); // One on demand and only the tuned TV channel.
    const auto initialStream = player->property("lastUrl").toString();
    QVERIFY(initialStream.startsWith(publicBase));
    key(Qt::Key_Down);
    QTRY_COMPARE(player->property("plays").toInt(),3);
    QVERIFY(player->property("lastUrl").toString().startsWith(publicBase));
    QVERIFY(player->property("lastUrl").toString() != initialStream);
    QCOMPARE(player->property("lastHeaders").toString(),"Authorization: Bearer test-pairing");
    QVERIFY(!player->property("allowedDirect").toBool());
    QCOMPARE(playlistReads,3);
    key(Qt::Key_Up);
    QTRY_COMPARE(player->property("plays").toInt(),4);
    QCOMPARE(player->property("lastUrl").toString(),initialStream);
    QCOMPARE(playlistReads,3);
    api.close();
    key(Qt::Key_Down);
    QTRY_COMPARE(prop("mode"),"message");
    QVERIFY(prop("statusText").startsWith("CANNOT REACH"));
    QCOMPARE(player->property("plays").toInt(),4);
    checkServerRow("PAIRED");
    show("server");
    QVERIFY(page && keys().contains("unpair"));
    choose("unpair");
    key(Qt::Key_Return);
    QCOMPARE(core.get_setting(tube,"tater_server_token").toString(), "test-pairing");
    choose("unpair");
    choose("confirm");
    QVERIFY(core.get_setting(tube,"tater_server_token").toString().isEmpty());
    QVERIFY(core.get_setting(tube,"tater_server_url").toString().isEmpty());
    QVERIFY(!page->property("paired").toBool() && !core.needs_server_setup());
    QCOMPARE(retro.get_auth_state(), "none");
    QCOMPARE(core.get_module_auth_state("com.240mp.audio_tapes"), "none");
    QCOMPARE(core.get_setting(games, "retronas_host").toString(), "library.local");

    const QVariantMap sample{{"id","one"},{"title","My playlist"},{"input","PL12345678901234567890"}};
    core.save_setting(youtube,"playlists",QVariantList{sample});
    show(youtube);
    QVERIFY(page);
    QVERIFY(!keys().contains("remove_playlist_id"));
    shot("public");
    QVERIFY(keys().contains("pair") && !keys().contains("playlists"));
    QCOMPARE(core.get_setting(youtube,"playlists").toList().size(),1);
    choose("advanced");
    QVERIFY(keys().contains("tv_mode_commercials"));
    key(Qt::Key_Escape);
    QCOMPARE(prop("selectedKey"),"advanced");
}

void FeatureSettingsTest::picks()
{
    const QString base = QStringLiteral(TATER_TUBE_TEST_APP_ROOT);
    QTemporaryDir tmp;
    QTcpServer api;
    QVERIFY(api.listen(QHostAddress::LocalHost));
    const QString server = "http://127.0.0.1:" + QString::number(api.serverPort());
    QJsonArray media;
    for (int n = 0; n < 8; ++n) {
        media.append(QJsonObject{{"id",QString::number(n+1)},
            {"title",n == 0 ? "Back to the Future" : "Series " + QString::number(n)},
            {"watch_suggestion", n == 0 ? "Want to watch Back to the Future?" : ""},
            {"media_type", n == 0 ? "movie" : "show"},
            {"reason","You liked the sci-fi comedy in Ghostbusters."},
            {"launch",QJsonObject{{"type","localFile"},{"year",1985},
                {"episodeStill", server+"/missing?player_token=private-test"},
                {"backdrop",server+"/wide"}}}});
    }
    QList<QJsonObject> spoken;
    QList<QJsonObject> artRequests;
    bool pixelArtEnabled = true;
    bool holdVoice = false;
    bool gamesOnlyGreeting = false;
    QByteArray picture;
    QBuffer buffer(&picture);
    buffer.open(QIODevice::WriteOnly);
    QImage thumb(240,124,QImage::Format_RGB32);
    thumb.fill(QColor("#27435f"));
    QVERIFY(thumb.save(&buffer,"PNG"));
    connect(&api, &QTcpServer::newConnection, &api, [&] {
        auto *socket = api.nextPendingConnection();
        connect(socket, &QTcpSocket::readyRead, socket, [&, socket] {
            const auto req = socket->peek(socket->bytesAvailable());
            const auto offset = req.indexOf("\r\n\r\n");
            if (offset < 0) return;
            const auto length = QRegularExpression("(?i)Content-Length: (\\d+)").match(QString::fromLatin1(req)).captured(1).toInt();
            if (req.size() < offset+4+length) return;
            socket->readAll();
            QByteArray body = "{}";
            QByteArray mime = "application/json";
            QByteArray status = "200 OK";
            if (req.startsWith("GET /api/tater/recommendations?")) {
                QJsonObject data{{"items",media}};
                if (req.contains("retro=1"))
                    data["game_picks"] = QJsonArray{QJsonObject{{"id","first"},{"reason","Core selection"}}};
                if (!media.isEmpty()) data["batch"] = QJsonObject{{"id","b"}};
                if (gamesOnlyGreeting) data["boot_batch_id"] = "game-startup";
                body = QJsonDocument(QJsonObject{{"success",true},{"data",data}}).toJson();
            } else if (req.startsWith("POST /api/tater/retro/pick-art ")) {
                artRequests.append(QJsonDocument::fromJson(req.mid(offset+4)).object());
                const QString image = QString::fromLatin1(picture.toBase64());
                QJsonObject data{{"enabled",pixelArtEnabled},{"watch",image},{"play",image}};
                body = QJsonDocument(QJsonObject{{"data",data}}).toJson();
            } else if (req.startsWith("POST /api/tater/tts/requests ")) {
                spoken.append(QJsonDocument::fromJson(req.mid(offset+4)).object());
                body = R"({"data":{"id":"voice"}})";
            } else if (req.startsWith("GET /api/tater/tts/requests/voice/audio ")) {
                body = "fixture-wave";
                mime = "audio/wav";
            } else if (req.startsWith("GET /api/tater/tts/requests/voice ")) {
                body = holdVoice ? R"({"data":{"status":"pending"}})" : R"({"data":{"status":"ready"}})";
            } else if (req.startsWith("GET /missing?")) {
                status = "404 Not Found";
            } else if (req.startsWith("GET /wide ")) {
                body = picture;
                mime = "image/png";
            }
            socket->write("HTTP/1.1 " + status + "\r\nConnection: close\r\nContent-Type: " + mime
                          + "\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body);
            socket->disconnectFromHost();
        });
        connect(socket,&QTcpSocket::disconnected,socket,&QObject::deleteLater);
    });

    AppCore core(base,tmp.path());
    QSignalSpy coreGames(&core,&AppCore::taterGamePicksReceived);
    QVERIFY(core.save_tater_pairing(server,"test-token"));
    QTRY_COMPARE(core.taterRecommendations().size(),8);
    QVERIFY(!coreGames.isEmpty());
    QCOMPARE(coreGames.first()[0].toList().value(0).toMap().value("reason").toString(), "Core selection");
    QSignalSpy audio(&core,&AppCore::taterNarrationAudioReady);
    QSignalSpy artwork(&core,&AppCore::taterPickArtworkReady);
    QQmlEngine engine;
    engine.addImportPath(base+"/views");
    engine.rootContext()->setContextProperty("appCore",&core);
    engine.rootContext()->setContextProperty("qtQuickEffectsAvailable",false);
    const int fontId = QFontDatabase::addApplicationFont(base + "/assets/fonts/VCR_OSD_MONO_1.001.ttf");
    engine.rootContext()->setContextProperty("testFont",QFontDatabase::applicationFontFamilies(fontId).value(0));
    QQmlComponent ui(&engine);
    ui.setData(R"QML(import QtQuick
Item {
    id: root
    property real sw: width
    property real sh: height
    property bool handheldUi: width < 1100
    property real contentLeft: sw * .0375
    property string globalFont: testFont
    property color surfaceColor: "#050505"
    property color accentColor: "#ff4a00"
    property color primaryColor: "white"
    property color secondaryColor: "#e8e8e8"
    property color tertiaryColor: "#8a8a8a"
    property var hints: ({select:"[A]",back:"[B]"})
    function uiFont(f) { return Math.round(sh*f*(handheldUi ? 1.25 : 1)) }
    QtObject { id: deviceSettingsBackend; property int batteryPercent: 82; property bool charging: false }
    QtObject {
        id: retroBackend
        property var gamePicks: [
            {id:"first",title:"Chrono Trigger",gameSystem:"snes",media_type:"SNES",genre:"RPG",art:"first-art",reason:"More RPGs from your library"},
            {id:"second",title:"Test Port",gameSystem:"ports",portId:"port",media_type:"Ports",reason:"Try something new"},
            {id:"third",title:"Third",gameSystem:"gba",media_type:"GBA"}]
        signal artworkReady(string art, string url)
        function game_art(art) { root.artRequested = art }
        function dismiss_game(id) { root.hiddenGame=id; gamePicks=gamePicks.filter(g=>g.id!==id.split(":")[0]) }
    }
    property string hiddenGame: ""
    property string artRequested: ""
    property alias screen: loader.item
    property string route: ""
    property var saved: ({})
    property string launched: ""
    function earlyRefresh(){ retroBackend.gamePicksChanged() }
    function clearGames(){ retroBackend.gamePicks=[] }
    function addGame(){ retroBackend.gamePicks=[{id:"late",title:"Late Game",gameSystem:"snes"}] }
    function fresh(){ saved={}; restore() }
    function restore(){loader.source="";loader.setSource("views/TaterPicks.qml",{navListState:saved})}
    Loader { id: loader; anchors.fill:parent; focus:true; source:"views/TaterPicks.qml"; onLoaded:item.forceActiveFocus() }
    Connections {
        target: loader.item
        function onNavigateTo(path,params,listState){
            root.route=path; root.launched=params.recommendation.id; root.saved=listState
        }
    }
})QML", QUrl::fromLocalFile(base+"/picks-test.qml"));
    QVERIFY2(ui.isReady(),qPrintable(ui.errorString()));
    QQuickWindow window;
    const QSize size(640,480);
    window.resize(size);
    window.setColor(QColor("#050505"));
    QScopedPointer<QObject> wrapper(ui.create());
    QVERIFY(wrapper);
    auto *root=qobject_cast<QQuickItem *>(wrapper.data());
    root->setParentItem(window.contentItem());
    root->setSize(size);
    window.show();
    auto *page=root->property("screen").value<QObject*>();
    QVERIFY(page);
    auto key=[&](Qt::Key k){QTest::keyClick(&window,k);QCoreApplication::processEvents();};
    auto snapshot=[&](const QString &name) {
        const auto dir=qEnvironmentVariable("TATER_FEATURE_SHOTS");
        if(dir.isEmpty()) return;
        QTest::qWait(80);
        QVERIFY(window.grabWindow().save(dir+"/"+name+".png"));
    };
    QTest::qWait(100);
    QVERIFY(QMetaObject::invokeMethod(root,"earlyRefresh"));
    QTRY_COMPARE(audio.size(),1);
    QCOMPARE(spoken.size(),1);
    QCOMPARE(spoken[0]["briefing_kind"].toString(),"watch_play");
    QCOMPARE(spoken[0]["game_id"].toString(),"first");
    QCOMPARE(spoken[0]["recommendation_id"].toString(),"1");
    QCOMPARE(root->property("artRequested").toString(),"first-art");
    QCOMPARE(page->property("summary").toString(),
             "Want to watch Back to the Future? Or you could play Chrono Trigger.");
    QTRY_VERIFY(artwork.size() >= 2);
    QVERIFY(artwork.first()[1].toString().isEmpty());
    const auto artPath = artwork.last()[1].toUrl().toLocalFile();
    QVERIFY(!artPath.isEmpty());
    QCOMPARE(QImage(artPath).size(), thumb.size());
    QVERIFY(!artRequests.isEmpty());
    QCOMPARE(artRequests.first()["watch_ids"].toArray().size(),8);
    QCOMPARE(artRequests.first()["game_ids"].toArray().size(),3);
    QCOMPARE(artRequests.first()["game_ids"].toArray().first().toString(),"first");
    QVERIFY(!artRequests.first().contains("title"));
    auto *watchScene = page->findChild<QObject*>("watchScene");
    auto *playScene = page->findChild<QObject*>("playScene");
    QVERIFY(watchScene && playScene);
    QTRY_VERIFY(watchScene->property("visible").toBool() && playScene->property("visible").toBool());
    QVERIFY(!watchScene->property("smooth").toBool());
    // Disabling generation must reveal the regular art on the same screen.
    pixelArtEnabled = false;
    QVERIFY(QMetaObject::invokeMethod(page,"requestScenesSoon"));
    QTRY_VERIFY(!watchScene->property("visible").toBool() && !playScene->property("visible").toBool());
    QVERIFY(QFileInfo::exists(artPath));
    core.finishTaterNarrationPlayback(audio.first()[1].toULongLong());
    snapshot("picks");
    for (const auto &resolution : {QSize(1024,768), QSize(1280,720)}) {
        window.resize(resolution);
        root->setSize(resolution);
        snapshot("picks-" + QString::number(resolution.width()));
    }
    window.resize(size);
    root->setSize(size);
    key(Qt::Key_Up);
    QCOMPARE(page->property("watchIndex").toInt(),7);
    emit core.retroPickArtReady("b","1","first","stale","stale",false);
    QVERIFY(page->property("watchScene").toString().isEmpty());
    key(Qt::Key_Right);
    key(Qt::Key_Down);
    QCOMPARE(page->property("gameIndex").toInt(),1);
    QCOMPARE(page->property("watchIndex").toInt(),7);
    key(Qt::Key_X);
    QTRY_COMPARE(audio.size(),2);
    QCOMPARE(spoken.last()["game_id"].toString(),"second");
    QCOMPARE(spoken.last()["recommendation_id"].toString(),"8");
    key(Qt::Key_X);
    QVERIFY(!core.taterNarrating());
    key(Qt::Key_Return);
    QCOMPARE(root->property("route").toString(),"modules/retro/views/Root.qml");
    QCOMPARE(root->property("launched").toString(),"second");
    QVERIFY(QMetaObject::invokeMethod(root,"restore"));
    page=root->property("screen").value<QObject*>();
    QVERIFY(page && page->property("playingSide").toBool());
    QCOMPARE(page->property("gameIndex").toInt(),1);
    QVERIFY(page->property("welcomed").toBool());
    key(Qt::Key_Y);
    QCOMPARE(root->property("hiddenGame").toString(),"second:port");
    key(Qt::Key_Left);
    key(Qt::Key_Return);
    QCOMPARE(root->property("route").toString(),"modules/usenet/views/Root.qml");
    QCOMPARE(root->property("launched").toString(),"8");
    key(Qt::Key_Y);
    QCOMPARE(page->findChild<QObject*>("watchCard")->property("count").toInt(),7);
    const QJsonArray savedMedia = media;
    media = {};
    core.refreshTaterRecommendations();
    QTRY_VERIFY(core.taterRecommendations().isEmpty());
    QVERIFY(page->property("playingSide").toBool());
    key(Qt::Key_X);
    QTRY_COMPARE(audio.size(),3);
    QCOMPARE(spoken.last()["game_id"].toString(),"third");
    QVERIFY(spoken.last()["batch_id"].toString().isEmpty());
    snapshot("picks-game-only");
    key(Qt::Key_Escape);
    QVERIFY(!core.taterNarrating());

    // Enter with games alone and no batch. The welcome must still fire.
    QVERIFY(QMetaObject::invokeMethod(root,"fresh"));
    QTRY_COMPARE(audio.size(),4);
    QCOMPARE(spoken.last()["game_id"].toString(),"first");
    QVERIFY(spoken.last()["recommendation_id"].toString().isEmpty());
    key(Qt::Key_Escape);

    media = savedMedia;
    core.refreshTaterRecommendations();
    QTRY_COMPARE(core.taterRecommendations().size(),8);
    QVERIFY(QMetaObject::invokeMethod(root,"clearGames"));
    QVERIFY(QMetaObject::invokeMethod(root,"fresh"));
    QTRY_COMPARE(audio.size(),5);
    QVERIFY(spoken.last()["game_id"].toString().isEmpty());
    QCOMPARE(spoken.last()["recommendation_id"].toString(),"1");
    key(Qt::Key_Escape);

    // A late game catalog should replace a pending media-only welcome once.
    holdVoice = true;
    QVERIFY(QMetaObject::invokeMethod(root,"fresh"));
    QTRY_COMPARE(spoken.size(),6);
    QVERIFY(core.taterNarrationPending());
    QVERIFY(QMetaObject::invokeMethod(root,"addGame"));
    holdVoice = false;
    QTRY_COMPARE(audio.size(),6);
    QCOMPARE(spoken.size(),7);
    QCOMPARE(spoken.last()["game_id"].toString(),"late");
    key(Qt::Key_Escape);

    QVERIFY(core.save_setting("com.240mp.usenet","tater_picks_narration","off"));
    QVERIFY(QMetaObject::invokeMethod(root,"fresh"));
    page = root->property("screen").value<QObject*>();
    QVERIFY(page && !page->property("welcomeEnabled").toBool());
    key(Qt::Key_X);
    QTest::qWait(850);
    QCOMPARE(spoken.size(),7);

    // A fresh home screen can request the greeting without a Watch batch.
    media = {};
    gamesOnlyGreeting = true;
    QTemporaryDir gameOnlyData;
    AppCore gameOnly(base, gameOnlyData.path());
    gameOnly.setHomeScreenActive(true);
    QVERIFY(gameOnly.save_tater_pairing(server, "game-only-token"));
    QTRY_COMPARE(spoken.size(),8);
    QCOMPARE(spoken.last()["briefing_kind"].toString(),"boot");
    QCOMPARE(spoken.last()["batch_id"].toString(),"game-startup");
    QVERIFY(gameOnly.taterRecommendations().isEmpty());
}


QTEST_MAIN(FeatureSettingsTest)
#include "FeatureSettingsTest.moc"
