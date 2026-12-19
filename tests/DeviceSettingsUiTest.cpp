#include <QtTest>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickWindow>
#include <QQuickItem>
#include <QTemporaryDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QDir>
#include <QSignalSpy>
#include <QScopeGuard>
#include <memory>
#include "platform/DeviceSettingsBackend.h"
#include "platform/FramebufferSession.h"

class DeviceSettingsUiTest : public QObject {
    Q_OBJECT
private slots:
    void handheldVolume();

    void displayStatePausesAnimationsDuringDimAndSleep() {
        QTemporaryDir temporary;
        const auto write = [](const QString &path) {
            QVERIFY(QDir().mkpath(QFileInfo(path).absolutePath()));
            QFile file(path); QVERIFY(file.open(QIODevice::WriteOnly)); file.write("1");
        };
        const QString helper = temporary.filePath("helper");
        write(helper);
        const auto previous = qgetenv("TATER_TUBE_DEVICE_HELPER");
        const auto restore = qScopeGuard([previous] {
            if (previous.isNull()) qunsetenv("TATER_TUBE_DEVICE_HELPER");
            else qputenv("TATER_TUBE_DEVICE_HELPER", previous);
        });
        qputenv("TATER_TUBE_DEVICE_HELPER", helper.toUtf8());
        const auto create = [&]() {
            return std::make_unique<DeviceSettingsBackend>(nullptr,
                temporary.filePath("leds"), temporary.filePath("blank"), temporary.path());
        };
        const auto backend = create();
        QSignalSpy sleep(backend.get(), &DeviceSettingsBackend::systemSuspendChanged);
        QVERIFY(backend->displayActive());
        write(temporary.filePath("run/muos/is_idle"));
        QTRY_VERIFY_WITH_TIMEOUT(!backend->displayActive(), 3000);
        backend->noteActivity();
        QVERIFY(backend->displayActive());
        QCOMPARE(sleep.count(), 0);
        QVERIFY(QFile::remove(temporary.filePath("run/muos/is_idle")));
        write(temporary.filePath("blank"));
        QTRY_VERIFY_WITH_TIMEOUT(!backend->displayActive(), 3000);
        QVERIFY(backend->systemSuspended());
        QCOMPARE(sleep.count(), 1);
        QVERIFY(sleep.takeFirst().at(0).toBool());
        backend->noteActivity();
        QVERIFY(!backend->displayActive());
        QVERIFY(QFile::remove(temporary.filePath("blank")));
        QTRY_VERIFY_WITH_TIMEOUT(backend->displayActive(), 3000);
        QVERIFY(!backend->systemSuspended());
        QCOMPARE(sleep.count(), 1);
        QVERIFY(!sleep.takeFirst().at(0).toBool());
        // If Qt was frozen for the whole sleep cycle, only the new token remains.
        write(temporary.filePath("run/muos/input_resume"));
        QTRY_COMPARE_WITH_TIMEOUT(sleep.count(), 1, 3000);
        QVERIFY(!sleep.takeFirst().at(0).toBool());
        write(temporary.filePath("run/muos/is_idle"));
        QTRY_VERIFY_WITH_TIMEOUT(!backend->displayActive(), 3000);
        QCOMPARE(sleep.count(), 0);
        QVERIFY(!create()->displayActive());
    }
    void restoresIdleGovernorOnInputAndWakeWithoutWakingPhysicalSleep() {
        QTemporaryDir temporary;
        const auto write = [](const QString &path, const QByteArray &data) {
            QVERIFY(QDir().mkpath(QFileInfo(path).absolutePath()));
            QFile file(path); QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate)); file.write(data);
        };
        const auto read = [](const QString &path) {
            QFile file(path); return file.open(QIODevice::ReadOnly) ? file.readAll().trimmed() : QByteArray();
        };
        const QString governor = "sys/devices/system/cpu/cpu0/cpufreq/scaling_governor";
        write(temporary.filePath(governor), "powersave");
        write(temporary.filePath("sys/devices/system/cpu/cpu0/cpufreq/scaling_available_governors"), "powersave schedutil performance");
        write(temporary.filePath("opt/muos/device/config/cpu/governor"), "/" + governor.toUtf8());
        write(temporary.filePath("opt/muos/device/config/cpu/default"), "schedutil");
        write(temporary.filePath("run/muos/wake_cpu_gov"), "schedutil");
        write(temporary.filePath("run/muos/is_idle"), "");
        write(temporary.filePath("run/muos/input_resume"), "100");
        write(temporary.filePath("helper.py"), "");
        const auto previous = qgetenv("TATER_TUBE_DEVICE_HELPER");
        const auto restore = qScopeGuard([previous] {
            if (previous.isNull()) qunsetenv("TATER_TUBE_DEVICE_HELPER");
            else qputenv("TATER_TUBE_DEVICE_HELPER", previous);
        });
        qputenv("TATER_TUBE_DEVICE_HELPER", temporary.filePath("helper.py").toUtf8());
        DeviceSettingsBackend backend(nullptr, temporary.filePath("leds"), temporary.filePath("blank"), temporary.path());
        backend.noteActivity();
        QCOMPARE(read(temporary.filePath(governor)), QByteArray("schedutil"));
        QVERIFY(!read(temporary.filePath("run/muos/input_activity")).isEmpty());
        write(temporary.filePath(governor), "powersave");
        write(temporary.filePath("blank"), "");
        write(temporary.filePath("run/muos/input_resume"), "200");
        QTest::qWait(2200);
        QCOMPARE(read(temporary.filePath(governor)), QByteArray("powersave"));
        QVERIFY(QFile::remove(temporary.filePath("blank")));
        // The resume token arrived while blank. It must still be handled
        // once the panel returns, even if the saved governor is stale.
        write(temporary.filePath("run/muos/wake_cpu_gov"), "powersave");
        QTRY_COMPARE_WITH_TIMEOUT(read(temporary.filePath(governor)), QByteArray("schedutil"), 3000);

        // RG40XX H: the native daemon has already cleared the idle flags
        // and consumed the wake policy, leaving the CPU at its minimum.
        QVERIFY(QFile::remove(temporary.filePath("run/muos/is_idle")));
        QVERIFY(QFile::remove(temporary.filePath("run/muos/wake_cpu_gov")));
        write(temporary.filePath(governor), "powersave");
        DeviceSettingsBackend awake(nullptr, temporary.filePath("leds"), temporary.filePath("blank"), temporary.path());
        awake.noteActivity();
        QCOMPARE(read(temporary.filePath(governor)), QByteArray("schedutil"));
        write(temporary.filePath(governor), "performance");
        DeviceSettingsBackend alreadyActive(nullptr, temporary.filePath("leds"), temporary.filePath("blank"), temporary.path());
        alreadyActive.noteActivity();
        QCOMPARE(read(temporary.filePath(governor)), QByteArray("performance"));
    }

    void themeLightingOtherBackends_data() {
        QTest::addColumn<QString>("board");
        QTest::addColumn<QString>("node");
        QTest::newRow("RG40XX H") << QString("rg40xx-h") << QString("dev/ttyS5");
        QTest::newRow("RG40XX V") << QString("rg40xx-v") << QString("dev/ttyS5");
        QTest::newRow("RGCUBEXX") << QString("rgcubexx-h") << QString("dev/ttyS5");
        QTest::newRow("RG Vita Pro") << QString("rg-vita-pro")
            << QString("sys/devices/platform/singleadc-joypad/led_set");
    }

    void themeLightingOtherBackends() {
        QFETCH(QString, board);
        QFETCH(QString, node);
        QTemporaryDir temporary;
        const auto write = [](const QString &path, const QByteArray &data) {
            QVERIFY(QDir().mkpath(QFileInfo(path).absolutePath()));
            QFile file(path); QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate)); file.write(data);
        };
        write(temporary.filePath("opt/muos/device/config/led/rgb"), "1");
        write(temporary.filePath("opt/muos/device/config/board/name"), board.toUtf8());
        write(temporary.filePath(node), "");
        const QString helper = temporary.filePath("helper.py");
        write(helper, R"PY(import json,sys
from pathlib import Path
request=json.load(sys.stdin)
with (Path(__file__).parent/'calls').open('a') as f:f.write(json.dumps(request)+'\n')
print(json.dumps({'ok':True}))
)PY");
        const auto previous = qgetenv("TATER_TUBE_DEVICE_HELPER");
        const auto restore = qScopeGuard([previous] {
            if (previous.isNull()) qunsetenv("TATER_TUBE_DEVICE_HELPER");
            else qputenv("TATER_TUBE_DEVICE_HELPER", previous);
        });
        qputenv("TATER_TUBE_DEVICE_HELPER", helper.toUtf8());
        DeviceSettingsBackend backend(nullptr, temporary.filePath("sys/class/led_anim"),
            temporary.filePath("tmp/mux_blank"), temporary.path());
        QCOMPARE(backend.property("boardName").toString(), board);
        QVERIFY(backend.themeLightingAvailable());
        QVERIFY(backend.setThemeLighting("#00E5FF", true, 30));
        const auto read = [](const QString &path) {
            QFile file(path); return file.open(QIODevice::ReadOnly) ? file.readAll().trimmed() : QByteArray();
        };
        QTRY_VERIFY(read(temporary.filePath("calls")).contains("#00E5FF"));
        // Returning from an external player/game must restore the same theme,
        // even if its color has not changed in the meantime.
        QVERIFY(backend.setThemeLighting("#00E5FF", true, 30));
        QTRY_COMPARE(read(temporary.filePath("calls")).count('\n'), 1);
        // A kernel sleep can hide the entire blank period from the event loop.
        // The native recent-wake marker must still reapply the theme once.
        write(temporary.filePath("run/muos/recent_wake"), "1");
        QTRY_COMPARE_WITH_TIMEOUT(read(temporary.filePath("calls")).count('\n'), 2, 3500);
        if (board == "rg40xx-h") {
            // The two-minute display dim is independent of kernel suspend.
            // The serial controller has no color readback or recent_wake event.
            write(temporary.filePath("run/muos/is_idle"), "");
            write(temporary.filePath("run/muos/idle_state"), "1");
            QTest::qWait(2300);
            QCOMPARE(read(temporary.filePath("calls")).count('\n'), 2);
            write(temporary.filePath("run/muos/idle_state"), "0");
            QVERIFY(QFile::remove(temporary.filePath("run/muos/is_idle")));
            QTRY_COMPARE_WITH_TIMEOUT(read(temporary.filePath("calls")).count('\n'), 3, 3000);
            QVERIFY(read(temporary.filePath("calls")).split('\n').last().contains("#00E5FF"));
        }
        write(temporary.filePath("opt/muos/device/config/led/rgb"), "0");
        QVERIFY(!backend.themeLightingAvailable());
        write(temporary.filePath("opt/muos/device/config/led/rgb"), "1");
        QVERIFY(QFile::remove(temporary.filePath(node)));
        QVERIFY(!backend.themeLightingAvailable());
    }

    void musicPulse_data() {
        QTest::addColumn<QString>("board");
        QTest::addColumn<QByteArray>("driver");
        for (const auto *board : {"tui-brick", "tui-brick-pro", "tui-spoon"})
            QTest::newRow(board) << QString(board) << QByteArray("sysfs");
        for (const auto *board : {"rg40xx-h", "rg40xx-v", "rgcubexx-h"})
            QTest::newRow(board) << QString(board) << QByteArray("serial");
        QTest::newRow("rg-vita-pro") << QString("rg-vita-pro") << QByteArray("joypad");
    }

    void musicPulse() {
        QFETCH(QString, board);
        QFETCH(QByteArray, driver);
        QTemporaryDir temporary;
        const auto write = [&](const QString &path, const QByteArray &data) {
            QFile file(temporary.filePath(path));
            QVERIFY(QDir().mkpath(QFileInfo(file).absolutePath()));
            QVERIFY(file.open(QIODevice::WriteOnly));
            QCOMPARE(file.write(data), data.size());
        };
        const auto read = [&](const QString &path) {
            QFile file(temporary.filePath(path));
            return file.open(QIODevice::ReadOnly) ? file.readAll().trimmed() : QByteArray();
        };
        write("opt/muos/device/config/led/rgb", "1");
        write("opt/muos/device/config/board/name", board.toUtf8());
        QVERIFY(QDir().mkpath(temporary.filePath("run/muos")));
        if (driver == "sysfs") {
            write("leds/max_scale", "17");
            write("leds/effect_rgb_hex_m", "FF4A00");
        } else if (driver == "serial") write("dev/ttyS5", "");
        else write("sys/devices/platform/singleadc-joypad/led_set", "");
        write("helper.py", R"PY(import json,sys
from pathlib import Path
params=json.load(sys.stdin)['params']
with (Path(__file__).parent/'steady').open('a') as f:
    print(params['color'],params['brightness'] if params['enabled'] else 0,file=f)
)PY");
        const QString native = "opt/muos/frontend/murgb";
        write(native, R"SH(#!/bin/sh
echo "$@" >> "$0.calls"
if test -f "$0.fail"; then exit 1; fi
)SH");
        QVERIFY(QFile::setPermissions(temporary.filePath(native), QFileDevice::ReadOwner | QFileDevice::ExeOwner));
        const auto previous = qgetenv("TATER_TUBE_DEVICE_HELPER");
        const auto restore = qScopeGuard([previous] {
            if (previous.isNull()) qunsetenv("TATER_TUBE_DEVICE_HELPER");
            else qputenv("TATER_TUBE_DEVICE_HELPER", previous);
        });
        qputenv("TATER_TUBE_DEVICE_HELPER", temporary.filePath("helper.py").toUtf8());
        DeviceSettingsBackend backend(nullptr, temporary.filePath("leds"), temporary.filePath("blank"), temporary.path());
        const auto calls = [&]() { return read(native + ".calls"); };
        const QByteArray prefix = "-b " + driver + " 1 ";
        const QByteArray rgb = driver == "serial" ? " 255 74 0 255 74 0" : " 255 74 0";
        QVERIFY(backend.setThemeLighting("#FF4A00", false, 30));
        backend.setMusicLevel(1);
        QTRY_COMPARE(calls(), prefix + "0" + rgb);
        QVERIFY(backend.setThemeLighting("#FF4A00", true, 0));
        backend.setMusicLevel(1);
        QTRY_COMPARE(calls().count('\n'), 1);
        QVERIFY(calls().endsWith(prefix + "0" + rgb));

        QVERIFY(backend.setThemeLighting("#FF4A00", true, 30));
        QTRY_VERIFY(calls().endsWith(prefix + "76" + rgb));
        backend.setMusicLevel(0.5);
        QTRY_VERIFY(calls().endsWith(prefix + "17" + rgb));
        for (int i = 0; i < 40; ++i) backend.setMusicLevel(1);
        QTRY_VERIFY(calls().endsWith(prefix + "76" + rgb));
        QCOMPARE(calls().count('\n'), 4);
        QVERIFY(!backend.busy());
        backend.stopMusicPulse();
        QTRY_COMPARE(calls().count('\n'), 5);
        QVERIFY(read("steady").isEmpty());
        const auto stopped = calls();
        write("run/muos/is_idle", "1");
        backend.setMusicLevel(1);
        QTest::qWait(160);
        QCOMPARE(calls(), stopped);
        // The first button press requests DISPLAY_ACTIVE. muOS then removes
        // the idle marker, even on filesystems that coalesce short events.
        backend.noteActivity();
        QVERIFY(QFile::remove(temporary.filePath("run/muos/is_idle")));
        // A dim/wake event should restore the theme before the 2s poll.
        QTRY_VERIFY_WITH_TIMEOUT(calls() != stopped, 800);
        QVERIFY(calls().endsWith(prefix + "76" + rgb));
        const auto awake = calls();
        backend.setMusicLevel(1);
        QTRY_VERIFY(calls() != awake);
        QVERIFY(backend.setThemeLighting("#FF4A00", false, 30));
        backend.setMusicLevel(1);
        QTRY_VERIFY(calls().endsWith(prefix + "0" + rgb));
        QVERIFY(read("steady").isEmpty());

        if (board == "rg40xx-h") {
            QVERIFY(backend.setThemeLighting("#FF4A00", true, 30));
            QTRY_VERIFY(calls().endsWith(prefix + "76" + rgb));
            const auto before = calls();
            backend.setMusicLevel(.8);
            QTRY_VERIFY(calls() != before);
            QTRY_VERIFY_WITH_TIMEOUT(calls().endsWith(prefix + "76" + rgb), 1700); // no more samples
            write(native + ".fail", "1");
            const auto count = calls().count('\n');
            backend.setMusicLevel(1);
            QTRY_COMPARE(calls().count('\n'), count + 1);
            QTRY_COMPARE(read("steady"), QByteArray("#FF4A00 30"));
            for (int i = 0; i < 6; ++i) {
                backend.setMusicLevel(.6 + i * .05);
                QTest::qWait(80);
            }
            QCOMPARE(calls().count('\n'), count + 1);
        }
    }

    void themeLightingCoalescesChangesWithoutBlockingSettingsAndRestoresAfterSleep() {
        QTemporaryDir temporary;
        QVERIFY(QDir().mkpath(temporary.filePath("leds")));
        const auto write = [](const QString &path, const QByteArray &data) {
            QFile f(path); QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate)); f.write(data);
        };
        write(temporary.filePath("leds/max_scale"), "0");
        write(temporary.filePath("leds/effect_rgb_hex_m"), "000000 ");
        QVERIFY(QDir().mkpath(temporary.filePath("opt/muos/device/config/led")));
        QVERIFY(QDir().mkpath(temporary.filePath("opt/muos/device/config/board")));
        write(temporary.filePath("opt/muos/device/config/led/rgb"), "1");
        write(temporary.filePath("opt/muos/device/config/board/name"), "tui-brick-pro");
        const QString helper = temporary.filePath("helper.py");
        write(helper, R"PY(import json,sys,time
from pathlib import Path
root=Path(__file__).parent
request=json.load(sys.stdin)
if request['operation']=='theme_lighting':
    params=request['params']
    with (root/'lighting-calls').open('a') as f:f.write(json.dumps(params)+'\n')
    level=params['brightness']*255//100 if params['enabled'] else 0
    (root/'leds/max_scale').write_text(str(level*60//255))
    (root/'leds/effect_rgb_hex_m').write_text(params['color'][1:]+' ')
else:time.sleep(0.4)
print(json.dumps({'ok':True}))
)PY");
        const auto previous = qgetenv("TATER_TUBE_DEVICE_HELPER");
        const auto restore = qScopeGuard([previous] {
            if (previous.isNull()) qunsetenv("TATER_TUBE_DEVICE_HELPER");
            else qputenv("TATER_TUBE_DEVICE_HELPER", previous);
        });
        qputenv("TATER_TUBE_DEVICE_HELPER", helper.toUtf8());
        DeviceSettingsBackend backend(nullptr, temporary.filePath("leds"), temporary.filePath("blank"), temporary.path());
        QCOMPARE(backend.property("boardName").toString(), QStringLiteral("tui-brick-pro"));
        QVERIFY(backend.themeLightingAvailable());
        QVERIFY(!backend.setThemeLighting("not a color", true, 30));
        QVERIFY(!backend.setThemeLighting("#FF4A00", true, 101));
        QVERIFY(backend.request("status"));
        QVERIFY(backend.busy());
        QVERIFY(backend.setThemeLighting("#FF4A00", true, 30));
        QVERIFY(backend.setThemeLighting("#00E5FF", true, 30));
        const auto read = [](const QString &path) {
            QFile f(path); return f.open(QIODevice::ReadOnly) ? f.readAll().trimmed() : QByteArray();
        };
        QTRY_COMPARE(read(temporary.filePath("leds/effect_rgb_hex_m")), QByteArray("00E5FF"));
        QTRY_VERIFY(!backend.busy());
        QCOMPARE(read(temporary.filePath("lighting-calls")).count('\n'), 0); // one coalesced update
        write(temporary.filePath("blank"), "");
        write(temporary.filePath("leds/max_scale"), "0");
        QTest::qWait(2200);
        QCOMPARE(read(temporary.filePath("leds/max_scale")), QByteArray("0"));
        QVERIFY(QFile::remove(temporary.filePath("blank")));
        QTRY_COMPARE_WITH_TIMEOUT(read(temporary.filePath("leds/max_scale")), QByteArray("17"), 3500);
        QVERIFY(backend.setThemeLighting("#00E5FF", false, 30));
        QTRY_COMPARE(read(temporary.filePath("leds/max_scale")), QByteArray("0"));
    }

    void drmSessionRestoresWindowsWithoutRequiringFbdev() {
#ifdef Q_OS_LINUX
        const QByteArray previous = qgetenv("TATER_TUBE_DRM_HANDOFF");
        const auto restoreEnv = qScopeGuard([previous]() {
            if (previous.isNull()) qunsetenv("TATER_TUBE_DRM_HANDOFF");
            else qputenv("TATER_TUBE_DRM_HANDOFF", previous);
        });
        qputenv("TATER_TUBE_DRM_HANDOFF", "1");
        QQuickWindow window;
        window.show();
        QTRY_VERIFY(window.isVisible());
        FramebufferSession session;
        QVERIFY(session.begin());
        QVERIFY(session.active());
        QVERIFY(!window.isVisible());
        session.restore();
        QVERIFY(!session.active());
        QVERIFY(window.isVisible());
        session.restore(); // Repeated cleanup must preserve the restored UI.
        QVERIFY(window.isVisible());
#endif
    }
    void batteryFilesHandleMissingAndInvalidValues() {
        QTemporaryDir temporary;
        const QString capacity = temporary.filePath("capacity");
        const QString charger = temporary.filePath("charger");
        QCOMPARE(DeviceSettingsBackend::readBatteryInfo(capacity, charger).value("percent").toInt(), -1);
        QFile file(capacity); QVERIFY(file.open(QIODevice::WriteOnly)); file.write("55\n"); file.close();
        QFile power(charger); QVERIFY(power.open(QIODevice::WriteOnly)); power.write("1\n"); power.close();
        auto result = DeviceSettingsBackend::readBatteryInfo(capacity, charger);
        QCOMPARE(result.value("percent").toInt(), 55); QVERIFY(result.value("charging").toBool());
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate)); file.write("200\n"); file.close();
        QCOMPARE(DeviceSettingsBackend::readBatteryInfo(capacity, charger).value("percent").toInt(), -1);
    }

    void setupScreenLoadsWithoutAppModules() {
        DeviceSettingsBackend backend;
        QQmlApplicationEngine engine;
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors) warnings << error.toString();
        });
        engine.rootContext()->setContextProperty("deviceSettingsBackend", &backend);
        engine.addImportPath(QStringLiteral(TATER_TUBE_TEST_APP_ROOT "/views"));
        engine.load(QUrl::fromLocalFile(QStringLiteral(TATER_TUBE_TEST_APP_ROOT "/views/Setup.qml")));
        QVERIFY2(!engine.rootObjects().isEmpty(), qPrintable(warnings.join('\n')));
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window); QTRY_VERIFY(window->isVisible());
        QTest::qWait(50);
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
    }

    void updateScreenShowsUpdateStateWithoutLoadingAppModules() {
        QTemporaryDir temporary;
        const QString statePath = temporary.filePath("update-state.json");
        QFile state(statePath); QVERIFY(state.open(QIODevice::WriteOnly));
        state.write(R"({"title":"TATER UPDATE","message":"INSTALLING UPDATE","detail":"Keep power connected","percent":87})");
        state.close();
        const QByteArray previous = qgetenv("TATER_TUBE_SETUP_STATE");
        const bool wasSet = qEnvironmentVariableIsSet("TATER_TUBE_SETUP_STATE");
        const auto restore = qScopeGuard([&]() {
            if (wasSet) qputenv("TATER_TUBE_SETUP_STATE", previous); else qunsetenv("TATER_TUBE_SETUP_STATE");
        });
        qputenv("TATER_TUBE_SETUP_STATE", statePath.toUtf8());
        DeviceSettingsBackend backend;
        QQmlApplicationEngine engine;
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors) warnings << error.toString();
        });
        engine.rootContext()->setContextProperty("deviceSettingsBackend", &backend);
        engine.addImportPath(QStringLiteral(TATER_TUBE_TEST_APP_ROOT "/views"));
        engine.load(QUrl::fromLocalFile(QStringLiteral(TATER_TUBE_TEST_APP_ROOT "/views/Setup.qml")));
        QVERIFY2(!engine.rootObjects().isEmpty(), qPrintable(warnings.join('\n')));
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        QTRY_VERIFY(window->property("updating").toBool());
        QCOMPARE(backend.setupState().value("percent").toInt(), 87);
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
    }

    void recoveryAndCoreSettings() {
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        const QString helper = temporary.filePath("helper.py");
        QFile file(helper);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(R"PY(import json,sys
request=json.load(sys.stdin)
print(json.dumps({'ok':True,'available':True,'wifi':{'ssid':'Test network','address':'10.0.0.2','boot':True,'profiles':[]},'bluetooth':{'powered':True,'available':True},'brightness':50,'volume':45,'idle_display':120,'idle_sleep':0,'idle_mute':True,'ssh_enabled':True,'ssh_port':22,'timezone':'America/Chicago','clock':'2026-12-12 12:30','battery':{'percent':80,'charging':True},'storage':[{'title':'System card','mounted':True,'free':1073741824,'total':2147483648}]}))
)PY");
        file.close();
        qputenv("TATER_TUBE_DEVICE_HELPER", helper.toUtf8());
        qputenv("TATER_TUBE_SESSION_ACTION", temporary.filePath("action").toUtf8());
        DeviceSettingsBackend backend;
        QQmlApplicationEngine engine;
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors) warnings << error.toString();
        });
        engine.rootContext()->setContextProperty("deviceSettingsBackend", &backend);
        engine.addImportPath(QStringLiteral(TATER_TUBE_TEST_APP_ROOT "/views"));
        engine.load(QUrl::fromLocalFile(QStringLiteral(TATER_TUBE_TEST_APP_ROOT "/views/Recovery.qml")));
        QVERIFY2(!engine.rootObjects().isEmpty(), qPrintable(warnings.join('\n')));
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        QTRY_VERIFY(window->isVisible());
        window->requestActivate();
        QTRY_VERIFY(window->activeFocusItem());
        QTest::keyClick(window, Qt::Key_Down);
        QTest::keyClick(window, Qt::Key_Return);
        QCOMPARE(window->findChild<QObject *>("recoveryChoices")->property("currentIndex").toInt(), 1);
        QPointer<QObject> page;
        QTRY_VERIFY((page = window->findChild<QObject *>("deviceSettingsPage")));
        QTRY_VERIFY(!backend.busy());
        QVERIFY(backend.state().value("available").toBool());
        for (const QString &section : {"home", "wifi", "bluetooth", "display", "sound", "power", "time", "storage", "ssh"}) {
            page->setProperty("section", section);
            QVERIFY(QMetaObject::invokeMethod(page, "rebuild"));
            QTest::qWait(30);
            if (!qEnvironmentVariableIsEmpty("TATER_UI_TEST_OUTPUT"))
                QVERIFY(window->grabWindow().save(qEnvironmentVariable("TATER_UI_TEST_OUTPUT") + "/settings-" + section + ".png"));
        }
        QVariant row = QVariantMap{{"key", "wifi_hidden"}};
        QVERIFY(QMetaObject::invokeMethod(page, "activate", Q_ARG(QVariant, row)));
        QTest::qWait(50);
        auto *focus = window->activeFocusItem();
        QVERIFY(focus);
        QCOMPARE(focus->property("prompt").toString(), QStringLiteral("WI-FI NETWORK NAME"));
        QTest::keyClick(window, Qt::Key_Escape);
        QTest::qWait(30);
        QVERIFY(!focus->property("visible").toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(page.isNull());
        // Power actions still require confirmation, initially Cancel.
        for (int i = 0; i < 2; ++i) QTest::keyClick(window, Qt::Key_Down);
        QTest::keyClick(window, Qt::Key_Return);
        QCOMPARE(window->property("pendingAction").toString(), QStringLiteral("shutdown"));
        QCOMPARE(window->property("confirmationChoice").toInt(), 0);
        QTest::keyClick(window, Qt::Key_Return);
        QVERIFY(window->property("pendingAction").toString().isEmpty());
        QVERIFY(!QFile::exists(temporary.filePath("action")));
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        qunsetenv("TATER_TUBE_DEVICE_HELPER");
        qunsetenv("TATER_TUBE_SESSION_ACTION");
    }
    void firstRunRequiresWifiAndAllowsRetryBeforeContinuing() {
        QTemporaryDir temporary;
        const QString helper = temporary.filePath("helper.py");
        QFile file(helper); QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(R"PY(import json,sys
from pathlib import Path
r=json.load(sys.stdin);base=Path(__file__).parent
connected=base/'connected';attempt=base/'attempt'
op=r['operation'];result={'ok':True}
if op=='status':
 result.update(available=True,wifi={'ssid':'Open Test' if connected.exists() else '', 'address':'10.0.0.2' if connected.exists() else '', 'profiles':[]})
elif op=='wifi_scan': result['networks']=[{'ssid':'Open Test','profile':'saved'}]
elif op=='wifi_connect':
 if not attempt.exists():
  assert r['params']=={'profile':'saved'}
  attempt.touch();result={'ok':False,'message':'Connection failed. Try again.'}
 else:
  assert r['params']=={'ssid':'Open Test','password':'changed-password'}
  connected.touch()
elif op=='wifi_setup_complete': result={'ok':connected.exists(),'completed':connected.exists()}
print(json.dumps(result))
)PY");
        file.close();
        qputenv("TATER_TUBE_DEVICE_HELPER", helper.toUtf8());
        qunsetenv("TATER_TUBE_SESSION_ACTION");
        DeviceSettingsBackend backend;
        QQmlApplicationEngine engine;
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors) warnings << error.toString();
        });
        engine.rootContext()->setContextProperty("deviceSettingsBackend", &backend);
        engine.addImportPath(QStringLiteral(TATER_TUBE_TEST_APP_ROOT "/views"));
        engine.load(QUrl::fromLocalFile(QStringLiteral(TATER_TUBE_TEST_APP_ROOT "/views/FirstRun.qml")));
        QVERIFY2(!engine.rootObjects().isEmpty(), qPrintable(warnings.join('\n')));
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        QSignalSpy finished(window, SIGNAL(setupFinished()));
        auto *page = window->findChild<QObject *>("deviceSettingsPage");
        QVERIFY(page);
        QTRY_VERIFY(!backend.busy());
        window->requestActivate();
        QTRY_VERIFY(window->activeFocusItem());
        QTest::keyClick(window, Qt::Key_Escape);
        QVERIFY(page->property("message").toString().contains("CONNECT TO WI-FI"));
        QCOMPARE(finished.count(), 0);
        QTest::keyClick(window, Qt::Key_Return); // Find Networks
        QTRY_COMPARE(page->property("section").toString(), QStringLiteral("wifi_scan"));
        QTRY_VERIFY(!backend.busy());
        for (int attempt = 0; attempt < 2; ++attempt) {
            QTest::keyClick(window, Qt::Key_Return); // Open Test
            QTRY_VERIFY(window->activeFocusItem()->property("password").toBool());
            if (attempt == 1) {
                auto *target = window->activeFocusItem()->property("target").value<QObject *>();
                QVERIFY(target);
                target->setProperty("text", QStringLiteral("changed-password"));
            }
            // First reuse the saved password, then correct it on retry.
            for (int i = 0; i < 5; ++i) QTest::keyClick(window, Qt::Key_Down);
            for (int i = 0; i < 4; ++i) QTest::keyClick(window, Qt::Key_Right);
            QTest::keyClick(window, Qt::Key_Return);
            if (attempt == 0) {
                QTRY_VERIFY(page->property("message").toString().contains("Try again"));
                QCOMPARE(finished.count(), 0);
            }
        }
        QTRY_COMPARE(page->property("section").toString(), QStringLiteral("wifi"));
        QTRY_COMPARE(backend.state().value("wifi").toMap().value("address").toString(), QStringLiteral("10.0.0.2"));
        QTRY_VERIFY(!backend.busy());
        QTest::keyClick(window, Qt::Key_Return); // Continue to Tater
        QTRY_COMPARE(finished.count(), 1);
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        qunsetenv("TATER_TUBE_DEVICE_HELPER");
    }
};

void DeviceSettingsUiTest::handheldVolume() {
    QTemporaryDir tmp;
    const auto volume = tmp.filePath("opt/muos/config/settings/general/volume");
    QVERIFY(QDir().mkpath(QFileInfo(volume).absolutePath()));
    const auto save = [](const QString &path, const QByteArray &data) {
        QSaveFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write(data), data.size());
        QVERIFY(file.commit());
    };
    save(volume, "24");
    const auto old = qgetenv("TATER_TUBE_DEVICE_HELPER");
    const auto restore = qScopeGuard([old] {
        if (old.isNull()) qunsetenv("TATER_TUBE_DEVICE_HELPER");
        else qputenv("TATER_TUBE_DEVICE_HELPER", old);
    });
    qputenv("TATER_TUBE_DEVICE_HELPER", tmp.filePath("helper").toUtf8());
    save(tmp.filePath("helper"), "stub");
    DeviceSettingsBackend backend(nullptr, tmp.filePath("leds"), tmp.filePath("blank"), tmp.path());
    QSignalSpy changes(&backend, &DeviceSettingsBackend::deviceVolumeAdjusted);
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty("deviceSettingsBackend", &backend);
    engine.addImportPath(QStringLiteral(TATER_TUBE_TEST_APP_ROOT "/views"));
    engine.loadData(R"QML(
        import QtQuick
        import QtQuick.Window
        import Components
        Window {
            width: 640; height: 480; color: "#0f0f14"; visible: true
            property bool video: false
            property bool audio: false
            property string message: ""
            property string payload: ""
            QtObject {
                id: playback
                property bool running: video || audio
                function isAudioOnly() { return audio }
                function sendScriptMessage(name, arg) { message = name; payload = arg }
            }
            VolumeMeter { objectName: "meter"; backend: deviceSettingsBackend; player: playback }
        }
    )QML");
    QVERIFY(!engine.rootObjects().isEmpty());
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    QVERIFY(window);
    auto *meter = window->findChild<QQuickItem *>("meter");
    QVERIFY(meter);
    const auto output = qEnvironmentVariable("TATER_UI_TEST_OUTPUT");
    const auto snapshot = [&](const QString &name) {
        if (output.isEmpty()) return;
        QTest::qWait(80);
        QVERIFY(window->grabWindow().save(output + "/volume-" + name + ".png"));
    };
    save(QFileInfo(volume).dir().filePath("brightness"), "90");
    QTest::qWait(90);
    QCOMPARE(changes.size(), 0);
    QVERIFY(!meter->isVisible());
    save(volume, "32\n");
    QTRY_COMPARE(changes.size(), 1);
    QTRY_VERIFY(meter->isVisible());
    QCOMPARE(meter->property("level").toInt(), 32);
    QVERIFY(!meter->hasActiveFocus());
    snapshot("32");
    save(volume, "bad");
    QTest::qWait(80);
    QCOMPARE(changes.size(), 1);
    save(volume, "40");
    save(volume, "48");
    save(volume, "100");
    QTRY_COMPARE(meter->property("level").toInt(), 100);
    snapshot("100");
    const auto atMax = changes.size();
    save(volume, "100");
    QTRY_COMPARE(changes.size(), atMax + 1);
    save(QFileInfo(volume).dir().filePath("brightness"), "80");
    QTest::qWait(100);
    QCOMPARE(changes.size(), atMax + 1);
    window->setProperty("audio", true);
    save(volume, "0");
    QTRY_COMPARE(meter->property("level").toInt(), 0);
    QVERIFY(meter->isVisible());
    QVERIFY(window->property("message").toString().isEmpty());
    snapshot("muted");
    const auto atMin = changes.size();
    save(volume, "0");
    QTRY_COMPARE(changes.size(), atMin + 1);
    window->setProperty("audio", false);
    window->setProperty("video", true);
    save(volume, "8");
    QTRY_COMPARE(window->property("message").toString(), "240mp-device-volume");
    QTRY_VERIFY(!meter->isVisible());
    auto payload = window->property("payload").toByteArray();
    QVERIFY(!QJsonDocument::fromJson(payload).object()["layers"].toArray().isEmpty());
    if (!output.isEmpty()) save(output + "/volume-video.json", payload);
    window->setProperty("video", false);
    window->resize(1024, 768);
    meter->setProperty("accent", QColor("#ff7000"));
    save(volume, "64");
    QTRY_VERIFY(meter->isVisible());
    snapshot("brick");
    QTest::qWait(850);
    save(volume, "72");
    QTRY_COMPARE(meter->property("level").toInt(), 72);
    QTest::qWait(800);
    QVERIFY(meter->isVisible());
    QTRY_VERIFY_WITH_TIMEOUT(!meter->isVisible(), 1800);
    save(tmp.filePath("blank"), "1");
    const auto count = changes.size();
    save(volume, "80");
    QTest::qWait(90);
    QCOMPARE(changes.size(), count);
}

QTEST_MAIN(DeviceSettingsUiTest)
#include "DeviceSettingsUiTest.moc"
