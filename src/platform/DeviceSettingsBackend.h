#pragma once
#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QVariantMap>
#include <QTimer>
#include <QElapsedTimer>

class DeviceSettingsBackend : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool available READ available CONSTANT)
    Q_PROPERTY(QString boardName READ boardName CONSTANT)
    Q_PROPERTY(bool supervised READ supervised CONSTANT)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(QVariantMap state READ state NOTIFY stateChanged)
    Q_PROPERTY(int batteryPercent READ batteryPercent NOTIFY batteryChanged)
    Q_PROPERTY(bool charging READ charging NOTIFY batteryChanged)
    Q_PROPERTY(bool displayActive READ displayActive NOTIFY displayActiveChanged)
    Q_PROPERTY(QVariantMap setupState READ setupState NOTIFY setupStateChanged)
    Q_PROPERTY(bool themeLightingAvailable READ themeLightingAvailable CONSTANT)
public:
    explicit DeviceSettingsBackend(QObject *parent = nullptr,
        const QString &ledRoot = QStringLiteral("/sys/class/led_anim"),
        const QString &blankFlag = QStringLiteral("/tmp/mux_blank"),
        const QString &systemRoot = QStringLiteral("/"));
    ~DeviceSettingsBackend() override;
    bool available() const;
    QString boardName() const { return m_boardName; }
    bool supervised() const;
    bool busy() const { return !m_process.isNull(); }
    QVariantMap state() const { return m_state; }
    int batteryPercent() const { return m_batteryPercent; }
    bool charging() const { return m_charging; }
    bool displayActive() const { return m_displayActive; }
    bool systemSuspended() const { return m_systemSuspended; }
    QVariantMap setupState() const { return m_setupState; }
    static QVariantMap readBatteryInfo(const QString &capacityPath, const QString &chargerPath);
    Q_INVOKABLE void refreshBattery();
    Q_INVOKABLE bool request(const QString &operation, const QVariantMap &params = {});
    Q_INVOKABLE bool sessionAction(const QString &action);
    bool themeLightingAvailable() const;
    Q_INVOKABLE bool setThemeLighting(const QString &color, bool enabled, int brightness);
    Q_INVOKABLE void setMusicLevel(double level);
    Q_INVOKABLE void stopMusicPulse();
    void noteActivity();
signals:
    void busyChanged();
    void stateChanged();
    void deviceVolumeAdjusted(int percent);
    void batteryChanged();
    void displayActiveChanged();
    // Also sends false when a new muOS resume token is the only evidence of sleep.
    void systemSuspendChanged(bool suspended);
    void setupStateChanged();
    void completed(const QString &operation, const QVariantMap &result);
private:
    void finish(QProcess *process, const QString &operation, bool started);
    bool suspending() const;
    bool displayIdle() const;
    void refreshPowerState();
    void watchDeviceVolume();
    int readDeviceVolume() const;
    void setDisplayActive(bool active);
    void restoreActiveGovernor();
    void applyThemeLighting();
    void refreshThemeLighting();
    void applyMusicPulse();
    void startNativeLighting(const QString &backend, int brightness, bool pulse);
    QString themeLightingBackend() const;
    QString m_helper;
    QPointer<QProcess> m_process;
    QVariantMap m_state;
    int m_deviceVolume = -1;
    bool m_volumeFileTouched = false;
    int m_batteryPercent = -1;
    bool m_charging = false;
    bool m_displayActive = true;
    bool m_systemSuspended = false;
    QTimer m_batteryTimer;
    QTimer m_setupTimer;
    QVariantMap m_setupState;
    QString m_ledRoot;
    QString m_blankFlag;
    QString m_systemRoot;
    const QString m_boardName;
    qint64 m_lightingWakeStamp = 0;
    QVariantMap m_themeLighting;
    QPointer<QProcess> m_lightingProcess;
    QTimer m_lightingTimer;
    QTimer m_musicTimer;
    QElapsedTimer m_musicSampleAge;
    double m_musicPeak = 0;
    double m_musicEnvelope = 0;
    int m_musicBrightness = -1;
    bool m_nativeLightingFailed = false;
    QTimer m_powerTimer;
    qint64 m_idleStamp = 0;
    bool m_wasIdle = false;
    bool m_lightingWasBlank = false;
    QByteArray m_resumeToken;
    QElapsedTimer m_activityThrottle;
};
