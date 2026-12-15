#include "DeviceSettingsBackend.h"
#include "RuntimePlatform.h"
#include <QCoreApplication>
#include <QFileInfo>
#include <QFile>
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
    m_ledRoot(ledRoot), m_blankFlag(blankFlag), m_systemRoot(systemRoot) {
    m_lightingTimer.setSingleShot(true);
    m_lightingTimer.setInterval(120);
    connect(&m_lightingTimer, &QTimer::timeout, this, &DeviceSettingsBackend::applyThemeLighting);
    if (available()) {
        const QDir system(m_systemRoot);
        m_resumeToken = readDeviceFile(system.filePath("run/muos/input_resume"));
        m_idleStamp = QFileInfo(system.filePath("run/muos/idle_state")).lastModified().toMSecsSinceEpoch();
        m_wasIdle = displayIdle();
        m_powerTimer.setInterval(2000);
        connect(&m_powerTimer, &QTimer::timeout, this, &DeviceSettingsBackend::refreshPowerState);
        m_powerTimer.start();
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

bool DeviceSettingsBackend::suspending() const {
    // On externally powered and H700 handhelds Qt can keep running during sleep.
    return QFileInfo::exists(m_blankFlag)
        || QFileInfo::exists(QDir(m_systemRoot).filePath("run/muos/suspend_cpu_gov"));
}

bool DeviceSettingsBackend::displayIdle() const {
    return QFileInfo::exists(QDir(m_systemRoot).filePath("run/muos/is_idle"));
}

void DeviceSettingsBackend::refreshPowerState() {
    if (suspending()) {
        m_lightingWasBlank = true;
        return;
    }
    const QDir system(m_systemRoot);
    const auto resume = readDeviceFile(system.filePath("run/muos/input_resume"));
    if (!resume.isEmpty() && resume != m_resumeToken) {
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
    m_activityThrottle.start();
    const QDir system(m_systemRoot);
    QFile activity(system.filePath("run/muos/input_activity"));
    if (activity.open(QIODevice::WriteOnly | QIODevice::Truncate))
        activity.write(QByteArray::number(QDateTime::currentMSecsSinceEpoch()));
    restoreActiveGovernor();
    if (!displayIdle()) return;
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
    const QByteArray board = readDeviceFile(system.filePath("opt/muos/device/config/board/name"));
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
    m_themeLighting = value;
    m_lightingTimer.start();
    return true;
}

void DeviceSettingsBackend::refreshThemeLighting() {
    if (m_themeLighting.isEmpty()) return;
    const int brightness = m_themeLighting.value("enabled").toBool()
        ? m_themeLighting.value("brightness").toInt() : 0;
    const int expectedScale = (brightness * 255 / 100) * 60 / 255;
    const QString expectedColor = m_themeLighting.value("color").toString().mid(1);
    const bool changed = themeLightingBackend() == QStringLiteral("sysfs")
        && (readDeviceFile(m_ledRoot + "/max_scale").toInt() != expectedScale
            || QString::fromUtf8(readDeviceFile(m_ledRoot + "/effect_rgb_hex_m")).toUpper() != expectedColor);
    // Serial rings have no readback. muOS leaves this marker for several
    // seconds after wake, even if Qt was frozen throughout the blank period.
    const QFileInfo wake(QDir(m_systemRoot).filePath("run/muos/recent_wake"));
    const qint64 stamp = wake.exists() ? wake.lastModified().toMSecsSinceEpoch() : 0;
    const bool woke = stamp && stamp != m_lightingWakeStamp;
    m_lightingWakeStamp = stamp;
    if (m_lightingWasBlank || changed || woke) m_lightingTimer.start();
    m_lightingWasBlank = false;
}

void DeviceSettingsBackend::applyThemeLighting() {
    if (m_themeLighting.isEmpty() || !themeLightingAvailable()) return;
    if (suspending() || displayIdle()) {
        m_lightingWasBlank = true;
        return;
    }
    // Lighting must never occupy the Wi-Fi/Bluetooth/settings request queue.
    // Keep only the latest color while an earlier update is in flight.
    if (m_lightingProcess) return;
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
