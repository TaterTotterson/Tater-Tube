#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QUrl>
#include <QDir>
#include <QFileInfo>
#include <QFile>
#include <QSaveFile>
#include <QStandardPaths>
#include <QCursor>
#include <QDebug>
#include <QWindow>
#include <QQuickWindow>
#include <QMetaObject>
#include <QTimer>
#include <QProcess>
#include <locale.h>
#if defined(Q_OS_LINUX) && defined(TATER_TUBE_HANDHELD)
#include <sys/prctl.h>
#endif

#include "AppCore.h"
#include "ui/StaticBackgroundProvider.h"
#include "platform/RuntimePlatform.h"
#include "platform/DeviceSettingsBackend.h"
#include "platform/SystemToolsBackend.h"
#include "modules/retro/RetroBackend.h"
#include "modules/youtube_playlist/YouTubePlaylistBackend.h"
#include "modules/moonlight/MoonlightBackend.h"
#include "modules/usenet/UsenetBackend.h"
#include "audio/MenuSoundPlayer.h"
#include "player/MpvController.h"
#include "network/HdHomeRunDiscovery.h"
#include "input/InputManager.h"
#include "api/ControlApiServer.h"
#ifdef Q_OS_MAC
#include "macos_utils.h"
#endif

#ifndef TATER_TUBE_VERSION
#define TATER_TUBE_VERSION "0.0.0"
#endif

static QString resolveAppRoot() {
    QString envRoot = qEnvironmentVariable("APP_ROOT");
    if (!envRoot.isEmpty())
        return QDir(envRoot).canonicalPath();

    QString appDir = QCoreApplication::applicationDirPath();

    if (QCoreApplication::applicationFilePath().contains(".app/Contents/MacOS/"))
        return QDir(appDir + "/../Resources").canonicalPath();

    QDir fhsData(appDir + "/../share/240mp");
    if (fhsData.exists())
        return fhsData.canonicalPath();

    return QDir(appDir + "/..").canonicalPath();
}

static QString resolveDataRoot() {
    QString envRoot = qEnvironmentVariable("DATA_ROOT");
    if (!envRoot.isEmpty())
        return QDir(envRoot).canonicalPath();

    // Keep the original storage path so existing Pi images retain settings after
    // the visible app name changes to Tater Tube.
    QString base = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    QString path = base.isEmpty()
        ? QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
        : QDir(base).absoluteFilePath("240-MP");
    QDir().mkpath(path);
    return path;
}

static void markRendered(QGuiApplication &app, QObject *rootObject) {
        const QString readyPath = qEnvironmentVariable("TATER_TUBE_READY_FILE");
        const QString nativeRunDir = qEnvironmentVariable("MUOS_RUN_DIR");
        if (!readyPath.isEmpty()) {
            if (auto *window = qobject_cast<QQuickWindow *>(rootObject)) {
                QObject::connect(window, &QQuickWindow::frameSwapped, &app, [readyPath, nativeRunDir]() {
                    QSaveFile file(readyPath);
                    if (file.open(QIODevice::WriteOnly)) {
                        file.write(QByteArray::number(QCoreApplication::applicationPid()) + '\n');
                        file.commit();
                    }
                    const QString firstPaint = QDir(nativeRunDir).absoluteFilePath(QStringLiteral("first_paint"));
                    if (!nativeRunDir.isEmpty() && !QFileInfo::exists(firstPaint)) {
                        QFile marker(firstPaint);
                        if (marker.open(QIODevice::WriteOnly))
                            marker.write("tater\n");
                    }
                }, Qt::SingleShotConnection);
                QObject::connect(&app, &QCoreApplication::aboutToQuit, &app,
                                 [readyPath]() { QFile::remove(readyPath); });
            }
        }
}

int main(int argc, char *argv[]) {
    QGuiApplication app(argc, argv);
    app.setApplicationName("Tater Tube");
    app.setApplicationVersion(QStringLiteral(TATER_TUBE_VERSION));
#if defined(Q_OS_LINUX) && defined(TATER_TUBE_HANDHELD)
    // The native launcher/hotkey service identifies the foreground program by
    // name even when a private runtime is started through the ELF loader.
    ::prctl(PR_SET_NAME, "240mp", 0, 0, 0);
#endif

    // Hide cursor — Tater Tube is keyboard-only so the cursor serves no purpose.
    // On Linux, only hide on headless EGLFS (not desktop X11/Wayland sessions).
#ifdef Q_OS_LINUX
    if (qgetenv("DISPLAY").isEmpty() && qgetenv("WAYLAND_DISPLAY").isEmpty())
        QGuiApplication::setOverrideCursor(Qt::BlankCursor);
#endif
#ifdef Q_OS_MAC
    QGuiApplication::setOverrideCursor(Qt::BlankCursor);
    const bool nativeMac = QGuiApplication::platformName() == "cocoa";
    if (nativeMac) hideMacOSMenuBar();
    int macW = nativeMac ? macMainScreenWidth() : 640;
    int macH = nativeMac ? macMainScreenHeight() : 480;
    qDebug("[main] macOS NSScreen main frame: %dx%d", macW, macH);
#endif

    setlocale(LC_NUMERIC, "C");

    const QString appRoot  = resolveAppRoot();
    const QString dataRoot = resolveDataRoot();
    qDebug("[main] appRoot  = %s", qPrintable(appRoot));
    qDebug("[main] dataRoot = %s", qPrintable(dataRoot));

    QQmlApplicationEngine engine;
    DeviceSettingsBackend deviceSettings;
    SystemToolsBackend systemTools(dataRoot);
    engine.rootContext()->setContextProperty("systemToolsBackend", &systemTools);
    engine.rootContext()->setContextProperty("deviceSettingsBackend", &deviceSettings);
    engine.addImportPath(appRoot + "/views");
    engine.addImageProvider(QStringLiteral("staticbackground"), new StaticBackgroundProvider(appRoot));
    if (qEnvironmentVariable("TATER_TUBE_SETUP") == "1") {
        engine.load(QUrl::fromLocalFile(appRoot + "/views/Setup.qml"));
        if (engine.rootObjects().isEmpty()) return 1;
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        if (window && RuntimePlatform::handheldBuild()) window->showFullScreen();
        markRendered(app, window);
        return app.exec();
    }
    // Recovery deliberately avoids module/config initialization: it must still
    // render when a module or a damaged app preference prevents normal startup.
    if (qEnvironmentVariable("TATER_TUBE_RECOVERY") == "1") {
        InputManager recoveryInput(dataRoot);
        engine.rootContext()->setContextProperty("inputManager", &recoveryInput);
        engine.load(QUrl::fromLocalFile(appRoot + "/views/Recovery.qml"));
        if (engine.rootObjects().isEmpty()) return 1;
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        recoveryInput.setTargetWindow(window);
        if (window && RuntimePlatform::handheldBuild()) window->showFullScreen();
        markRendered(app, window);
        return app.exec();
    }


    // A fresh handheld must finish Wi-Fi setup before network modules start.
    // Recovery takes precedence, and a completed setup never blocks offline boot.
    if (deviceSettings.supervised() && deviceSettings.available()
            && !QFileInfo::exists(dataRoot + "/wifi-setup-complete")) {
        InputManager setupInput(dataRoot);
        engine.rootContext()->setContextProperty("inputManager", &setupInput);
        engine.load(QUrl::fromLocalFile(appRoot + "/views/FirstRun.qml"));
        if (engine.rootObjects().isEmpty()) return 1;
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        setupInput.setTargetWindow(window);
        if (window && RuntimePlatform::handheldBuild()) window->showFullScreen();
        markRendered(app, window);
        const QString guardPath = QStringLiteral("/usr/bin/tater-muos-setup");
        if (QFileInfo::exists(guardPath)) {
            QProcess guard;
            guard.setProgram(QStringLiteral("/usr/bin/python3"));
            guard.setArguments({guardPath, QStringLiteral("guard"),
                                QString::number(QCoreApplication::applicationPid())});
            guard.setStandardOutputFile(QProcess::nullDevice());
            guard.setStandardErrorFile(QProcess::nullDevice());
            RuntimePlatform::prepareDetachedHelper(guard);
            if (!guard.startDetached()) qWarning("[main] Could not start Wi-Fi setup sleep guard");
        }
        return app.exec();
    }

    AppCore             appCore(appRoot, dataRoot);
    RetroBackend        retroBackend(appRoot, dataRoot);
    QObject::connect(&appCore, &AppCore::taterGamePicksReceived,
                     &retroBackend, &RetroBackend::setCoreGamePicks);
    YouTubePlaylistBackend youtubePlaylistBackend(appRoot, dataRoot);
    MoonlightBackend    moonlightBackend(appRoot, dataRoot);
    UsenetBackend       usenetBackend(appRoot, dataRoot);
    HdHomeRunDiscovery  hdhomerunDiscovery;
    MpvController       mpvController(appRoot, &appCore);
    InputManager        inputManager(dataRoot);
    systemTools.setGameBusyCheck([&retroBackend] { return retroBackend.isRunning(); });
    QObject::connect(&systemTools, &SystemToolsBackend::storageChanged, &retroBackend,
                     [&] { retroBackend.setCacheMaintenance(systemTools.storageBusy()); });
    MenuSoundPlayer     menuSoundPlayer(appRoot, &appCore);
    QObject::connect(&deviceSettings, &DeviceSettingsBackend::systemSuspendChanged,
                     &menuSoundPlayer, &MenuSoundPlayer::setSystemSuspended);
    if (deviceSettings.systemSuspended())
        menuSoundPlayer.setSystemSuspended(true);
    menuSoundPlayer.setNarrationVolume(mpvController.volume());
    menuSoundPlayer.setNarrationMuted(mpvController.muted());
    ControlApiServer    controlApi(&mpvController, &appCore, &retroBackend, &moonlightBackend);

    controlApi.startFromEnvironment();

    // When the Qt window is inactive (fullscreen mpv has OS focus on macOS),
    // gamepad actions bypass QML and drive mpv directly over IPC.
    QObject::connect(&inputManager, &InputManager::mpvKeyRequested,
                     &mpvController, &MpvController::sendKey);
    QObject::connect(&mpvController, &MpvController::runningChanged,
                     &menuSoundPlayer, &MenuSoundPlayer::setPlaybackActive);
    QObject::connect(&mpvController, &MpvController::runningChanged,
                     &appCore, [&appCore](bool running) {
        if (running)
            appCore.stopTaterNarration();
    });
#ifdef TATER_TUBE_STEAM_BUILD
    // Gamescope does not always expose desktop focus changes in the same way as
    // a conventional X11 window manager. Track fullscreen video explicitly so
    // Deck controls are sent to mpv even if Qt still reports its window active.
    QObject::connect(&mpvController, &MpvController::runningChanged,
                     &inputManager, [&inputManager, &mpvController](bool running) {
        inputManager.setFullscreenPlayerActive(running && !mpvController.isAudioOnly());
    });
#endif
    QObject::connect(&appCore, &AppCore::taterNarrationAudioReady,
                     &menuSoundPlayer, &MenuSoundPlayer::playNarration);
    QObject::connect(&appCore, &AppCore::taterNarrationStopRequested,
                     &menuSoundPlayer, &MenuSoundPlayer::stopNarration);
    QObject::connect(&menuSoundPlayer, &MenuSoundPlayer::narrationFinished,
                     &appCore, &AppCore::finishTaterNarrationPlayback);
    QObject::connect(&mpvController, &MpvController::volumeChanged,
                     &menuSoundPlayer, &MenuSoundPlayer::setNarrationVolume);
    QObject::connect(&mpvController, &MpvController::mutedChanged,
                     &menuSoundPlayer, &MenuSoundPlayer::setNarrationMuted);
    QObject::connect(&retroBackend, &RetroBackend::downloadProgress,
                     &menuSoundPlayer, [&menuSoundPlayer](qint64 received, qint64 total, double) {
        if (received == 0 && total > 0) menuSoundPlayer.playDownloadCue();
    });
    QObject::connect(&retroBackend, &RetroBackend::runningChanged,
                     &menuSoundPlayer, [&menuSoundPlayer, &appCore, &inputManager, &moonlightBackend](bool running) {
        menuSoundPlayer.setContextActive(QStringLiteral("retroarch"), running);
        if (RuntimePlatform::handheldBuild())
            inputManager.setExternalGameActive(running || moonlightBackend.isRunning());
        if (running)
            appCore.stopTaterNarration();
    });
    QObject::connect(&moonlightBackend, &MoonlightBackend::runningChanged,
                     &menuSoundPlayer, [&menuSoundPlayer, &appCore, &inputManager, &retroBackend](bool running) {
        menuSoundPlayer.setContextActive(QStringLiteral("moonlight"), running);
        if (RuntimePlatform::handheldBuild())
            inputManager.setExternalGameActive(running || retroBackend.isRunning());
        if (running)
            appCore.stopTaterNarration();
    });

    // Each module backend is wired in one call: stored for action routing, exposed to QML
    // under its context-property name, and its optional signals/slots connected by
    // introspection. The module ID lives in exactly one place per module.
    QQmlContext *ctx = engine.rootContext();
    appCore.registerModule("com.240mp.retro",        "retroBackend",       &retroBackend, ctx);
    appCore.registerModule("com.240mp.youtube_playlist",
                           "youtubePlaylistBackend", &youtubePlaylistBackend, ctx);
    appCore.registerModule("com.240mp.moonlight",
                           "moonlightBackend", &moonlightBackend, ctx);
    appCore.registerModule("com.240mp.usenet",
                           "usenetBackend", &usenetBackend, ctx);

    ctx->setContextProperty("appCore",       &appCore);
    ctx->setContextProperty("mpvController", &mpvController);
    ctx->setContextProperty("hdhomerunDiscovery", &hdhomerunDiscovery);
    ctx->setContextProperty("inputManager",  &inputManager);
    ctx->setContextProperty("menuSoundPlayer", &menuSoundPlayer);
    // QtQuick.Effects is unavailable on the stock handheld's Qt 6.2 runtime.
    ctx->setContextProperty("qtQuickEffectsAvailable", QT_VERSION >= QT_VERSION_CHECK(6, 5, 0));
#ifdef Q_OS_MAC
    // QVariant(0), not literal 0 — a bare 0 is a null pointer constant and
    // resolves to the QObject* overload, handing QML null instead of an int.
    engine.rootContext()->setContextProperty("macScreenX",      QVariant(0));
    engine.rootContext()->setContextProperty("macScreenY",      QVariant(0));
    engine.rootContext()->setContextProperty("macScreenWidth",  macW);
    engine.rootContext()->setContextProperty("macScreenHeight", macH);
#endif

    engine.addImportPath(appRoot + "/views");

    engine.load(QUrl::fromLocalFile(appRoot + "/Main.qml"));
    if (engine.rootObjects().isEmpty()) {
        qCritical("[main] QML engine failed to load Main.qml");
        return 1;
    }

    QObject *rootObject = engine.rootObjects().first();
    if (RuntimePlatform::handheldBuild()) {
        if (auto *window = qobject_cast<QQuickWindow *>(rootObject))
            window->showFullScreen();
    }

    QObject::connect(&inputManager, &InputManager::homeRequested,
                     &retroBackend, &RetroBackend::stop_game,
                     Qt::QueuedConnection);
    QObject::connect(&inputManager, &InputManager::homeRequested,
                     &moonlightBackend, &MoonlightBackend::stop_stream,
                     Qt::QueuedConnection);
    QObject::connect(&inputManager, &InputManager::homeRequested,
                     rootObject, [rootObject]() {
        QMetaObject::invokeMethod(rootObject, "goHome", Qt::QueuedConnection);
    });
    // Native power/idle services own the physical power key on handhelds.
    if (!deviceSettings.supervised())
        QObject::connect(&inputManager, &InputManager::powerRequested,
                         &app, &QCoreApplication::quit, Qt::QueuedConnection);

    // Gamepad key events are posted straight to the root window so they reach
    // the QML focus item even when another window (mpv) holds OS focus.
    inputManager.setTargetWindow(qobject_cast<QQuickWindow *>(rootObject));
    QObject::connect(&inputManager, &InputManager::userActivity,
                     &deviceSettings, &DeviceSettingsBackend::noteActivity);
    if (RuntimePlatform::handheldBuild()) {
        const QString powerHelper = qEnvironmentVariable("TATER_TUBE_PLAYBACK_POWER_HELPER");
        const QString idleRunDir = qEnvironmentVariable("TATER_TUBE_IDLE_RUN_DIR");
        if (!powerHelper.isEmpty() && !idleRunDir.isEmpty()) {
            // An independent watcher also releases its lease if Qt crashes.
            QProcess watcher;
            watcher.setProgram(QStringLiteral("/usr/bin/python3"));
            watcher.setArguments({powerHelper, QStringLiteral("--owner-pid"),
                                 QString::number(QCoreApplication::applicationPid()),
                                 QStringLiteral("--run-dir"), idleRunDir});
            RuntimePlatform::prepareDetachedHelper(watcher);
            if (!watcher.startDetached())
                qWarning("[main] Could not start muOS playback sleep guard");
        }
    }
    if (RuntimePlatform::handheldBuild() || RuntimePlatform::steamBuild())
        markRendered(app, rootObject);

#ifdef Q_OS_MAC
    if (QWindow *win = qobject_cast<QWindow *>(rootObject); nativeMac && win) {
        win->winId(); // ensure native NSWindow is created
        forceWindowFullScreen(reinterpret_cast<void *>(win->winId()));
    }
#endif

#if defined(TATER_TUBE_HANDHELD) || defined(TATER_TUBE_STEAM_BUILD)
    // Automated startup probes exit through Qt. Unset in regular launches.
    bool probeTimeoutOk = false;
    const int probeQuitMs = qEnvironmentVariableIntValue("MP240_PROBE_QUIT_AFTER_MS", &probeTimeoutOk);
    if (probeTimeoutOk && probeQuitMs > 0 && probeQuitMs <= 60000) {
        qInfo("[main] device probe will quit normally after %d ms", probeQuitMs);
        QTimer::singleShot(probeQuitMs, &app, &QCoreApplication::quit);
        const QString probeMedia = qEnvironmentVariable("MP240_PROBE_MEDIA_FILE");
        if (probeQuitMs >= 16000 && QFileInfo(probeMedia).isFile()) {
            // A local, bounded integration probe exercises the real player and
            // return-to-menu path without enabling the network control API.
            QTimer::singleShot(2500, &mpvController, [&mpvController, probeMedia]() {
                mpvController.adjustVolume(20.0 - mpvController.volume());
                mpvController.loadAndPlay(probeMedia, 0, 0, -1);
            });
            QTimer::singleShot(11500, &mpvController, &MpvController::stop);
        }
    }
#endif
    return app.exec();
}
