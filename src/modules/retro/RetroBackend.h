#pragma once

#include <QByteArray>
#include <QObject>
#include <QFutureWatcher>
#include <QHash>
#include <QProcess>
#include <QTemporaryDir>
#include <QVariantList>
#include <QVariantMap>
#include <QStringList>
#include <atomic>
#include <memory>
#include "RomCache.h"
#include "GameServer.h"
#include <QElapsedTimer>
#include "platform/FramebufferSession.h"
#include "JsonFileCache.h"

#ifdef Q_OS_LINUX
#include <xf86drm.h>
#include <xf86drmMode.h>

struct RetroDrmSavedState {
    uint32_t crtcId      = 0;
    uint32_t connectorId = 0;
    uint32_t fbId        = 0;
    int      x           = 0;
    int      y           = 0;
    drmModeModeInfo mode = {};
    bool     valid       = false;
};
#endif

class RetroBackend : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool running READ isRunning NOTIFY runningChanged)

public:
    explicit RetroBackend(const QString &appRoot, const QString &dataRoot,
                          QObject *parent = nullptr);
    ~RetroBackend() override;

    bool isRunning() const;
    void setCacheMaintenance(bool busy) { m_cacheMaintenance = busy; }

    Q_PROPERTY(QVariantList gamePicks READ gamePicks NOTIFY gamePicksChanged)
    QVariantList gamePicks() const { return m_gamePicks; }
    void setCoreGamePicks(const QVariant &rankedPicks);
    Q_INVOKABLE QVariantList server_systems() const { return m_serverSystems; }
    Q_INVOKABLE void favorite_game(const QString &id, bool favorite);
    Q_INVOKABLE void dismiss_game(const QString &id);
    Q_INVOKABLE void game_art(const QString &art);
    Q_INVOKABLE void backup_game_controller();
    Q_INVOKABLE void restore_game_controller();
    Q_INVOKABLE QString get_auth_state();
    Q_INVOKABLE QVariantMap get_setup_status();
    Q_INVOKABLE void load_systems();
    Q_INVOKABLE void load_games(const QString &systemId);
    Q_INVOKABLE QVariantMap movementOptions(const QString &system, const QString &game) const;
    Q_INVOKABLE bool saveMovement(const QString &system, const QString &game, const QString &mode);
    Q_INVOKABLE void launch_game(const QString &systemId, const QString &path);
    Q_INVOKABLE void launch_port(const QString &portId, const QString &romPath);
    Q_INVOKABLE void stop_game();
    Q_INVOKABLE void get_retro_system_options();
    Q_INVOKABLE void refresh_game_cache();
    Q_INVOKABLE void load_core_install_status_options();
    Q_INVOKABLE void install_game_cores();
    Q_INVOKABLE QVariantList api_search_games(const QString &query, int limit);

signals:
    void authStateChanged();
    void gamePicksChanged();
    void artworkReady(const QString &art, const QString &url);
    void serverMessage(const QString &message);
    void controllerProfileRestored();
    void dynamicOptionsReady(const QString &key, const QVariant &options);
    void systemsLoaded(const QVariantList &systems);
    void gamesLoaded(const QVariantList &games);
    void gameStarted(const QString &title);
    void gamePreparing(const QString &title);
    void downloadProgress(qint64 received, qint64 total, double bytesPerSecond);
    void portSetupProgress(const QString &phase, qint64 received, qint64 total);
    void gameFinished();
    void errorOccurred(const QString &message);
    void runningChanged(bool running);

public slots:
    void onSettingChanged(const QString &moduleId, const QString &key, const QVariant &value);

private slots:
    void onProcessFinished(int exitCode, QProcess::ExitStatus exitStatus);
    void onCoreInstallFinished(int exitCode, QProcess::ExitStatus exitStatus);

private:
    bool m_cacheMaintenance = false;
    struct SystemDef {
        QString id;
        QString label;
        QStringList folders;
        QStringList extensions;
        QStringList coreNames;
        QString corePackage;
    };

    QString setting(const QString &key, const QString &fallback = QString()) const;
    QVariantMap moduleConfig() const;
    QString configuredPortsPath() const;
    QString retroarchPath() const;
    QString corePath(const SystemDef &def, const QString & = {}) const;
    QVariantList coreInstallStatusOptions() const;
    void emitCoreInstallStatus();
    QVariantList cachedSystems() const;
    QVariantList cachedGamesForSystem(const QString &systemId) const;
    const SystemDef *systemById(const QString &systemId) const;
    QList<SystemDef> systemDefinitions() const;
    QString localBiosRoot() const;
    bool checkFirmware(const QString &system, const QString &game, QVariantList *downloads = nullptr);
    QString writeRetroarchConfig(const QString &system, const QString &core);
    void launchLocalGame(const QString &systemId, const QString &path);
    void launchLocalPort(const QString &portId, const QString &romPath);
    RomCache::Progress preparationProgress(const std::shared_ptr<std::atomic_bool> &cancelled,
                                           const QString &localPhase = {});
    void preparePort(const QString &portId, const QString &engine, const QString &romPath);
    void prepareHeadlessLaunch();
    void restoreHeadlessDisplay();
    bool detectHeadlessMode() const;
    bool hasPiHeadphonesAudioDevice() const;
    int getActiveVt() const;
    int findFreeVt() const;
    int findQtDrmFd() const;
    void switchToVt(int vt);
#ifdef Q_OS_LINUX
    void saveDrmCrtcState(int fd);
    void restoreDrmCrtcState(int fd);
#endif

    void initServerGames();
    void loadServerGames(bool show);
    void beginServerGame(const QString &system, const QString &path, const QString &port = {});
    void finishServerGame();
    void rebuildServerLists();
    void serverEvent(const QString &id, const QString &key, const QVariant &value);
    void controllerBackup(bool restore);
    QVariantMap filterServerGames(QVariantMap catalog) const;
    QVariantMap m_serverCatalog, m_serverGroups, m_serverSession;
    QVariantList m_serverSystems, m_gamePicks;
    QVariant m_coreGamePicks;
    std::shared_ptr<GameServer> m_sessionServer;
    QElapsedTimer m_playTimer;
    QString m_serverIdentity;
    bool m_serverRequested = false;
    bool m_serverLoading = false;
    bool m_artLoading = false;
    QString m_nextArt;

    QString m_appRoot;
    QString m_dataRoot;
    std::unique_ptr<QTemporaryDir> m_pspSystem;
    QProcess *m_process = nullptr;
    QProcess *m_preparationPowerGuard = nullptr;
    QProcess *m_coreInstallProcess = nullptr;
    QFutureWatcher<QVariantMap> *m_gameCacheWatcher = nullptr;
    QFutureWatcher<QVariantMap> *m_portPreparationWatcher = nullptr;
    std::shared_ptr<std::atomic_bool> m_portPreparationCancelled;
    QString m_currentTitle;
    QString m_currentPortId;
    QByteArray m_gamePortOutput;
    QString m_processLogName = QStringLiteral("retroarch");
    QString m_processFailureMessage = QStringLiteral("RETROARCH PLAYBACK FAILED");
    QString m_coreInstallStatus;
    bool m_headlessMode = false;
    FramebufferSession m_framebufferSession;
    int m_previousVt = -1;
    int m_qtDrmFd = -1;
    bool m_qtDrmMasterDropped = false;
#ifdef Q_OS_LINUX
    RetroDrmSavedState m_savedDrm = {};
#endif
};
