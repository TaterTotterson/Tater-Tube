#include "DeviceSettingsBackend.h"
#include "RuntimePlatform.h"
#include <QCoreApplication>
#include <QFileInfo>
#include <QFile>
#include <QFileSystemWatcher>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QTimer>
#include <QColor>
#include <QDir>
#include <QDateTime>
#include <QRegularExpression>
#include <ctime>

static QByteArray readDeviceFile(const QString &path);

DeviceSettingsBackend::DeviceSettingsBackend(QObject *parent, const QString &ledRoot,
        const QString &blankFlag, const QString &systemRoot) : QObject(parent),
    m_helper(qEnvironmentVariable("TATER_TUBE_DEVICE_HELPER")),
    m_ledRoot(ledRoot), m_blankFlag(blankFlag), m_systemRoot(systemRoot),
    m_boardName(QString::fromUtf8(readDeviceFile(QDir(systemRoot).filePath("opt/muos/device/config/board/name")))) {
    m_lightingTimer.setSingleShot(true);
    m_lightingTimer.setInterval(16); // Coalesce settings changes within one frame.
    connect(&m_lightingTimer, &QTimer::timeout, this, &DeviceSettingsBackend::applyThemeLighting);
    m_musicTimer.setInterval(100);
    connect(&m_musicTimer, &QTimer::timeout, this, &DeviceSettingsBackend::applyMusicPulse);
    if (available()) {
        const QDir system(m_systemRoot);
        watchDeviceVolume();
        m_resumeToken = readDeviceFile(system.filePath("run/muos/input_resume"));
        m_idleStamp = QFileInfo(system.filePath("run/muos/idle_state")).lastModified().toMSecsSinceEpoch();
        m_wasIdle = displayIdle();
        m_systemSuspended = suspending();
        m_displayActive = !m_wasIdle && !m_systemSuspended;
        m_powerTimer.setInterval(2000);
        connect(&m_powerTimer, &QTimer::timeout, this, &DeviceSettingsBackend::refreshPowerState);
        m_powerTimer.start();
        // muOS creates/removes is_idle and recent_wake here. Catch the
        // transition promptly without polling faster while on battery.
        // The existing timer covers missed events and late-mounted paths.
        if (system.exists("run/muos")) {
            auto *watcher = new QFileSystemWatcher(this);
            watcher->addPath(system.filePath("run/muos"));
            auto *settle = new QTimer(this);
            settle->setSingleShot(true);
            settle->setInterval(30);
            connect(watcher, &QFileSystemWatcher::directoryChanged, settle, [settle] {
                if (!settle->isActive()) settle->start();
            });
            connect(settle, &QTimer::timeout, this, &DeviceSettingsBackend::refreshPowerState);
        }
        refreshBattery();
        m_batteryTimer.setInterval(15000);
        connect(&m_batteryTimer, &QTimer::timeout, this, &DeviceSettingsBackend::refreshBattery);
        m_batteryTimer.start();
    }
    const QString setupPath = qEnvironmentVariable("TATER_TUBE_SETUP_STATE");
    if (!setupPath.isEmpty()) {
        const auto refreshSetup = [this, setupPath] {
            QFile file(setupPath);
            if (!file.open(QIODevice::ReadOnly)) return;
            const QVariantMap value = QJsonDocument::fromJson(file.read(8192)).object().toVariantMap();
            if (value != m_setupState) { m_setupState = value; emit setupStateChanged(); }
        };
        refreshSetup();
        m_setupTimer.setInterval(500);
        connect(&m_setupTimer, &QTimer::timeout, this, refreshSetup);
        m_setupTimer.start();
    }
}

static QByteArray readDeviceFile(const QString &path) {
    if (path.isEmpty()) return {};
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.read(1024).trimmed() : QByteArray();
}

int DeviceSettingsBackend::readDeviceVolume() const {
    bool ok = false;
    const int value = readDeviceFile(QDir(m_systemRoot).filePath(
        "opt/muos/config/settings/general/volume")).toInt(&ok);
    return ok && value >= 0 && value <= 100 ? value : -1;
}

void DeviceSettingsBackend::watchDeviceVolume() {
    // muOS owns the buttons and the PipeWire sink. Its settings daemon
    // replaces the file on each step, which invalidates an inode-only watch.
    const QString path = QDir(m_systemRoot).filePath("opt/muos/config/settings/general/volume");
    auto *watcher = new QFileSystemWatcher(this);
    watcher->addPath(QFileInfo(path).absolutePath());
    if (QFileInfo::exists(path)) watcher->addPath(path);
    m_deviceVolume = readDeviceVolume(); // No startup popup.
    auto *settle = new QTimer(watcher);
    settle->setSingleShot(true);
    settle->setInterval(24);
    const auto schedule = [settle] { if (!settle->isActive()) settle->start(); };
    connect(watcher, &QFileSystemWatcher::directoryChanged, settle, schedule);
    connect(watcher, &QFileSystemWatcher::fileChanged, settle, [this, schedule] {
        m_volumeFileTouched = true;
        schedule();
    });
    connect(settle, &QTimer::timeout, this, [this, watcher, path] {
        if (!watcher->files().contains(path) && QFileInfo::exists(path))
            watcher->addPath(path);
        const int level = readDeviceVolume();
        // A press at either limit can write the same level. Ignore changes to
        // sibling files like brightness, and routine restores of other levels.
        const bool atLimit = m_volumeFileTouched && (level == 0 || level == 100);
        m_volumeFileTouched = false;
        if (level < 0 || (level == m_deviceVolume && !atLimit)) return;
        m_deviceVolume = level;
        if (m_state.contains("volume") && m_state.value("volume").toInt() != level) {
            m_state.insert("volume", level);
            emit stateChanged();
        }
        if (!m_systemSuspended && !suspending())
            emit deviceVolumeAdjusted(level);
    });
}

bool DeviceSettingsBackend::suspending() const {
    // On externally powered and H700 handhelds Qt can keep running during sleep.
    return QFileInfo::exists(m_blankFlag)
        || QFileInfo::exists(QDir(m_systemRoot).filePath("run/muos/suspend_cpu_gov"));
}

bool DeviceSettingsBackend::displayIdle() const {
    return QFileInfo::exists(QDir(m_systemRoot).filePath("run/muos/is_idle"));
}

void DeviceSettingsBackend::setDisplayActive(bool active) {
    if (m_displayActive == active) return;
    m_displayActive = active;
    emit displayActiveChanged();
}

void DeviceSettingsBackend::refreshPowerState() {
    const bool suspended = suspending();
    setDisplayActive(!suspended && !displayIdle());
    if (suspended) {
        if (!m_systemSuspended) {
            m_systemSuspended = true;
            emit systemSuspendChanged(true);
        }
        m_lightingWasBlank = true;
        return;
    }
    const QDir system(m_systemRoot);
    const auto resume = readDeviceFile(system.filePath("run/muos/input_resume"));
    const bool newResume = !resume.isEmpty() && resume != m_resumeToken;
    // Qt can freeze before it observes the suspend flags. A new token
    // still invalidates handles opened before the hardware restarted.
    if (m_systemSuspended || newResume) {
        m_systemSuspended = false;
        emit systemSuspendChanged(false);
    }
    if (newResume) {
        m_resumeToken = resume;
        m_activityThrottle.invalidate();
        noteActivity();
        m_lightingWasBlank = true;
    }
    // DISPLAY_ACTIVE restores muOS lighting before clearing is_idle. Its
    // idle_state timestamp also catches a dim/wake between two timer ticks.
    const QFileInfo state(system.filePath("run/muos/idle_state"));
    const auto stamp = state.lastModified().toMSecsSinceEpoch();
    const bool idle = displayIdle();
    if (!idle && (m_wasIdle || (stamp != m_idleStamp && readDeviceFile(state.filePath()) == "0"))) {
        restoreActiveGovernor();
        m_lightingWasBlank = true;
    }
    m_idleStamp = stamp;
    m_wasIdle = idle;
    if (!idle) refreshThemeLighting();
}

void DeviceSettingsBackend::restoreActiveGovernor() {
    const QDir system(m_systemRoot);
    const QString path = QString::fromUtf8(readDeviceFile(system.filePath("opt/muos/device/config/cpu/governor")));
    static const QRegularExpression allowed(QStringLiteral("^/sys/devices/system/cpu/cpu[0-9]+/cpufreq/scaling_governor$"));
    if (!allowed.match(path).hasMatch()) return;
    const QString fullPath = system.filePath(path.mid(1));
    if (readDeviceFile(fullPath) != "powersave") return;

    // A second dim can save the idle policy itself. Native wake can also
    // consume the saved file before SDL receives the first button press.
    const auto policies = readDeviceFile(QFileInfo(fullPath).dir().filePath("scaling_available_governors")).simplified().split(' ');
    auto active = readDeviceFile(system.filePath("run/muos/wake_cpu_gov"));
    if (active == "powersave" || !policies.contains(active))
        active = readDeviceFile(system.filePath("opt/muos/device/config/cpu/default"));
    if (active.isEmpty() || active == "powersave" || !policies.contains(active)) return;
    QFile governor(fullPath);
    if (governor.open(QIODevice::WriteOnly | QIODevice::Truncate)) governor.write(active);
}

void DeviceSettingsBackend::noteActivity() {
    if (!available() || (m_activityThrottle.isValid() && m_activityThrottle.elapsed() < 1000)) return;
    if (suspending()) return;
    const bool wasInactive = !m_displayActive;
    setDisplayActive(true);
    m_activityThrottle.start();
    const QDir system(m_systemRoot);
    QFile activity(system.filePath("run/muos/input_activity"));
    if (activity.open(QIODevice::WriteOnly | QIODevice::Truncate))
        activity.write(QByteArray::number(QDateTime::currentMSecsSinceEpoch()));
    restoreActiveGovernor();
    const bool idle = displayIdle();
    // The first button can race the native wake script. Check once after
    // it runs, even if the filesystem coalesces the short idle transition.
    if (idle || wasInactive)
        QTimer::singleShot(90, this, &DeviceSettingsBackend::refreshPowerState);
    if (!idle) return;
    m_wasIdle = true;
    const QString display = system.filePath("opt/muos/script/var/display.sh");
    if (QFileInfo::exists(display)) {
        QProcess active;
        active.setProgram(QStringLiteral("/bin/sh"));
        active.setArguments({QStringLiteral("-c"), QStringLiteral(". \"$1\"; DISPLAY_ACTIVE"),
            QStringLiteral("tater-activity"), display});
        active.setStandardOutputFile(QProcess::nullDevice());
        active.setStandardErrorFile(QProcess::nullDevice());
        RuntimePlatform::prepareDetachedHelper(active);
        active.startDetached();
    }
}

QVariantMap DeviceSettingsBackend::readBatteryInfo(const QString &capacityPath, const QString &chargerPath) {
    bool valid = false;
    const int value = readDeviceFile(capacityPath).toInt(&valid);
    return {{"percent", valid && value >= 0 && value <= 100 ? value : -1},
            {"charging", readDeviceFile(chargerPath) == "1"}};
}

void DeviceSettingsBackend::refreshBattery() {
    const QString capacity = QString::fromUtf8(readDeviceFile("/opt/muos/device/config/battery/capacity"));
    const QString charger = QString::fromUtf8(readDeviceFile("/opt/muos/device/config/battery/charger"));
    const QVariantMap value = readBatteryInfo(capacity, charger);
    const int percent = value.value("percent", -1).toInt();
    const bool charging = value.value("charging").toBool();
    if (m_batteryPercent == percent && m_charging == charging) return;
    m_batteryPercent = percent;
    m_charging = charging;
    emit batteryChanged();
}

DeviceSettingsBackend::~DeviceSettingsBackend() {
    QPointer<QProcess> lighting = m_lightingProcess;
    if (lighting && lighting->state() != QProcess::NotRunning) {
        lighting->terminate();
        if (!lighting->waitForFinished(500) && lighting) {
            lighting->kill();
            lighting->waitForFinished(500);
        }
    }
    QPointer<QProcess> process = m_process;
    if (process && process->state() != QProcess::NotRunning) {
        process->terminate();
        if (!process->waitForFinished(500) && process) {
            process->kill();
            process->waitForFinished(1000);
        }
    }
}

bool DeviceSettingsBackend::themeLightingAvailable() const {
    return available() && !themeLightingBackend().isEmpty();
}

QString DeviceSettingsBackend::themeLightingBackend() const {
    const QDir system(m_systemRoot);
    if (readDeviceFile(system.filePath("opt/muos/device/config/led/rgb")) != "1") return {};
    const auto &board = m_boardName;
    if (board == "tui-brick" || board == "tui-brick-pro" || board == "tui-spoon") {
        return QFileInfo::exists(m_ledRoot + "/max_scale")
            && QFileInfo::exists(m_ledRoot + "/effect_rgb_hex_m") ? QStringLiteral("sysfs") : QString();
    }
    if (board == "rg40xx-h" || board == "rg40xx-v" || board == "rgcubexx-h")
        return QFileInfo::exists(system.filePath("dev/ttyS5")) ? QStringLiteral("serial") : QString();
    if (board == "rg-vita-pro")
        return QFileInfo::exists(system.filePath("sys/devices/platform/singleadc-joypad/led_set"))
            ? QStringLiteral("joypad") : QString();
    return {};
}

bool DeviceSettingsBackend::setThemeLighting(const QString &color, bool enabled, int brightness) {
    const QColor accent(color);
    if (!themeLightingAvailable() || !accent.isValid() || brightness < 0 || brightness > 100)
        return false;
    const QVariantMap value{{"color", accent.name(QColor::HexRgb).toUpper()},
        {"enabled", enabled}, {"brightness", brightness}};
    stopMusicPulse();
    m_themeLighting = value;
    m_lightingTimer.start();
    return true;
}

void DeviceSettingsBackend::setMusicLevel(double level) {
    // The saved theme is authoritative, including while an Off request is
    // waiting for the hardware. Samples never change the user's settings.
    if (!m_themeLighting.value("enabled").toBool() || m_themeLighting.value("brightness").toInt() <= 0
        || !m_displayActive || m_nativeLightingFailed || !qIsFinite(level) || level < 0 || level > 1)
        return;
    if (!m_musicTimer.isActive()) {
        if (level == 0) return;
        m_musicTimer.start();
    }
    m_musicPeak = qMax(m_musicPeak, level);
    m_musicSampleAge.start();
}

void DeviceSettingsBackend::stopMusicPulse() {
    m_musicTimer.stop();
    m_musicPeak = m_musicEnvelope = 0;
    if (m_musicBrightness >= 0) {
        m_musicBrightness = -1;
        m_lightingTimer.start();
    }
}

void DeviceSettingsBackend::applyMusicPulse() {
    if (m_musicSampleAge.elapsed() > 500 || !m_displayActive || displayIdle() || suspending()) {
        stopMusicPulse();
        return;
    }
    // mpv sends a compressed RMS level. Expand its range, catch short peaks,
    // then ease back to a dim glow. Never exceed the configured brightness.
    const double power = m_musicPeak * m_musicPeak;
    m_musicEnvelope = qMax(power * power * m_musicPeak, m_musicEnvelope * 0.65);
    m_musicPeak = 0;
    const int maximum = m_themeLighting.value("brightness").toInt() * 255 / 100;
    const int brightness = qRound(maximum * (0.20 + 0.80 * m_musicEnvelope));
    if (m_lightingTimer.isActive() || m_lightingProcess || qAbs(m_musicBrightness - brightness) < 3)
        return;

    const QString backend = themeLightingBackend();
    if (backend.isEmpty()) {
        stopMusicPulse();
        return;
    }
    startNativeLighting(backend, brightness, true);
}

void DeviceSettingsBackend::startNativeLighting(const QString &backend, int brightness, bool pulse) {
    const QColor color(m_themeLighting.value("color").toString());
    const QStringList rgb{QString::number(color.red()), QString::number(color.green()),
                          QString::number(color.blue())};
    QStringList args{"-b", backend, "1", QString::number(brightness)};
    args << rgb;
    if (backend == "serial") args << rgb;
    auto *process = new QProcess(this);
    m_lightingProcess = process;
    if (pulse) m_musicBrightness = brightness;
    process->setStandardOutputFile(QProcess::nullDevice());
    process->setStandardErrorFile(QProcess::nullDevice());
    auto finish = [this, process](bool ok) {
        if (m_lightingProcess != process) return;
        m_lightingProcess.clear();
        process->deleteLater();
        if (!ok) {
            // A broken driver must not launch the settings helper on every
            // audio sample. Restore steady lighting via the fallback once.
            m_nativeLightingFailed = true;
            stopMusicPulse();
            m_lightingTimer.start();
        }
    };
    connect(process, &QProcess::finished, this, [finish](int code, QProcess::ExitStatus status) {
        finish(status == QProcess::NormalExit && code == 0);
    });
    connect(process, &QProcess::errorOccurred, this, [finish](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) finish(false);
    });
    QTimer::singleShot(500, process, [process] {
        if (process->state() != QProcess::NotRunning) process->kill();
    });
    process->start(QDir(m_systemRoot).filePath("opt/muos/frontend/murgb"), args);
}

void DeviceSettingsBackend::refreshThemeLighting() {
    if (m_themeLighting.isEmpty()) return;
    const int brightness = m_themeLighting.value("enabled").toBool()
        ? m_themeLighting.value("brightness").toInt() : 0;
    const int expectedScale = (brightness * 255 / 100) * 60 / 255;
    const QString expectedColor = m_themeLighting.value("color").toString().mid(1);
    const bool changed = themeLightingBackend() == QStringLiteral("sysfs")
        && ((m_musicBrightness < 0 && readDeviceFile(m_ledRoot + "/max_scale").toInt() != expectedScale)
            || QString::fromUtf8(readDeviceFile(m_ledRoot + "/effect_rgb_hex_m")).toUpper() != expectedColor);
    // Serial rings have no readback. muOS leaves this marker for several
    // seconds after wake, even if Qt was frozen throughout the blank period.
    const QFileInfo wake(QDir(m_systemRoot).filePath("run/muos/recent_wake"));
    const qint64 stamp = wake.exists() ? wake.lastModified().toMSecsSinceEpoch() : 0;
    const bool woke = stamp && stamp != m_lightingWakeStamp;
    m_lightingWakeStamp = stamp;
    if (m_lightingWasBlank || changed || woke) {
        stopMusicPulse();
        m_lightingTimer.start();
    }
    m_lightingWasBlank = false;
}

void DeviceSettingsBackend::applyThemeLighting() {
    const QString backend = themeLightingBackend();
    if (m_themeLighting.isEmpty() || backend.isEmpty()) return;
    if (suspending() || displayIdle()) {
        m_lightingWasBlank = true;
        return;
    }
    // Lighting must never occupy the Wi-Fi/Bluetooth/settings request queue.
    // Keep only the latest color while an earlier update is in flight.
    if (m_lightingProcess) {
        // A pulse may still be finishing when playback pauses or LEDs turn off.
        m_lightingTimer.start();
        return;
    }
    // Use the same native command as music pulses. Keep the device settings
    // helper as a fallback for a missing or failed native executable.
    if (!m_nativeLightingFailed && QFileInfo(QDir(m_systemRoot).filePath("opt/muos/frontend/murgb")).isExecutable()) {
        const int brightness = m_themeLighting.value("enabled").toBool()
            ? m_themeLighting.value("brightness").toInt() * 255 / 100 : 0;
        startNativeLighting(backend, brightness, false);
        return;
    }
    const QVariantMap params = m_themeLighting;
    auto *process = new QProcess(this);
    m_lightingProcess = process;
    process->setProcessChannelMode(QProcess::SeparateChannels);
    connect(process, &QProcess::started, this, [process, params] {
        process->write(QJsonDocument(QJsonObject{{"operation", "theme_lighting"},
            {"params", QJsonObject::fromVariantMap(params)}}).toJson(QJsonDocument::Compact));
        process->closeWriteChannel();
    });
    const auto finish = [this, process, params] {
        if (m_lightingProcess != process) return;
        m_lightingProcess.clear();
        process->deleteLater();
        if (m_themeLighting != params) m_lightingTimer.start();
    };
    connect(process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this, finish);
    connect(process, &QProcess::errorOccurred, this, [finish](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) finish();
    });
    QTimer::singleShot(5000, process, [this, process] {
        if (m_lightingProcess == process && process->state() != QProcess::NotRunning) process->kill();
    });
    process->start(QStringLiteral("/usr/bin/python3"), {m_helper});
}

bool DeviceSettingsBackend::available() const {
    return !m_helper.isEmpty() && QFileInfo(m_helper).isFile();
}

bool DeviceSettingsBackend::supervised() const {
    return !qEnvironmentVariableIsEmpty("TATER_TUBE_SESSION_ACTION");
}

bool DeviceSettingsBackend::request(const QString &operation, const QVariantMap &params) {
    if (busy()) return false;
    if (!available()) {
        emit completed(operation, {{"ok", false}, {"message", "Device settings are unavailable."}});
        return false;
    }
    auto *process = new QProcess(this);
    m_process = process;
    emit busyChanged();
    process->setProcessChannelMode(QProcess::SeparateChannels);
    connect(process, &QProcess::started, this, [process, operation, params] {
        process->write(QJsonDocument(QJsonObject{{"operation", operation},
            {"params", QJsonObject::fromVariantMap(params)}}).toJson(QJsonDocument::Compact));
        process->closeWriteChannel();
    });
    connect(process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, [this, process, operation] { finish(process, operation, true); });
    connect(process, &QProcess::errorOccurred, this,
            [this, process, operation](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) finish(process, operation, false);
    });
    // The native suspend helper returns after waking; its sleep is intentional.
    if (operation != QStringLiteral("suspend")) {
        QTimer::singleShot(130000, process, [this, process] {
            if (m_process == process && process->state() != QProcess::NotRunning)
                process->kill();
        });
    }
    process->start(QStringLiteral("/usr/bin/python3"), {m_helper});
    return true;
}

void DeviceSettingsBackend::finish(QProcess *process, const QString &operation, bool started) {
    if (m_process != process) return;
    QVariantMap result;
    if (started) {
        const auto document = QJsonDocument::fromJson(process->readAllStandardOutput());
        if (document.isObject()) result = document.object().toVariantMap();
    }
    if (!result.contains("ok"))
        result = {{"ok", false}, {"message", "The device service did not respond."}};
    m_process.clear();
    process->deleteLater();
    emit busyChanged();
    if (result.value("ok").toBool() && result.contains("available")) {
        // A button can change the level while the full settings query runs.
        const int volume = readDeviceVolume();
        if (volume >= 0 && result.contains("volume")) result.insert("volume", volume);
        m_state = result;
        emit stateChanged();
    }
    if (operation == QStringLiteral("set_zone") && result.value("ok").toBool()) {
        qputenv("TZ", result.value("timezone").toString().toUtf8());
#ifdef Q_OS_UNIX
        ::tzset();
#endif
    }
    emit completed(operation, result);
}

bool DeviceSettingsBackend::sessionAction(const QString &action) {
    const QString requested = action == "native-recovery" ? QStringLiteral("recovery") : action;
    if (!supervised() || (requested != "restart" && requested != "recovery"
            && requested != "shutdown" && requested != "reboot")) return false;
    QSaveFile file(qEnvironmentVariable("TATER_TUBE_SESSION_ACTION"));
    if (!file.open(QIODevice::WriteOnly) || file.write(requested.toUtf8()) < 0 || !file.commit())
        return false;
    QCoreApplication::quit();
    return true;
}
