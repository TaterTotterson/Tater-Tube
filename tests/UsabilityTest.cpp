#include <QtTest>
#include <QTemporaryDir>
#include <QFile>
#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include "modules/retro/RomCache.h"
#include <QQuickWindow>
#include <QKeyEvent>
#include <QQuickItem>
#include <QQmlEngine>
#include <QQmlContext>
#include <QQmlComponent>
#include <QTcpServer>
#include <QTcpSocket>
#include "input/InputManager.h"
#include "platform/SystemToolsBackend.h"
#include "platform/DeviceSettingsBackend.h"

namespace {
void writeFile(const QString &path, const QByteArray &bytes) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path); QVERIFY(file.open(QIODevice::WriteOnly)); QCOMPARE(file.write(bytes), bytes.size());
}
int attachPad(const char *name, quint16 product, const char *controllerName = nullptr) {
#if SDL_VERSION_ATLEAST(2, 24, 0)
    SDL_VirtualJoystickDesc desc{};
    desc.version = SDL_VIRTUAL_JOYSTICK_DESC_VERSION;
    desc.type = SDL_JOYSTICK_TYPE_GAMECONTROLLER;
    desc.naxes = 6; desc.nbuttons = 16; desc.nhats = 1;
    desc.vendor_id = 0x1209; desc.product_id = product; desc.name = name;
    const int index = SDL_JoystickAttachVirtualEx(&desc);
    if (index < 0) return index;
    char guid[33] = {};
    SDL_JoystickGetGUIDString(SDL_JoystickGetDeviceGUID(index), guid, sizeof(guid));
    const QByteArray mapping = QByteArray(guid) + ',' + (controllerName ? controllerName : name) +
        ",a:b0,b:b1,x:b2,y:b3,leftshoulder:b4,rightshoulder:b5,back:b8,start:b9,guide:b10,leftstick:b11,rightstick:b12,leftx:a0,lefty:a1,rightx:a2,righty:a3,lefttrigger:a4,righttrigger:a5,dpup:h0.1,dpdown:h0.4,dpleft:h0.8,dpright:h0.2,";
    SDL_GameControllerAddMapping(mapping.constData());
    return index;
#else
    Q_UNUSED(name); Q_UNUSED(product); Q_UNUSED(controllerName);
    return -1;
#endif
}
QString confirmToken(const QVariantMap &mapping) {
    return mapping.value("bindings").toMap().value("b").toMap().value("inputToken").toString();
}
QVariantMap changedConfirm(QVariantMap mapping, const QString &token) {
    auto bindings = mapping.value("bindings").toMap();
    bindings["b"] = QVariantMap{{"inputToken", token}, {"label", "CUSTOM"}, {"retroType", "btn"}, {"retroValue", "7"}};
    mapping["bindings"] = bindings;
    return mapping;
}
}

class KeyRecorder : public QObject {
public:
    QList<int> presses;
    bool eventFilter(QObject *, QEvent *event) override {
        if (event->type() == QEvent::KeyPress && !static_cast<QKeyEvent *>(event)->isAutoRepeat())
            presses.append(static_cast<QKeyEvent *>(event)->key());
        return false;
    }
};

class SettingsStub : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    Q_INVOKABLE QVariant get_settings() { return QVariantMap(); }
    Q_INVOKABLE QVariant get_setting(const QString &, const QString &) { return QString("4 GB"); }
    Q_INVOKABLE void save_setting(const QString &, const QString &, const QVariant &) {}
};

class UsabilityTest : public QObject {
    Q_OBJECT
private slots:
    void profilesStaySeparateAndSurviveReconnect();
    void emulatorExportTracksTheConnectedLayout();
    void previewsValidateAndRevertWithoutOverwritingSavedControls();
    void mappingRecordsOnlySelectedController();
    void failedSaveKeepsPreviousMapping();
    void wifiChoosesConnectedWirelessAndNeverEthernet();
    void legacyMappingMigratesToOneProfile();
    void completeLegacyMappingKeepsItsOwnerAfterRestart();
    void remappingAndDeadzoneDeliverOneActionPerPress();
    void setupKeepsOneProfileForBothSdlNames();
    void oldGeneratedMappingsDoNotDoublePress();
    void wifiAndBatteryRenderConnectionStates();
    void storageCannotClearDuringGameAndCanRecover();
    void diagnosticsRetryCancelAndValidateTuner();
    void screensRenderAtHandheldSizes();
};

void UsabilityTest::profilesStaySeparateAndSurviveReconnect() {
    QTemporaryDir dir;
    QString firstProfile;
    {
        InputManager input(dir.path());
        const int a = attachPad("Built-in test pad", 100);
        const int b = attachPad("Bluetooth test pad", 200);
        if (a < 0 || b < 0) QSKIP("SDL virtual controllers require SDL 2.24");
        QTRY_COMPARE(input.controllers().size(), 2);
        const auto pads = input.controllers();
        const auto first = pads[0].toMap().value("id").toString();
        const auto second = pads[1].toMap().value("id").toString();
        QVERIFY(input.selectController(first));
        firstProfile = pads[0].toMap().value("profile_id").toString();
        auto mapping = changedConfirm(input.getControllerMapping(), "joy_button_7");
        mapping["menu_deadzone"] = 30;
        QVERIFY(input.saveControllerMapping(mapping));
        QVERIFY(input.selectController(second));
        QCOMPARE(confirmToken(input.getControllerMapping()), QString("a"));
        QVERIFY(input.selectController(first));
        QCOMPARE(confirmToken(input.getControllerMapping()), QString("joy_button_7"));
        QCOMPARE(input.getControllerMapping().value("menu_deadzone").toInt(), 30);
        QFile exported(dir.filePath("controller-map.json")); QVERIFY(exported.open(QIODevice::ReadOnly));
        const auto players = QJsonDocument::fromJson(exported.readAll()).object().value("players").toArray();
        QCOMPARE(players.size(), 2);
        QCOMPARE(players[0].toObject().value("joystick_index").toInt(), a);
        QCOMPARE(players[1].toObject().value("joystick_index").toInt(), b);
        const auto defaults = input.defaultControllerMapping();
        QCOMPARE(confirmToken(defaults), QString("a"));
        QCOMPARE(confirmToken(input.getControllerMapping()), QString("joy_button_7"));
        SDL_JoystickDetachVirtual(b); SDL_JoystickDetachVirtual(a);
    }
    {
        InputManager input(dir.path());
        const int a = attachPad("Built-in test pad", 100);
        QTRY_COMPARE(input.controllers().size(), 1);
        QCOMPARE(input.controllers()[0].toMap().value("profile_id").toString(), firstProfile);
        QCOMPARE(confirmToken(input.getControllerMapping()), QString("joy_button_7"));
        SDL_JoystickDetachVirtual(a);
    }
}

void UsabilityTest::emulatorExportTracksTheConnectedLayout() {
    QTemporaryDir dir;
    InputManager input(dir.path());
    const int first = attachPad("Player Two", 721);
    const int second = attachPad("Player One", 722);
    if (first < 0 || second < 0) QSKIP("SDL virtual controllers require SDL 2.24");
    QTRY_COMPARE(input.controllers().size(), 2);
    const auto selected = input.controllers().last().toMap().value("id").toString();
    QVERIFY(input.selectController(selected));
    auto profile = input.getControllerMapping();
    auto bindings = profile.value("bindings").toMap();
    bindings["up"] = QVariantMap{{"inputToken","dpup"}};
    bindings["left"] = QVariantMap{{"inputToken","joy_hat_0_right"}};
    bindings["l_x_minus"] = QVariantMap{{"inputToken","leftx-"},{"retroType","axis"},{"retroValue","-5"}};
    bindings.remove("r_y_plus");
    profile["bindings"] = bindings;
    QVERIFY(input.saveControllerMapping(profile));
    auto players = [&] {
        QFile file(dir.filePath("controller-map.json"));
        if (!file.open(QIODevice::ReadOnly)) return QJsonArray{};
        return QJsonDocument::fromJson(file.readAll()).object().value("players").toArray();
    };
    QCOMPARE(players().size(),2);
    QCOMPARE(players()[0].toObject().value("joystick_index").toInt(),second);
    const auto game = players()[0].toObject().value("bindings").toObject();
    QCOMPARE(game.value("up").toObject().value("retroValue").toString(),"h0up");
    QCOMPARE(game.value("left").toObject().value("retroValue").toString(),"h0right");
    QCOMPARE(game.value("l_x_minus").toObject().value("retroValue").toString(),"-0");
    QVERIFY(!game.contains("r_y_plus"));
    QCOMPARE(input.getControllerMapping().value("bindings").toMap(),bindings);
    SDL_JoystickDetachVirtual(first);
    QTRY_COMPARE(players().size(),1);
    QCOMPARE(players()[0].toObject().value("joystick_index").toInt(),first);
    QCOMPARE(input.activeController(),selected);
    SDL_JoystickDetachVirtual(first); // remaining device moved down one index
}

void UsabilityTest::previewsValidateAndRevertWithoutOverwritingSavedControls() {
    QTemporaryDir dir;
    InputManager input(dir.path());
    const int pad = attachPad("Preview pad", 300);
    if (pad < 0) QSKIP("SDL virtual controllers require SDL 2.24");
    QTRY_COMPARE(input.controllers().size(), 1);
    const auto original = input.getControllerMapping();
    auto invalid = original;
    auto bindings = invalid.value("bindings").toMap(); bindings.remove("a"); invalid["bindings"] = bindings;
    QVERIFY(!input.validateControllerMapping(invalid).isEmpty());
    QVERIFY(!input.previewControllerMapping(invalid));
    const auto candidate = changedConfirm(original, "joy_button_7");
    QVERIFY(input.previewControllerMapping(candidate));
    QCOMPARE(confirmToken(input.getControllerMapping()), QString("joy_button_7"));
    QFile saved(dir.filePath("controller-map.json")); QVERIFY(saved.open(QIODevice::ReadOnly));
    QCOMPARE(confirmToken(QJsonDocument::fromJson(saved.readAll()).object().toVariantMap()), confirmToken(original));
    input.cancelControllerPreview();
    QCOMPARE(confirmToken(input.getControllerMapping()), confirmToken(original));
    QVERIFY(input.previewControllerMapping(candidate));
    QVERIFY(input.keepControllerPreview());
    QCOMPARE(confirmToken(input.getControllerMapping()), QString("joy_button_7"));
    QSignalSpy reverted(&input, &InputManager::controllerPreviewEnded);
    QVERIFY(input.previewControllerMapping(original));
    QTRY_COMPARE_WITH_TIMEOUT(reverted.count(), 1, 17000);
    QCOMPARE(reverted[0][0].toBool(), false);
    QCOMPARE(confirmToken(input.getControllerMapping()), QString("joy_button_7"));
    SDL_JoystickDetachVirtual(pad);
}

void UsabilityTest::failedSaveKeepsPreviousMapping() {
    QTemporaryDir dir;
    InputManager input(dir.path());
    const int pad = attachPad("Save failure pad", 304);
    if (pad < 0) QSKIP("SDL virtual controllers require SDL 2.24");
    QTRY_COMPARE(input.controllers().size(), 1);
    const auto previous = input.getControllerMapping();
    const QString inputPath = dir.filePath("input.cfg");
    QFile cfg(inputPath); QVERIFY(cfg.open(QIODevice::ReadOnly)); const auto bytes = cfg.readAll(); cfg.close();
    QVERIFY(QFile::remove(inputPath)); QVERIFY(QDir().mkpath(inputPath));
    QVERIFY(!input.saveControllerMapping(changedConfirm(previous, "joy_button_7")));
    QCOMPARE(confirmToken(input.getControllerMapping()), confirmToken(previous));
    QFile exported(dir.filePath("controller-map.json")); QVERIFY(exported.open(QIODevice::ReadOnly));
    QCOMPARE(confirmToken(QJsonDocument::fromJson(exported.readAll()).object().toVariantMap()), confirmToken(previous));
    QVERIFY(QDir().rmdir(inputPath)); writeFile(inputPath, bytes);
    SDL_JoystickDetachVirtual(pad);
}

void UsabilityTest::mappingRecordsOnlySelectedController() {
    QTemporaryDir dir;
    InputManager input(dir.path());
    const int a = attachPad("Mapper A", 301), b = attachPad("Mapper B", 302);
    if (a < 0 || b < 0) QSKIP("SDL virtual controllers require SDL 2.24");
    QTRY_COMPARE(input.controllers().size(), 2);
    QVERIFY(input.selectController(input.controllers()[0].toMap().value("id").toString()));
    SDL_Joystick *one = SDL_JoystickOpen(a), *two = SDL_JoystickOpen(b);
    QVERIFY(one && two);
    input.beginControllerMapping();
    QSignalSpy captured(&input, &InputManager::controllerMappingInput);
    QCOMPARE(SDL_JoystickSetVirtualButton(two, 7, SDL_PRESSED), 0);
    QTest::qWait(80); QCOMPARE(captured.count(), 0);
    QCOMPARE(SDL_JoystickSetVirtualButton(one, 6, SDL_PRESSED), 0);
    QTRY_COMPARE(captured.count(), 1);
    input.endControllerMapping();
    input.beginControllerTest();
    SDL_JoystickSetVirtualButton(one, 6, SDL_RELEASED);
    SDL_JoystickSetVirtualAxis(one, 0, 18000);
    QTRY_VERIFY(!input.controllerState().value("axes").toMap().isEmpty());
    input.endControllerTest();
    SDL_JoystickClose(two); SDL_JoystickClose(one);
    SDL_JoystickDetachVirtual(b); SDL_JoystickDetachVirtual(a);
}

void UsabilityTest::completeLegacyMappingKeepsItsOwnerAfterRestart() {
    QTemporaryDir dir;
    {
        InputManager input(dir.path());
        const int pad = attachPad("Complete legacy pad", 610);
        if (pad < 0) QSKIP("SDL virtual controllers require SDL 2.24");
        QTRY_COMPARE(input.controllers().size(), 1);
        SDL_JoystickDetachVirtual(pad);
    }
    QVERIFY(QFile::remove(dir.filePath("controller-profiles.json")));
    {
        InputManager input(dir.path());
        const int pad = attachPad("Complete legacy pad", 610);
        QTRY_COMPARE(input.controllers().size(), 1);
        QVERIFY(QFile::exists(dir.filePath("controller-profiles.json")));
        QCOMPARE(confirmToken(input.getControllerMapping()), QString("a"));
        SDL_JoystickDetachVirtual(pad);
    }
}

void UsabilityTest::legacyMappingMigratesToOneProfile() {
    QTemporaryDir dir;
    QVariantMap bindings;
    const QList<QPair<QString, QString>> tokens{{"up","joy_hat_0_up"},{"down","joy_hat_0_down"},
        {"left","joy_hat_0_left"},{"right","joy_hat_0_right"},{"b","joy_button_7"},{"a","joy_button_1"}};
    for (const auto &pair : tokens) bindings[pair.first] = QVariantMap{{"inputToken", pair.second}};
    writeFile(dir.filePath("controller-map.json"), QJsonDocument(QJsonObject::fromVariantMap({{"bindings", bindings}})).toJson());
    InputManager input(dir.path());
    const int a = attachPad("Legacy built-in", 601), b = attachPad("New external", 602);
    if (a < 0 || b < 0) QSKIP("SDL virtual controllers require SDL 2.24");
    QTRY_COMPARE(input.controllers().size(), 2);
    QVERIFY(input.selectController(input.controllers()[0].toMap().value("id").toString()));
    QCOMPARE(confirmToken(input.getControllerMapping()), QString("joy_button_7"));
    QVERIFY(input.selectController(input.controllers()[1].toMap().value("id").toString()));
    QCOMPARE(confirmToken(input.getControllerMapping()), QString("a"));
    SDL_JoystickDetachVirtual(b); SDL_JoystickDetachVirtual(a);
}

void UsabilityTest::setupKeepsOneProfileForBothSdlNames() {
    QTemporaryDir dir;
    InputManager input(dir.path());
    const int pad = attachPad("Xbox One S Controller", 604, "Xbox One Wireless Controller");
    if (pad < 0) QSKIP("SDL virtual controllers require SDL 2.24");
    QTRY_COMPARE(input.controllers().size(), 1);
    const auto saved = input.getControllerMapping().value("profile_id").toString();
    QVERIFY(!saved.isEmpty());
    QVERIFY(input.selectController(input.activeController()));
    QCOMPARE(input.getControllerMapping().value("profile_id").toString(), saved);
    QCOMPARE(input.controllers().first().toMap().value("profile_id").toString(), saved);
    SDL_JoystickDetachVirtual(pad);
    QTRY_VERIFY(input.controllers().isEmpty());

    // Simulate an older installation with an auto-created controller profile
    // and an edited profile saved under the raw joystick name.
    const int raw = attachPad("Xbox One S Controller", 604);
    QVERIFY(raw >= 0);
    QTRY_COMPARE(input.controllers().size(), 1);
    const auto edited = input.getControllerMapping().value("profile_id").toString();
    QVERIFY(edited != saved);
    QVERIFY(input.saveControllerMapping(changedConfirm(input.getControllerMapping(), "joy_button_7")));
    SDL_JoystickDetachVirtual(raw);
    QTRY_VERIFY(input.controllers().isEmpty());
    const int reconnected = attachPad("Xbox One S Controller", 604, "Xbox One Wireless Controller");
    QVERIFY(reconnected >= 0);
    QTRY_COMPARE(input.controllers().size(), 1);
    QCOMPARE(input.getControllerMapping().value("profile_id").toString(), edited);
    QCOMPARE(confirmToken(input.getControllerMapping()), QString("joy_button_7"));
    QVERIFY(input.selectController(input.activeController()));
    QCOMPARE(confirmToken(input.getControllerMapping()), QString("joy_button_7"));
    SDL_JoystickDetachVirtual(reconnected);
}

void UsabilityTest::oldGeneratedMappingsDoNotDoublePress() {
    QTemporaryDir dir;
    writeFile(dir.filePath("input.cfg"),
        "# My custom input\njoy_button_6 select\n"
        "# --- CRT Station controller mapper start ---\n"
        "joy_button_0 select\njoy_hat_0_down down\njoy_axis_1- home\n"
        "# --- CRT Station controller mapper end ---\n"
        "# --- Tater Tube controller mapper start ---\n"
        "a select\ndpdown down\n# --- Tater Tube controller mapper end ---\n");
    InputManager input(dir.path());
    const int pad = attachPad("Bluetooth pad", 605);
    if (pad < 0) QSKIP("SDL virtual controllers require SDL 2.24");
    QTRY_COMPARE(input.controllers().size(), 1);
    QVERIFY(input.selectController(input.activeController()));
    SDL_Joystick *joy = SDL_JoystickOpen(pad); QVERIFY(joy);
    QQuickWindow window; window.resize(640, 480); window.show(); window.requestActivate();
    QTRY_VERIFY(window.isActive());
    KeyRecorder keys; window.installEventFilter(&keys); input.setTargetWindow(&window);
    const auto press = [&](int button) {
        SDL_JoystickSetVirtualButton(joy, button, SDL_PRESSED); QTest::qWait(60);
        SDL_JoystickSetVirtualButton(joy, button, SDL_RELEASED); QTest::qWait(60);
    };
    press(0);
    QCOMPARE(keys.presses.count(Qt::Key_Return), 1);
    SDL_JoystickSetVirtualHat(joy, 0, SDL_HAT_DOWN); QTest::qWait(60);
    SDL_JoystickSetVirtualHat(joy, 0, SDL_HAT_CENTERED); QTest::qWait(60);
    QCOMPARE(keys.presses.count(Qt::Key_Down), 1);
    QSignalSpy home(&input, &InputManager::homeRequested);
    SDL_JoystickSetVirtualAxis(joy, 1, -24000); QTest::qWait(60);
    SDL_JoystickSetVirtualAxis(joy, 1, 0); QTest::qWait(60);
    QCOMPARE(home.count(), 0);
    QCOMPARE(keys.presses.count(Qt::Key_Up), 1);
    keys.presses.clear();
    press(6); // A manual binding outside the generated sections still works.
    QCOMPARE(keys.presses.count(Qt::Key_Return), 1);
    QFile config(dir.filePath("input.cfg"));
    QVERIFY(config.open(QIODevice::ReadOnly));
    const auto exported = config.readAll();
    QVERIFY(exported.contains("# My custom input\njoy_button_6 select\n"));
    QVERIFY(!exported.contains("CRT Station"));
    QCOMPARE(exported.count("Tater Tube controller mapper start"), 1);
    input.setTargetWindow(nullptr);
    SDL_JoystickClose(joy); SDL_JoystickDetachVirtual(pad);
}

void UsabilityTest::remappingAndDeadzoneDeliverOneActionPerPress() {
    QTemporaryDir dir;
    InputManager input(dir.path());
    const int pad = attachPad("Event test pad", 603);
    if (pad < 0) QSKIP("SDL virtual controllers require SDL 2.24");
    QTRY_COMPARE(input.controllers().size(), 1);
    SDL_Joystick *joy = SDL_JoystickOpen(pad); QVERIFY(joy);
    QQuickWindow window; window.resize(640, 480); window.show(); window.requestActivate();
    QTRY_VERIFY(window.isActive());
    KeyRecorder keys; window.installEventFilter(&keys); input.setTargetWindow(&window);
    const auto press = [&](int button) {
        SDL_JoystickSetVirtualButton(joy, button, SDL_PRESSED); QTest::qWait(60);
        SDL_JoystickSetVirtualButton(joy, button, SDL_RELEASED); QTest::qWait(60);
    };
    press(0); QCOMPARE(keys.presses.count(Qt::Key_Return), 1);
    press(2); QCOMPARE(keys.presses.count(Qt::Key_X), 1);
    press(3); QCOMPARE(keys.presses.count(Qt::Key_Y), 1);
    auto mapping = changedConfirm(input.getControllerMapping(), "joy_button_7");
    mapping["menu_deadzone"] = 30;
    QVERIFY(input.saveControllerMapping(mapping));
    keys.presses.clear();
    press(0); QCOMPARE(keys.presses.count(Qt::Key_Return), 0);
    press(2); QCOMPARE(keys.presses.count(Qt::Key_X), 1);
    press(3); QCOMPARE(keys.presses.count(Qt::Key_Y), 1);
    SDL_JoystickSetVirtualHat(joy, 0, SDL_HAT_UP); QTest::qWait(60);
    SDL_JoystickSetVirtualHat(joy, 0, SDL_HAT_CENTERED); QTest::qWait(60);
    QCOMPARE(keys.presses.count(Qt::Key_Up), 1);
    press(7); QCOMPARE(keys.presses.count(Qt::Key_Return), 1);
    keys.presses.clear();
    SDL_JoystickSetVirtualAxis(joy, 0, 5000); QTest::qWait(60);
    QCOMPARE(keys.presses.count(Qt::Key_Right), 0);
    SDL_JoystickSetVirtualAxis(joy, 0, 12000); QTest::qWait(60);
    QCOMPARE(keys.presses.count(Qt::Key_Right), 1);
    SDL_JoystickSetVirtualAxis(joy, 0, 0); QTest::qWait(60);
    // Recording a mapped button uses one SDL positional token, not two events.
    input.beginControllerMapping(); QSignalSpy capture(&input, &InputManager::controllerMappingInput);
    press(0); QCOMPARE(capture.count(), 1);
    QCOMPARE(capture[0][0].toMap().value("inputToken").toString(), QString("a"));
    input.endControllerMapping();
    input.setTargetWindow(nullptr);
    SDL_JoystickClose(joy); SDL_JoystickDetachVirtual(pad);
}

void UsabilityTest::wifiAndBatteryRenderConnectionStates() {
    QQmlEngine engine;
    QQmlComponent component(&engine, QUrl::fromLocalFile(QStringLiteral(TATER_TUBE_TEST_APP_ROOT "/views/Components/BatteryInfo.qml")));
    QVERIFY2(component.isReady(), qPrintable(component.errorString()));
    QScopedPointer<QObject> object(component.create()); QVERIFY(object);
    auto *item = qobject_cast<QQuickItem *>(object.data()); QVERIFY(item);
    QQuickWindow window; window.resize(240,80); window.setColor(QColor("#101010"));
    item->setParentItem(window.contentItem()); item->setX(20); item->setY(20);
    item->setProperty("percent", 70); window.show();
    for (const auto &state : {QString("connected"), QString("connecting"), QString("disconnected")}) {
        item->setProperty("wifiStatus", QVariantMap{{"available", true}, {"connected", state == "connected"},
            {"connecting", state == "connecting"}, {"strength", 80}});
        QTest::qWait(50);
        auto *wifi = item->findChild<QQuickItem *>("wifiInfo"); QVERIFY(wifi && wifi->isVisible());
        if (!qEnvironmentVariable("TATER_UI_TEST_OUTPUT").isEmpty())
            QVERIFY(window.grabWindow().save(qEnvironmentVariable("TATER_UI_TEST_OUTPUT") + "/wifi-" + state + ".png"));
    }
    item->setProperty("percent", -1);
    QVERIFY(item->isVisible()); // Pi can show Wi-Fi without a battery.
    item->setProperty("wifiStatus", QVariantMap{{"available", false}});
    QVERIFY(!item->isVisible());
}

void UsabilityTest::wifiChoosesConnectedWirelessAndNeverEthernet() {
    const QVariantMap ethernet{{"name", "eth0"}, {"wireless", false}, {"up", true}, {"running", true}, {"address", "10.0.0.1"}};
    QVariantMap wireless{{"name", "wlan0"}, {"wireless", true}, {"up", true}, {"running", false}, {"address", ""}, {"strength", 75}};
    QVERIFY(!SystemToolsBackend::summarizeWifi({ethernet}).value("available").toBool());
    auto status = SystemToolsBackend::summarizeWifi({ethernet, wireless});
    QVERIFY(status.value("available").toBool()); QVERIFY(!status.value("connected").toBool());
    wireless["running"] = true;
    QVERIFY(SystemToolsBackend::summarizeWifi({wireless}).value("connecting").toBool());
    wireless["address"] = "10.0.0.2";
    status = SystemToolsBackend::summarizeWifi({wireless, ethernet});
    QVERIFY(status.value("connected").toBool()); QCOMPARE(status.value("strength").toInt(), 75);
    wireless["up"] = false;
    QVERIFY(!SystemToolsBackend::summarizeWifi({wireless}).value("connected").toBool());
}

void UsabilityTest::storageCannotClearDuringGameAndCanRecover() {
    QTemporaryDir dir;
    const QString rom = dir.filePath("rom-cache/files/game.nes"); writeFile(rom, "game");
    RomCache cache(dir.path()); QVERIFY(cache.touch(rom));
    SystemToolsBackend tools(dir.path());
    bool playing = true;
    tools.setGameBusyCheck([&] { return playing; });
    QSignalSpy finished(&tools, &SystemToolsBackend::storageFinished);
    tools.clearDownloads("4 GB"); QCOMPARE(finished.count(), 1); QVERIFY(!finished[0][0].toBool());
    QVERIFY(QFile::exists(rom));
    playing = false;
    tools.clearDownloads("4 GB"); QTRY_COMPARE(finished.count(), 2);
    QVERIFY(finished[1][0].toBool()); QVERIFY(!QFile::exists(rom));
    QCOMPARE(tools.storage().value("count").toInt(), 0);
}

void UsabilityTest::diagnosticsRetryCancelAndValidateTuner() {
    QTemporaryDir dir;
    SystemToolsBackend tools(dir.path());
    QTcpServer server; QVERIFY(server.listen(QHostAddress::LocalHost));
    bool valid = false;
    connect(&server, &QTcpServer::newConnection, this, [&] {
        auto *client = server.nextPendingConnection();
        connect(client, &QTcpSocket::readyRead, client, [&, client] {
            client->readAll();
            const QByteArray body = valid ? "{\"DeviceID\":\"test\",\"BaseURL\":\"http://127.0.0.1\"}" : "<html>wrong device</html>";
            client->write("HTTP/1.1 200 OK\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n" + body);
            client->disconnectFromHost();
        });
        connect(client, &QTcpSocket::disconnected, client, &QObject::deleteLater);
    });
    const QVariantMap settings{{"modules", QVariantMap{{"com.240mp.ota", QVariantMap{
        {"hdhomerun_host", QString("127.0.0.1:%1").arg(server.serverPort())}}}}}};
    const auto tunerStatus = [&] {
        for (const auto &check : tools.checks()) if (check.toMap().value("title") == "HDHomeRun") return check.toMap().value("status").toString();
        return QString();
    };
    tools.runDiagnostics(settings);
    QTRY_COMPARE(tunerStatus(), QString("FAILED"));
    valid = true;
    tools.runDiagnostics(settings);
    QTRY_COMPARE(tunerStatus(), QString("OK"));
    tools.cancelDiagnostics(); QVERIFY(!tools.checking());
    tools.runDiagnostics({}); tools.cancelDiagnostics(); QVERIFY(!tools.checking());
}

void UsabilityTest::screensRenderAtHandheldSizes() {
    QTemporaryDir dir;
    SystemToolsBackend tools(dir.path());
    writeFile(dir.filePath("input.cfg"),
        "# --- CRT Station controller mapper start ---\n"
        "joy_button_0 select\njoy_button_1 back\njoy_hat_0_down down\njoy_hat_0_up up\n"
        "# --- CRT Station controller mapper end ---\n");
    InputManager input(dir.path());
    const int pad = attachPad("Xbox One S Controller", 500, "Xbox One Wireless Controller");
    if (pad >= 0) QTRY_COMPARE(input.controllers().size(), 1);
    SettingsStub settings;
    DeviceSettingsBackend deviceSettings;
    QQmlEngine engine;
    QStringList warnings;
    connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) { for (const auto &e : errors) warnings << e.toString(); });
    engine.rootContext()->setContextProperty("systemToolsBackend", &tools);
    engine.rootContext()->setContextProperty("deviceSettingsBackend", &deviceSettings);
    engine.rootContext()->setContextProperty("inputManager", &input);
    engine.rootContext()->setContextProperty("appCore", &settings);
    engine.rootContext()->setContextProperty("qtQuickEffectsAvailable", false);
    engine.addImportPath(QStringLiteral(TATER_TUBE_TEST_APP_ROOT "/views"));
    QQmlComponent component(&engine);
    component.setData(R"QML(import QtQuick
Item {
    id: root
    width: 640; height: 480
    property bool handheldUi: true
    property bool recoveryScreen: false
    property real sw: width
    property real sh: height
    property real contentLeft: sw * 0.05
    property real contentWidth: sw * 0.9
    property real contentTop: sh * 0.18
    property real headerTop: sh * 0.05
    property real headerLeft: sw * 0.05
    property real menuRowHeight: sh * 0.09
    property color primaryColor: "white"
    property color secondaryColor: "#aaaaaa"
    property color tertiaryColor: "#666666"
    property color surfaceColor: "#101010"
    property color accentColor: "#ff8800"
    property string globalFont: "DejaVu Sans"
    function uiFont(scale) { return sh * scale * 1.3 }
    function loadPage(url, params) { loader.setSource(url, params) }
    property alias pageLoader: loader
    Loader { id: loader; anchors.fill: parent }
}
)QML", QUrl::fromLocalFile(QStringLiteral(TATER_TUBE_TEST_APP_ROOT "/test-wrapper.qml")));
    QVERIFY2(component.isReady(), qPrintable(component.errorString()));
    QScopedPointer<QObject> root(component.create()); QVERIFY(root);
    auto *item = qobject_cast<QQuickItem *>(root.data()); QVERIFY(item);
    QQuickWindow window; window.setColor(QColor("#101010")); item->setParentItem(window.contentItem());
    auto *loader = root->property("pageLoader").value<QObject *>(); QVERIFY(loader);
    input.setTargetWindow(&window);
    for (const QSize size : {QSize(640,480), QSize(1024,768)}) {
        window.resize(size); item->setSize(size); window.show();
        for (const QString &section : {"storage", "guide", "diagnostics", "controller", "device"}) {
            const QUrl url = QUrl::fromLocalFile(QString(TATER_TUBE_TEST_APP_ROOT "/views/") + (section == "controller" ? "ControllerMapper.qml" : section == "device" ? "DeviceSettings.qml" : "SystemTools.qml"));
            QVERIFY(QMetaObject::invokeMethod(root.data(), "loadPage", Q_ARG(QVariant, url),
                Q_ARG(QVariant, (QVariantMap{{"navParams", QVariantMap{{"section", section == "device" ? "home" : section}}},
                    {"navListState", QVariantMap{{"section", section == "device" ? "storage" : section}, {"currentIndex", 0},
                        {"history", QVariantList{QVariantMap{{"section", "home"}, {"index", 0}}}}}}}))));
            QTRY_VERIFY(loader->property("item").value<QObject *>());
            QTest::qWait(100);
            QVERIFY(!window.grabWindow().isNull());
            if (!qEnvironmentVariable("TATER_UI_TEST_OUTPUT").isEmpty())
                QVERIFY(window.grabWindow().save(qEnvironmentVariable("TATER_UI_TEST_OUTPUT") + "/" + section + "-" + QString::number(size.width()) + ".png"));
            if (section == "device") {
                auto *page = loader->property("item").value<QObject *>();
                QCOMPARE(page->property("section").toString(), QString("storage"));
                QSignalSpy navigation(page, SIGNAL(navigateTo(QString,QVariant,QVariant)));
                QVERIFY(navigation.isValid());
                const QVariant row = QVariantMap{{"key", "game_storage"}};
                QVERIFY(QMetaObject::invokeMethod(page, "activate", Q_ARG(QVariant, row)));
                QCOMPARE(navigation.count(), 1);
                QCOMPARE(navigation[0][2].toMap().value("section").toString(), QString("storage"));
                QVERIFY(QMetaObject::invokeMethod(page, "back"));
                QCOMPARE(page->property("section").toString(), QString("home"));
            }
            if (section == "controller") {
                auto *page = loader->property("item").value<QQuickItem *>();
                QVERIFY(page);
                if (pad >= 0) {
                    window.requestActivate();
                    page->forceActiveFocus();
                    QTRY_VERIFY(window.isActive());
                    auto *joy = SDL_JoystickFromInstanceID(SDL_JoystickGetDeviceInstanceID(pad));
                    QVERIFY(joy);
                    const auto tap = [joy](int button) {
                        SDL_JoystickSetVirtualButton(joy, button, SDL_PRESSED); QTest::qWait(55);
                        SDL_JoystickSetVirtualButton(joy, button, SDL_RELEASED); QTest::qWait(55);
                    };
                    const auto dpad = [joy](Uint8 value) {
                        SDL_JoystickSetVirtualHat(joy, 0, value); QTest::qWait(55);
                        SDL_JoystickSetVirtualHat(joy, 0, SDL_HAT_CENTERED); QTest::qWait(55);
                    };
                    dpad(SDL_HAT_DOWN);
                    dpad(SDL_HAT_DOWN);
                    tap(0);
                    QCOMPARE(page->property("mode").toString(), "edit");
                    QCOMPARE(page->property("captureKey").toString(), "");
                    tap(0);
                    QCOMPARE(page->property("captureKey").toString(), "up");
                    dpad(SDL_HAT_UP);
                    QCOMPARE(page->property("captureKey").toString(), "");
                    QCOMPARE(page->property("mode").toString(), "edit");
                    dpad(SDL_HAT_UP);
                    tap(0);
                    QCOMPARE(page->property("mode").toString(), "preview");
                    tap(1);
                    QCOMPARE(page->property("mode").toString(), "home");
                }
                for (const QString &mode : {"edit", "test", "preview", "home"}) {
                    QVERIFY(QMetaObject::invokeMethod(page, "setMode", Q_ARG(QVariant, mode)));
                    QTest::qWait(20);
                }
            }
            loader->setProperty("source", QUrl());
        }
    }
    QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
    if (pad >= 0) SDL_JoystickDetachVirtual(pad);
}

QTEST_MAIN(UsabilityTest)
#include "UsabilityTest.moc"
