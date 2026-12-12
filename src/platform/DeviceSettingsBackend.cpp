#include "DeviceSettingsBackend.h"
#include <QCoreApplication>
#include <QFileInfo>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QTimer>
#include <ctime>

DeviceSettingsBackend::DeviceSettingsBackend(QObject *parent) : QObject(parent),
    m_helper(qEnvironmentVariable("TATER_TUBE_DEVICE_HELPER")) {
    if (available()) {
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
    QPointer<QProcess> process = m_process;
    if (process && process->state() != QProcess::NotRunning) {
        process->terminate();
        if (!process->waitForFinished(500) && process) {
            process->kill();
            process->waitForFinished(1000);
        }
    }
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
