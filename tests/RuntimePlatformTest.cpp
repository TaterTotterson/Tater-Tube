#include <QtTest>
#include "platform/RuntimePlatform.h"

class RuntimePlatformTest : public QObject {
    Q_OBJECT
private slots:
    void framebufferPlaybackRequiresExplicitNativeLauncher() {
        QProcessEnvironment env;
        env.insert("QT_QPA_PLATFORM", "linuxfb:fb=/dev/fb0");
        QVERIFY(!RuntimePlatform::framebufferVideo(env));
        env.insert("MP240_MPV_FRAMEBUFFER", "1");
        QVERIFY(RuntimePlatform::framebufferVideo(env));
        env.insert("DISPLAY", ":0");
        QVERIFY(!RuntimePlatform::framebufferVideo(env));
        env.remove("DISPLAY");
        env.insert("WAYLAND_DISPLAY", "wayland-1");
        QVERIFY(!RuntimePlatform::framebufferVideo(env));
        env.remove("WAYLAND_DISPLAY");
        env.insert("QT_QPA_PLATFORM", "eglfs");
        QVERIFY(!RuntimePlatform::framebufferVideo(env));
    }
    void waylandOnlyPlaybackKeepsItsDisplay() {
        QProcessEnvironment env;
        env.insert("WAYLAND_DISPLAY", "wayland-1");
        env.insert("XDG_RUNTIME_DIR", "/run/user/1000");
        const auto result = RuntimePlatform::videoEnvironment(env);
        QCOMPARE(result.value("WAYLAND_DISPLAY"), QString("wayland-1"));
        QCOMPARE(result.value("XDG_RUNTIME_DIR"), QString("/run/user/1000"));
    }
    void piDesktopKeepsXwaylandWorkaround() {
        QProcessEnvironment env;
        env.insert("DISPLAY", ":0");
        env.insert("WAYLAND_DISPLAY", "wayland-0");
        const auto result = RuntimePlatform::videoEnvironment(env);
        QVERIFY(!result.contains("WAYLAND_DISPLAY"));
        QCOMPARE(result.value("DISPLAY"), QString(":0"));
        env.insert("MP240_MPV_NATIVE_WAYLAND", "1");
        QCOMPARE(RuntimePlatform::videoEnvironment(env).value("WAYLAND_DISPLAY"),
                 QString("wayland-0"));
    }
    void foregroundPlayerReceivesGamepad() {
        QProcessEnvironment env;
        env.insert("WAYLAND_DISPLAY", "wayland-1");
        QVERIFY(!RuntimePlatform::routeGamepadThroughQml(true, false, env));
        QVERIFY(RuntimePlatform::routeGamepadThroughQml(true, true, env));
        env.remove("WAYLAND_DISPLAY");
        env.insert("DISPLAY", ":0");
        QVERIFY(!RuntimePlatform::routeGamepadThroughQml(true, false, env));
    }
    void eglfsKeepsReceivingGamepadWithoutWindowFocus() {
        QProcessEnvironment env;
        QVERIFY(RuntimePlatform::routeGamepadThroughQml(true, false, env));
        QVERIFY(!RuntimePlatform::routeGamepadThroughQml(false, false, env));
    }
};

QTEST_GUILESS_MAIN(RuntimePlatformTest)
#include "RuntimePlatformTest.moc"
