#include "AppCore.h"
#include "platform/HandheldUpdate.h"
#include <algorithm>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QSaveFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QJSValue>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QUrl>
#include <QVariantMap>
#include <QDebug>
#include <QRegularExpression>
#include <QSet>
#include <QStandardPaths>
#include <QTemporaryFile>
#include <QTime>
#include <QTimer>
#include <QUuid>
#include <QQmlContext>
#include <QtConcurrent/QtConcurrent>

namespace {
constexpr const char *kDefaultUpdateManifestUrl =
    "https://github.com/TaterTotterson/Tater-Tube-Retro/releases/download/pi-stable/update-manifest.json";
constexpr const char *kPiUpdateHelper = "/usr/local/sbin/240mp-update";
constexpr const char *kSshControlHelper = "/usr/local/sbin/240mp-ssh-control";
constexpr const char *kBluetoothControlHelper = "/usr/local/sbin/240mp-bluetooth-control";
constexpr const char *kArgonFanControlHelper = "/usr/local/sbin/240mp-argon-fan-control";

int compareVersions(const QString &left, const QString &right)
{
    const QStringList leftParts = left.split(QRegularExpression("[^0-9]+"), Qt::SkipEmptyParts);
    const QStringList rightParts = right.split(QRegularExpression("[^0-9]+"), Qt::SkipEmptyParts);
    const int count = std::max(leftParts.size(), rightParts.size());

    for (int i = 0; i < count; ++i) {
        const int l = i < leftParts.size() ? leftParts[i].toInt() : 0;
        const int r = i < rightParts.size() ? rightParts[i].toInt() : 0;
        if (l < r) return -1;
        if (l > r) return 1;
    }

    return QString::compare(left, right, Qt::CaseInsensitive);
}

QVariant jsonFriendlyVariant(const QVariant &value)
{
    if (value.metaType() == QMetaType::fromType<QJSValue>())
        return jsonFriendlyVariant(value.value<QJSValue>().toVariant());

    if (value.metaType().id() == QMetaType::QVariantList) {
        QVariantList normalized;
        const QVariantList list = value.toList();
        normalized.reserve(list.size());
        for (const QVariant &item : list)
            normalized.append(jsonFriendlyVariant(item));
        return normalized;
    }

    if (value.metaType().id() == QMetaType::QVariantMap) {
        QVariantMap normalized;
        const QVariantMap map = value.toMap();
        for (auto it = map.constBegin(); it != map.constEnd(); ++it)
            normalized.insert(it.key(), jsonFriendlyVariant(it.value()));
        return normalized;
    }

    return value;
}

QJsonValue jsonValueFromVariant(const QVariant &value)
{
    return QJsonValue::fromVariant(jsonFriendlyVariant(value));
}

QString settingDebugValue(const QVariant &value)
{
    const QJsonValue jsonValue = jsonValueFromVariant(value);
    if (jsonValue.isArray())
        return QString::fromUtf8(QJsonDocument(jsonValue.toArray()).toJson(QJsonDocument::Compact));
    if (jsonValue.isObject())
        return QString::fromUtf8(QJsonDocument(jsonValue.toObject()).toJson(QJsonDocument::Compact));
    return jsonValue.toVariant().toString();
}

bool truthyValue(const QString &value)
{
    const QString normalized = value.trimmed().toLower();
    return normalized == "1" || normalized == "true" || normalized == "yes" ||
           normalized == "on";
}

QString cleanTaterAssistantFirstName(const QString &value)
{
    QString firstName = value.simplified().section(QLatin1Char(' '), 0, 0);
    if (!firstName.isEmpty())
        firstName[0] = firstName[0].toUpper();
    return firstName;
}

QString taterAssistantNameFromObject(const QJsonObject &object)
{
    const QStringList directKeys{
        QStringLiteral("assistant_name"),
        QStringLiteral("assistantName"),
    };
    for (const QString &key : directKeys) {
        const QString name = cleanTaterAssistantFirstName(object.value(key).toString());
        if (!name.isEmpty())
            return name;
    }

    const QJsonObject assistant = object.value(QStringLiteral("assistant")).toObject();
    const QStringList assistantKeys{
        QStringLiteral("first_name"),
        QStringLiteral("firstName"),
        QStringLiteral("name"),
    };
    for (const QString &key : assistantKeys) {
        const QString name = cleanTaterAssistantFirstName(assistant.value(key).toString());
        if (!name.isEmpty())
            return name;
    }
    return {};
}

QString cleanTaterActivitySlug(const QString &value, const QString &fallback)
{
    QString slug = value.trimmed().toLower();
    slug.replace(QRegularExpression(QStringLiteral("[^a-z0-9_-]+")),
                 QStringLiteral("_"));
    slug.remove(QRegularExpression(QStringLiteral("^_+|_+$")));
    return slug.left(64).isEmpty() ? fallback : slug.left(64);
}

QString taterSourceForModule(const QString &moduleId)
{
    static const QMap<QString, QString> sources{
        {QStringLiteral("com.240mp.usenet"), QStringLiteral("the_tube")},
        {QStringLiteral("com.240mp.ota"), QStringLiteral("over_the_air")},
        {QStringLiteral("com.240mp.youtube_playlist"), QStringLiteral("public_access")},
        {QStringLiteral("com.240mp.audio_tapes"), QStringLiteral("tape_deck")},
        {QStringLiteral("com.240mp.retro"), QStringLiteral("game_center")},
        {QStringLiteral("com.240mp.moonlight"), QStringLiteral("pc_link")},
        {QStringLiteral("com.tater.picks"), QStringLiteral("tater_picks")},
    };
    return sources.value(moduleId, QStringLiteral("tater_tube"));
}

QVariantMap parseSshControlOutput(const QString &output)
{
    QVariantMap result{
        {"available", false},
        {"enabled", false},
        {"active", false}
    };

    const QStringList lines = output.split('\n', Qt::SkipEmptyParts);
    for (const QString &line : lines) {
        const int eq = line.indexOf('=');
        if (eq <= 0)
            continue;

        const QString key = line.left(eq).trimmed();
        const QString value = line.mid(eq + 1).trimmed();
        if (key == "available" || key == "enabled" || key == "active")
            result[key] = truthyValue(value);
    }

    return result;
}

QString sshControlMessage(const QVariantMap &info)
{
    if (!info.value("available").toBool())
        return QStringLiteral("SSH SERVICE IS NOT AVAILABLE.");
    if (info.value("enabled").toBool() && info.value("active").toBool())
        return QStringLiteral("SSH IS ON.");
    if (info.value("enabled").toBool())
        return QStringLiteral("SSH IS ENABLED BUT NOT RUNNING.");
    return QStringLiteral("SSH IS OFF.");
}

QVariantMap runSshControl(const QString &action)
{
    if (RuntimePlatform::steamBuild()) return {{"available", false}};
    QVariantMap result{
        {"ok", false},
        {"available", false},
        {"enabled", false},
        {"active", false},
        {"message", "SSH CONTROL IS NOT AVAILABLE ON THIS SYSTEM."}
    };

#ifndef Q_OS_LINUX
    Q_UNUSED(action);
    return result;
#else
    const QFileInfo helperInfo(QString::fromUtf8(kSshControlHelper));
    if (!helperInfo.exists() || !helperInfo.isExecutable())
        return result;

    const QFileInfo sudoInfo("/usr/bin/sudo");
    const QString sudoPath = sudoInfo.exists() ? QStringLiteral("/usr/bin/sudo")
                                               : QStringLiteral("sudo");
    const QStringList args{
        QStringLiteral("-n"),
        QString::fromUtf8(kSshControlHelper),
        action
    };

    QProcess process;
    process.start(sudoPath, args);
    if (!process.waitForStarted(1000)) {
        result["message"] = "COULD NOT START SSH CONTROL HELPER.";
        return result;
    }

    if (!process.waitForFinished(10000)) {
        process.kill();
        process.waitForFinished(1000);
        result["message"] = "SSH CONTROL HELPER TIMED OUT.";
        return result;
    }

    const QString output = QString::fromUtf8(process.readAllStandardOutput());
    const QString errorOutput = QString::fromUtf8(process.readAllStandardError()).trimmed();
    const QVariantMap parsedStatus = parseSshControlOutput(output);
    for (auto it = parsedStatus.constBegin(); it != parsedStatus.constEnd(); ++it)
        result.insert(it.key(), it.value());

    const bool ok = process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0;
    result["ok"] = ok;
    result["message"] = ok ? sshControlMessage(result)
                           : (errorOutput.isEmpty()
                                  ? QStringLiteral("SSH CONTROL HELPER FAILED.")
                                  : errorOutput.toUpper());
    return result;
#endif
}

QVariantMap parseBluetoothControlOutput(const QString &output)
{
    QVariantMap result{
        {"available", false},
        {"enabled", false},
        {"active", false},
        {"powered", false},
        {"discovering", false}
    };
    QVariantList devices;

    const QStringList lines = output.split('\n', Qt::SkipEmptyParts);
    for (const QString &line : lines) {
        if (line.startsWith(QStringLiteral("device\t"))) {
            const QStringList parts = line.split('\t');
            if (parts.size() < 7)
                continue;

            const bool bonded = truthyValue(parts.value(6));
            const bool paired = truthyValue(parts.value(3)) || bonded;
            const bool trusted = truthyValue(parts.value(4));
            const bool connected = truthyValue(parts.value(5));
            QString status = QStringLiteral("PAIR");
            if (connected)
                status = QStringLiteral("CONNECTED");
            else if (paired)
                status = QStringLiteral("CONNECT");
            else if (trusted)
                status = QStringLiteral("PAIR AGAIN");

            devices.append(QVariantMap{
                {"address", parts.value(1)},
                {"name", parts.value(2).isEmpty() ? parts.value(1) : parts.value(2)},
                {"paired", paired},
                {"bonded", bonded},
                {"trusted", trusted},
                {"connected", connected},
                {"status", status}
            });
            continue;
        }

        const int eq = line.indexOf('=');
        if (eq <= 0)
            continue;

        const QString key = line.left(eq).trimmed();
        const QString value = line.mid(eq + 1).trimmed();
        if (key == "available" || key == "enabled" || key == "active" ||
            key == "powered" || key == "discovering") {
            result[key] = truthyValue(value);
        } else if (key == "message") {
            result[key] = value;
        }
    }

    result["devices"] = devices;
    return result;
}

QString bluetoothControlMessage(const QVariantMap &info, const QString &action)
{
    if (!info.value("available").toBool())
        return QStringLiteral("BLUETOOTH IS NOT AVAILABLE.");

    if (action == QStringLiteral("scan")) {
        const int count = info.value("devices").toList().size();
        return count == 0
            ? QStringLiteral("NO CONTROLLERS FOUND.")
            : QStringLiteral("FOUND %1 CONTROLLER%2.").arg(count).arg(count == 1 ? QString() : QStringLiteral("S"));
    }

    if (action == QStringLiteral("pair-connect"))
        return QStringLiteral("CONTROLLER READY.");
    if (action == QStringLiteral("connect"))
        return QStringLiteral("CONTROLLER CONNECTED.");
    if (action == QStringLiteral("forget"))
        return QStringLiteral("CONTROLLER FORGOTTEN.");

    if (info.value("enabled").toBool() && info.value("active").toBool() &&
        info.value("powered").toBool()) {
        return QStringLiteral("BLUETOOTH IS ON.");
    }
    if (info.value("enabled").toBool() || info.value("active").toBool())
        return QStringLiteral("BLUETOOTH IS ENABLED.");
    return QStringLiteral("BLUETOOTH IS OFF.");
}

QVariantMap runBluetoothControl(const QStringList &helperArgs, int timeoutMs = 15000)
{
    if (RuntimePlatform::steamBuild()) return {{"available", false}};
    const QString action = helperArgs.isEmpty() ? QStringLiteral("status") : helperArgs.first();
    QVariantMap result{
        {"ok", false},
        {"available", false},
        {"enabled", false},
        {"active", false},
        {"powered", false},
        {"discovering", false},
        {"devices", QVariantList{}},
        {"message", "BLUETOOTH CONTROL IS NOT AVAILABLE ON THIS SYSTEM."}
    };

#ifndef Q_OS_LINUX
    Q_UNUSED(helperArgs);
    Q_UNUSED(timeoutMs);
    return result;
#else
    const QFileInfo helperInfo(QString::fromUtf8(kBluetoothControlHelper));
    if (!helperInfo.exists() || !helperInfo.isExecutable())
        return result;

    const QFileInfo sudoInfo("/usr/bin/sudo");
    const QString sudoPath = sudoInfo.exists() ? QStringLiteral("/usr/bin/sudo")
                                               : QStringLiteral("sudo");
    QStringList args{
        QStringLiteral("-n"),
        QString::fromUtf8(kBluetoothControlHelper)
    };
    args.append(helperArgs);

    QProcess process;
    process.start(sudoPath, args);
    if (!process.waitForStarted(1000)) {
        result["message"] = "COULD NOT START BLUETOOTH CONTROL HELPER.";
        return result;
    }

    if (!process.waitForFinished(timeoutMs)) {
        process.kill();
        process.waitForFinished(1000);
        result["message"] = "BLUETOOTH CONTROL HELPER TIMED OUT.";
        return result;
    }

    const QString output = QString::fromUtf8(process.readAllStandardOutput());
    const QString errorOutput = QString::fromUtf8(process.readAllStandardError()).trimmed();
    const QVariantMap parsedStatus = parseBluetoothControlOutput(output);
    for (auto it = parsedStatus.constBegin(); it != parsedStatus.constEnd(); ++it)
        result.insert(it.key(), it.value());

    const bool ok = process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0;
    result["ok"] = ok;
    result["message"] = ok ? bluetoothControlMessage(result, action)
                           : (errorOutput.isEmpty()
                                  ? QStringLiteral("BLUETOOTH CONTROL HELPER FAILED.")
                                  : errorOutput.toUpper());
    return result;
#endif
}

int boundedFanSpeed(int speed)
{
    return std::clamp(speed, 0, 100);
}

QVariantMap parseArgonFanControlOutput(const QString &output)
{
    QVariantMap result{
        {"available", false},
        {"detected", false},
        {"active", false},
        {"mode", "auto"},
        {"speed", 0},
        {"fan", 0},
        {"temp", QVariant{}}
    };

    bool sawDetected = false;
    const QStringList lines = output.split('\n', Qt::SkipEmptyParts);
    for (const QString &line : lines) {
        const int eq = line.indexOf('=');
        if (eq <= 0)
            continue;

        const QString key = line.left(eq).trimmed();
        const QString value = line.mid(eq + 1).trimmed();
        if (key == "available" || key == "active") {
            result[key] = truthyValue(value);
        } else if (key == "detected") {
            result[key] = truthyValue(value);
            sawDetected = true;
        } else if (key == "mode") {
            result[key] = value;
        } else if (key == "speed" || key == "fan") {
            result[key] = boundedFanSpeed(value.toInt());
        } else if (key == "temp") {
            bool ok = false;
            const double temp = value.toDouble(&ok);
            if (ok)
                result[key] = temp;
        } else if (key == "message") {
            result[key] = value;
        }
    }

    if (!sawDetected)
        result["detected"] = result.value("available").toBool();

    return result;
}

QString argonFanDisplayValue(const QVariantMap &info)
{
    if (!info.value("available").toBool())
        return QStringLiteral("N/A");

    const QString mode = info.value("mode", QStringLiteral("auto")).toString().toLower();
    if (mode == QStringLiteral("off"))
        return QStringLiteral("OFF");
    if (mode == QStringLiteral("fixed"))
        return QStringLiteral("%1%").arg(boundedFanSpeed(info.value("speed").toInt()));
    return QStringLiteral("AUTO");
}

QString normalizeArgonFanMode(const QString &raw)
{
    QString mode = raw.trimmed().toLower();
    mode.remove(QChar('%'));
    if (mode == QStringLiteral("automatic"))
        mode = QStringLiteral("auto");
    if (mode == QStringLiteral("0"))
        mode = QStringLiteral("off");
    if (mode == QStringLiteral("auto") || mode == QStringLiteral("off"))
        return mode;

    bool ok = false;
    const int speed = mode.toInt(&ok);
    if (ok)
        return QString::number(boundedFanSpeed(speed));

    return QStringLiteral("auto");
}

QString argonFanControlMessage(const QVariantMap &info)
{
    if (!info.value("available").toBool())
        return info.value("message", QStringLiteral("ARGON FAN CONTROL IS NOT AVAILABLE.")).toString();

    const QString display = argonFanDisplayValue(info);
    const QString hardwareMessage = info.value("message").toString().trimmed();
    if (!info.value("detected", true).toBool() && !hardwareMessage.isEmpty())
        return QStringLiteral("ARGON FAN %1. %2").arg(display, hardwareMessage);

    const double temp = info.value("temp").toDouble();
    if (info.contains("temp") && temp > 0.0)
        return QStringLiteral("ARGON FAN %1. CPU %2 C.").arg(display).arg(temp, 0, 'f', 1);
    return QStringLiteral("ARGON FAN %1.").arg(display);
}

QVariantMap runArgonFanControl(const QStringList &helperArgs)
{
    if (RuntimePlatform::steamBuild()) return {{"available", false}};
    QVariantMap result{
        {"ok", false},
        {"available", false},
        {"detected", false},
        {"active", false},
        {"mode", "auto"},
        {"speed", 0},
        {"fan", 0},
        {"display", "N/A"},
        {"message", "ARGON FAN CONTROL IS NOT AVAILABLE ON THIS SYSTEM."}
    };

#ifndef Q_OS_LINUX
    Q_UNUSED(helperArgs);
    return result;
#else
    const QFileInfo helperInfo(QString::fromUtf8(kArgonFanControlHelper));
    if (!helperInfo.exists() || !helperInfo.isExecutable())
        return result;

    const QFileInfo sudoInfo("/usr/bin/sudo");
    const QString sudoPath = sudoInfo.exists() ? QStringLiteral("/usr/bin/sudo")
                                               : QStringLiteral("sudo");
    QStringList args{
        QStringLiteral("-n"),
        QString::fromUtf8(kArgonFanControlHelper)
    };
    args.append(helperArgs);

    QProcess process;
    process.start(sudoPath, args);
    if (!process.waitForStarted(1000)) {
        result["message"] = "COULD NOT START ARGON FAN HELPER.";
        return result;
    }

    if (!process.waitForFinished(10000)) {
        process.kill();
        process.waitForFinished(1000);
        result["message"] = "ARGON FAN HELPER TIMED OUT.";
        return result;
    }

    const QString output = QString::fromUtf8(process.readAllStandardOutput());
    const QString errorOutput = QString::fromUtf8(process.readAllStandardError()).trimmed();
    const QVariantMap parsedStatus = parseArgonFanControlOutput(output);
    for (auto it = parsedStatus.constBegin(); it != parsedStatus.constEnd(); ++it)
        result.insert(it.key(), it.value());

    const bool ok = process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0;
    const QString helperMessage = result.value("message").toString();
    const bool smbusMissing = helperMessage.contains(QStringLiteral("SMBUS"),
                                                     Qt::CaseInsensitive);
    if (ok)
        result["available"] = result.value("available").toBool() || !smbusMissing;

    result["ok"] = ok;
    result["display"] = argonFanDisplayValue(result);
    result["message"] = ok ? argonFanControlMessage(result)
                           : (errorOutput.isEmpty()
                                  ? QStringLiteral("ARGON FAN HELPER FAILED.")
                                  : errorOutput.toUpper());
    return result;
#endif
}
}

AppCore::AppCore(const QString &appRoot, const QString &dataRoot, QObject *parent)
    : QObject(parent), m_appRoot(appRoot), m_dataRoot(dataRoot)
{
    m_updateNetwork = new QNetworkAccessManager(this);
    if (handheldBuild()) {
        m_handheldUpdateTimer = new QTimer(this);
        m_handheldUpdateTimer->setInterval(250);
        connect(m_handheldUpdateTimer, &QTimer::timeout, this, &AppCore::pollHandheldUpdate);
        m_handheldUpdateTimer->start();
    }
    m_taterRecommendationsTimer = new QTimer(this);
    m_taterRecommendationsTimer->setInterval(5 * 60 * 1000);
    connect(m_taterRecommendationsTimer, &QTimer::timeout,
            this, &AppCore::refreshTaterRecommendations);
    m_taterRecommendationsTimer->start();
    m_taterRecommendationsRetryTimer = new QTimer(this);
    m_taterRecommendationsRetryTimer->setSingleShot(true);
    m_taterRecommendationsRetryTimer->setInterval(5000);
    connect(m_taterRecommendationsRetryTimer, &QTimer::timeout,
            this, &AppCore::refreshTaterRecommendations);
    QTimer::singleShot(2000, this, &AppCore::refreshTaterRecommendations);
    m_taterNarrationPollTimer = new QTimer(this);
    m_taterNarrationPollTimer->setSingleShot(true);
    m_taterNarrationPollTimer->setInterval(250);
    connect(m_taterNarrationPollTimer, &QTimer::timeout,
            this, &AppCore::pollTaterNarrationRequest);
    QTimer::singleShot(3500, this, &AppCore::sendTaterStartupActivity);

    QDir modulesDir(appRoot + "/modules");
    const QStringList dirs = modulesDir.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    for (const QString &folder : dirs) {
        QString manifestPath = modulesDir.absoluteFilePath(folder + "/manifest.json");
        QFile f(manifestPath);
        if (!f.open(QIODevice::ReadOnly)) continue;
        QJsonParseError err;
        QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &err);
        if (err.error != QJsonParseError::NoError || !doc.isObject()) {
            qWarning("[AppCore] Bad manifest.json in %s: %s",
                     qPrintable(folder), qPrintable(err.errorString()));
            continue;
        }
        QJsonObject manifest = doc.object();
        QString id       = manifest["id"].toString();
        // Older overlays can leave retired manifests behind after an update.
        if (id == "com.240mp.emby_jellyfin" || id == "com.240mp.local_files") continue;
        QString entryQml = manifest["entry_point_qml"].toString();
        if (id.isEmpty() || entryQml.isEmpty()) {
            qWarning("[AppCore] Skipping %s: manifest missing 'id' or 'entry_point_qml'",
                     qPrintable(folder));
            continue;
        }
        ModuleEntry m;
        m.id       = id;
        m.name     = manifest["name"].toString();
        m.folder   = folder;
        m.entryQml = entryQml;
        m.iconRel  = manifest["icon"].toString();
        m.order    = manifest["order"].toInt(1000);
        m.settings = manifest["settings"].toArray().toVariantList();
        m_modules.append(m);
        qDebug("[AppCore] Loaded manifest: %s", qPrintable(id));
    }

    std::stable_sort(m_modules.begin(), m_modules.end(),
                     [](const ModuleEntry &left, const ModuleEntry &right) {
                         if (left.order != right.order)
                             return left.order < right.order;
                         return QString::compare(left.name, right.name, Qt::CaseInsensitive) < 0;
                     });
}

// ---------------------------------------------------------------------------
// Config helpers
// ---------------------------------------------------------------------------

QJsonObject AppCore::loadConfig() const {
    QFile f(m_dataRoot + "/config.json");
    if (f.open(QIODevice::ReadOnly)) {
        QJsonParseError err;
        QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &err);
        if (err.error == QJsonParseError::NoError && doc.isObject())
            return doc.object();
    }
    // Return a sensible default if the file is missing or corrupt
    return QJsonObject{
        {"app", QJsonObject{
            {"color_scheme", "Off Air"},
            {"off_air_highlight_color", "Orange"}
        }},
        {"modules", QJsonObject{}}
    };
}

bool AppCore::saveConfig(const QJsonObject &config) const {
    QSaveFile f(m_dataRoot + "/config.json");
    if (!f.open(QIODevice::WriteOnly)) {
        qWarning("[AppCore] Could not write config.json: %s", qPrintable(f.errorString()));
        return false;
    }
    const QByteArray data = QJsonDocument(config).toJson(QJsonDocument::Indented);
    return f.write(data) == data.size() && f.commit();
}

// ---------------------------------------------------------------------------
// Q_INVOKABLE slots
// ---------------------------------------------------------------------------

void AppCore::scan_for_modules() {
    QJsonObject config = loadConfig();
    QJsonObject modulesConfig = config["modules"].toObject();

    QVariantList displayData;
    for (const auto &m : m_modules) {
        // Respect "enabled" setting; fall back to manifest default, then true
        QJsonObject mCfg = modulesConfig[m.id].toObject();
        bool manifestDefault = true;
        for (const auto &sv : m.settings) {
            QVariantMap s = sv.toMap();
            if (s["key"].toString() == "enabled") {
                manifestDefault = s["default"].toString().toUpper() != "OFF";
                break;
            }
        }
        bool enabled = mCfg.contains("enabled") ? mCfg["enabled"].toBool(true) : manifestDefault;
        if (!enabled) {
            qDebug("[AppCore] Module disabled: %s", qPrintable(m.name));
            continue;
        }
        // entry_point is a path relative to APP_ROOT
        QString entryPoint = QStringLiteral("modules/%1/%2").arg(m.folder, m.entryQml);
        QVariantMap entry;
        entry["id"]          = m.id;
        entry["name"]        = m.name;
        entry["entry_point"] = entryPoint;
        displayData.append(entry);
        qDebug("[AppCore] Module: %s -> %s", qPrintable(m.name), qPrintable(entryPoint));
    }
    emit modulesLoaded(displayData);
}

QVariant AppCore::get_settings() {
    return loadConfig().toVariantMap();
}

QVariant AppCore::get_setting(const QString &moduleId, const QString &key) {
    QJsonObject config = loadConfig();
    QJsonObject target;
    if (moduleId.isEmpty())
        target = config["app"].toObject();
    else
        target = config["modules"].toObject()[moduleId].toObject();
    return target[key].toVariant();
}

QStringList AppCore::menuSoundPacks() {
    // The first pack is the default for fresh installs and unknown settings.
    return {"Sunset Arcade", "Channel 03", "Star Cadet",
            "Soft Touch", "Rental Night", "Haunted Tape"};
}

QString AppCore::menuSoundPack() const {
    const auto packs = menuSoundPacks();
    const auto saved = loadConfig()["app"].toObject()["menu_sound_pack"]
                           .toString().trimmed().replace('-', ' ');
    for (const auto &pack : packs) {
        if (pack.compare(saved, Qt::CaseInsensitive) == 0)
            return pack;
    }
    return packs.first();
}

QString AppCore::taterPicksTitle() const {
    const QString firstName = cleanTaterAssistantFirstName(
        m_taterRecommendationBatch.value(QStringLiteral("assistant_name")).toString());
    if (firstName.isEmpty())
        return QStringLiteral("Tater's Picks");
    return QStringLiteral("%1's Picks").arg(firstName);
}

QString AppCore::taterServerToken() const {
    QJsonObject config = loadConfig();
    const QJsonObject module =
        config["modules"].toObject()["com.240mp.usenet"].toObject();
    return module["tater_server_token"].toString().trimmed();
}

QString AppCore::taterServerApiUrl(const QString &path) const {
    QJsonObject config = loadConfig();
    const QJsonObject module =
        config["modules"].toObject()["com.240mp.usenet"].toObject();
    QString serverUrl = module["tater_server_url"].toString().trimmed();
    if (serverUrl.isEmpty())
        return {};
    if (!serverUrl.contains(QStringLiteral("://")))
        serverUrl.prepend(QStringLiteral("http://"));
    while (serverUrl.endsWith('/'))
        serverUrl.chop(1);
    if (serverUrl.endsWith(QStringLiteral("/api"), Qt::CaseInsensitive))
        serverUrl.chop(4);
    return serverUrl + QStringLiteral("/api/") + path;
}

void AppCore::scheduleTaterRecommendationsRetry() {
    if (m_taterRecommendationsRetryTimer &&
        !m_taterRecommendationsRetryTimer->isActive()) {
        const int retryDelayMs =
            qMin(60000, 5000 * (1 << qMin(m_taterRecommendationsRetryAttempts, 3)));
        m_taterRecommendationsRetryAttempts =
            qMin(m_taterRecommendationsRetryAttempts + 1, 4);
        m_taterRecommendationsRetryTimer->setInterval(retryDelayMs);
        m_taterRecommendationsRetryTimer->start();
    }
}

void AppCore::refreshTaterRecommendations() {
    if (m_taterRecommendationsRequestInFlight)
        return;

    const QString token = taterServerToken();
    const QString endpoint =
        taterServerApiUrl(QStringLiteral("tater/recommendations?profile_id=household&retro=1"));
    if (token.isEmpty() || endpoint.isEmpty()) {
        emit taterGamePicksReceived({});
        if (!m_taterRecommendations.isEmpty() || !m_taterRecommendationBatch.isEmpty()) {
            m_taterRecommendations.clear();
            m_taterRecommendationBatch.clear();
            emit taterRecommendationsChanged();
        }
        scheduleTaterRecommendationsRetry();
        return;
    }

    m_taterRecommendationsRequestInFlight = true;
    QNetworkRequest request{QUrl(endpoint)};
    request.setTransferTimeout(15000);
    request.setRawHeader("Accept", "application/json");
    request.setRawHeader("Authorization", QByteArray("Bearer ") + token.toUtf8());
    QNetworkReply *reply = m_updateNetwork->get(request);
    connect(reply, &QNetworkReply::finished, this, [this, reply, token, endpoint]() {
        const QByteArray body = reply->readAll();
        const QNetworkReply::NetworkError networkError = reply->error();
        const QString networkErrorText = reply->errorString();
        const int status =
            reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const bool ok = networkError == QNetworkReply::NoError
            && status >= 200 && status < 300;
        m_taterRecommendationsRequestInFlight = false;
        reply->deleteLater();
        if (token != taterServerToken() ||
            endpoint != taterServerApiUrl(QStringLiteral("tater/recommendations?profile_id=household&retro=1"))) {
            refreshTaterRecommendations();
            return;
        }
        if (!ok) {
            qWarning("[AppCore] Tater recommendations request failed "
                     "(HTTP %d, network %d: %s)",
                     status, static_cast<int>(networkError),
                     qPrintable(networkErrorText));
            if (status == 401) emit taterGamePicksReceived({});
            if (status == 401 &&
                (!m_taterRecommendations.isEmpty() || !m_taterRecommendationBatch.isEmpty())) {
                m_taterRecommendations.clear();
                m_taterRecommendationBatch.clear();
                emit taterRecommendationsChanged();
            }
            if (status != 401)
                scheduleTaterRecommendationsRetry();
            return;
        }
        QJsonParseError parseError;
        const QJsonDocument document = QJsonDocument::fromJson(body, &parseError);
        if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
            qWarning("[AppCore] Tater recommendations response was invalid");
            scheduleTaterRecommendationsRetry();
            return;
        }
        if (m_taterRecommendationsRetryTimer)
            m_taterRecommendationsRetryTimer->stop();
        m_taterRecommendationsRetryAttempts = 0;
        const QJsonObject envelope = document.object();
        const QJsonObject data = envelope.value("data").toObject();
        QJsonArray itemArray = data.value(QStringLiteral("items")).toArray();
        if (itemArray.isEmpty())
            itemArray = data.value(QStringLiteral("recommendations")).toArray();

        QJsonObject batchObject = data.value(QStringLiteral("batch")).toObject();
        const QString bootBatchId = data.value(QStringLiteral("boot_batch_id")).toString().trimmed();
        if (!bootBatchId.isEmpty())
            batchObject[QStringLiteral("boot_batch_id")] = bootBatchId;
        QString assistantName = taterAssistantNameFromObject(batchObject);
        if (assistantName.isEmpty())
            assistantName = taterAssistantNameFromObject(data);
        if (assistantName.isEmpty())
            assistantName = taterAssistantNameFromObject(envelope);
        if (!assistantName.isEmpty())
            batchObject[QStringLiteral("assistant_name")] = assistantName;

        const QVariantList items = itemArray.toVariantList();
        const QVariantMap batch = batchObject.toVariantMap();
        // An absent field means a legacy server or a household without Core.
        // An explicitly empty list means there are no more eligible picks.
        const auto games = data.value(QStringLiteral("game_picks"));
        emit taterGamePicksReceived(games.isArray() ? games.toVariant() : QVariant());
        if (items != m_taterRecommendations || batch != m_taterRecommendationBatch) {
            m_taterRecommendations = items;
            m_taterRecommendationBatch = batch;
            emit taterRecommendationsChanged();
        }
        maybeRequestTaterBootGreeting();
    });
}

// Separate from the regular player's feed. Only send pick IDs, in display
// order. Older servers and unconfigured Cores leave the original art intact.
void AppCore::requestRetroPickArt(const QString &batchId, const QStringList &watches,
                                  const QStringList &games, bool warm) {
    if ((watches.isEmpty() && games.isEmpty()) || (warm && m_retroArtReply))
        return;
    const auto endpoint = taterServerApiUrl(QStringLiteral("tater/retro/pick-art"));
    const auto token = taterServerToken();
    if (endpoint.isEmpty() || token.isEmpty())
        return;
    if (m_retroArtReply) {
        m_retroArtReply->disconnect(this);
        m_retroArtReply->abort();
        m_retroArtReply->deleteLater();
    }
    QNetworkRequest request{QUrl(endpoint)};
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    request.setRawHeader("Authorization", "Bearer " + token.toUtf8());
    request.setTransferTimeout(6000);
    const QJsonObject body{{"profile_id", "household"}, {"batch_id", batchId},
                           {"watch_ids", QJsonArray::fromStringList(watches.mid(0, 12))},
                           {"game_ids", QJsonArray::fromStringList(games.mid(0, 3))},
                           {"warm", warm}};
    auto *reply = m_retroArtReply = m_updateNetwork->post(request, QJsonDocument(body).toJson(QJsonDocument::Compact));
    connect(reply, &QNetworkReply::readyRead, this, [reply]() {
        if (reply->bytesAvailable() > 192 * 1024) reply->abort();
    });
    connect(reply, &QNetworkReply::finished, this,
            [this, reply, warm, batchId, watch = watches.value(0), game = games.value(0), token]() {
        m_retroArtReply = nullptr;
        reply->deleteLater();
        if (warm || token != taterServerToken()) return;
        QJsonObject data;
        if (reply->error() == QNetworkReply::NoError)
            data = QJsonDocument::fromJson(reply->readAll()).object().value("data").toObject();
        const auto image = [&data](const QString &side) -> QString {
            const auto png = data.value(side).toString();
            if (!data.value("enabled").toBool() || !png.startsWith("iVBORw0KGgo") || png.size() > 87400)
                return {};
            return QStringLiteral("data:image/png;base64,") + png;
        };
        emit retroPickArtReady(batchId, watch, game, image("watch"), image("play"), data.value("pending").toBool());
    });
}

// The artwork URL can contain a player token. Keep it out of Image error
// messages and keep only the currently displayed download on disk.
void AppCore::loadTaterPickArtwork(const QString &id, const QString &field) {
    if (m_pickArtworkReply) {
        m_pickArtworkReply->disconnect(this);
        m_pickArtworkReply->abort();
        m_pickArtworkReply->deleteLater();
        m_pickArtworkReply = nullptr;
    }
    delete m_pickArtworkFile;
    m_pickArtworkFile = nullptr;
    static const QStringList fields{"episodeStill", "backdrop", "seriesPoster", "poster", "seasonPoster"};
    if (id.isEmpty() || !fields.contains(field))
        return;
    QString source;
    for (const auto &entry : std::as_const(m_taterRecommendations)) {
        const auto pick = entry.toMap();
        if (pick.value("id").toString() == id) {
            source = pick.value("launch").toMap().value(field).toString();
            break;
        }
    }
    const QUrl url(source);
    if (!url.isValid() || (url.scheme() != "http" && url.scheme() != "https"))
        return;
    QNetworkRequest request(url);
    request.setTransferTimeout(6000);
    auto *reply = m_pickArtworkReply = m_updateNetwork->get(request);
    constexpr qint64 limit = 8 * 1024 * 1024;
    connect(reply, &QNetworkReply::readyRead, this, [reply]() {
        if (reply->bytesAvailable() > limit)
            reply->abort();
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, source]() {
        reply->deleteLater();
        m_pickArtworkReply = nullptr;
        QString localFile;
        if (reply->error() == QNetworkReply::NoError && reply->bytesAvailable() > 0
            && reply->bytesAvailable() <= limit) {
            const auto data = reply->readAll();
            auto *file = new QTemporaryFile(this);
            if (file->open() && file->write(data) == data.size() && file->flush()) {
                file->close();
                m_pickArtworkFile = file;
                localFile = QUrl::fromLocalFile(file->fileName()).toString();
            } else {
                delete file;
            }
        }
        emit taterPickArtworkReady(source, localFile);
    });
}

void AppCore::recordTaterActivity(const QString &source,
                                  const QString &mediaType,
                                  const QString &mediaId,
                                  const QString &title,
                                  const QVariantMap &metadata) {
    const QString token = taterServerToken();
    const QString endpoint = taterServerApiUrl(QStringLiteral("tater/viewing/events"));
    const QString cleanTitle = title.simplified().left(240);
    if (token.isEmpty() || endpoint.isEmpty() || cleanTitle.isEmpty())
        return;

    const QString cleanSource = cleanTaterActivitySlug(source, QStringLiteral("tater_tube"));
    const QString cleanMediaType = cleanTaterActivitySlug(mediaType, QStringLiteral("activity"));
    QString cleanMediaId = mediaId.trimmed().left(240);
    if (cleanMediaId.isEmpty() || cleanMediaId.contains('/') || cleanMediaId.contains('\\')) {
        const QByteArray identity = cleanSource.toUtf8() + '\0' +
            cleanMediaType.toUtf8() + '\0' + cleanTitle.toUtf8();
        cleanMediaId = QString::fromLatin1(
            QCryptographicHash::hash(identity, QCryptographicHash::Sha256).toHex());
    }

    // Only these deliberately non-secret fields may leave the player. In
    // particular, never send URLs, filesystem paths, usernames, or credentials.
    static const QSet<QString> allowedMetadata{
        QStringLiteral("action"), QStringLiteral("module_id"),
        QStringLiteral("system_id"), QStringLiteral("system_name"),
        QStringLiteral("port_id"), QStringLiteral("provider"),
        QStringLiteral("artist"), QStringLiteral("album"),
        QStringLiteral("genres"), QStringLiteral("app_version"),
        QStringLiteral("modules"),
    };
    QVariantMap safeMetadata;
    for (auto it = metadata.constBegin(); it != metadata.constEnd(); ++it) {
        if (allowedMetadata.contains(it.key()))
            safeMetadata.insert(it.key(), jsonFriendlyVariant(it.value()));
    }

    const QJsonObject event{
        {QStringLiteral("event_id"),
         QUuid::createUuid().toString(QUuid::WithoutBraces)},
        {QStringLiteral("profile_id"), QStringLiteral("household")},
        {QStringLiteral("source"), cleanSource},
        {QStringLiteral("media_id"), cleanMediaId},
        {QStringLiteral("media_type"), cleanMediaType},
        {QStringLiteral("title"), cleanTitle},
        {QStringLiteral("position_ms"), 0},
        {QStringLiteral("duration_ms"), 0},
        {QStringLiteral("state"), QStringLiteral("started")},
        {QStringLiteral("occurred_at"),
         QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)},
        {QStringLiteral("metadata"), QJsonObject::fromVariantMap(safeMetadata)},
    };
    QNetworkRequest request{QUrl(endpoint)};
    request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    request.setRawHeader("Accept", "application/json");
    request.setRawHeader("Authorization", QByteArray("Bearer ") + token.toUtf8());
    QNetworkReply *reply = m_updateNetwork->post(
        request, QJsonDocument(event).toJson(QJsonDocument::Compact));
    connect(reply, &QNetworkReply::finished, this, [reply]() {
        if (reply->error() != QNetworkReply::NoError)
            qWarning("[AppCore] Tater activity report failed: %s",
                     qPrintable(reply->errorString()));
        reply->deleteLater();
    });
}

void AppCore::recordTaterModuleOpened(const QString &moduleId,
                                      const QString &moduleName) {
    recordTaterActivity(
        taterSourceForModule(moduleId), QStringLiteral("module"), moduleId,
        moduleName,
        QVariantMap{{QStringLiteral("action"), QStringLiteral("opened")},
                    {QStringLiteral("module_id"), moduleId}});
}

void AppCore::sendTaterStartupActivity() {
    const QJsonObject config = loadConfig();
    const QJsonObject modulesConfig = config.value(QStringLiteral("modules")).toObject();
    QVariantList modules;
    for (const ModuleEntry &module : m_modules) {
        const QJsonObject moduleConfig = modulesConfig.value(module.id).toObject();
        bool enabled = true;
        for (const QVariant &settingValue : module.settings) {
            const QVariantMap setting = settingValue.toMap();
            if (setting.value(QStringLiteral("key")).toString() == QStringLiteral("enabled")) {
                const QString defaultValue =
                    setting.value(QStringLiteral("default"), QStringLiteral("ON"))
                        .toString().trimmed().toLower();
                enabled = defaultValue != QStringLiteral("off") &&
                          defaultValue != QStringLiteral("false") &&
                          defaultValue != QStringLiteral("0");
                break;
            }
        }
        if (moduleConfig.contains(QStringLiteral("enabled"))) {
            const QJsonValue value = moduleConfig.value(QStringLiteral("enabled"));
            enabled = value.isBool()
                ? value.toBool()
                : !QStringList{QStringLiteral("off"), QStringLiteral("false"),
                               QStringLiteral("0"), QStringLiteral("no")}
                       .contains(value.toVariant().toString().trimmed().toLower());
        }
        if (!enabled)
            continue;
        const QString authState = get_module_auth_state(module.id).trimmed().toLower();
        modules.append(QVariantMap{
            {QStringLiteral("id"), module.id},
            {QStringLiteral("name"), module.name},
            {QStringLiteral("configured"),
             authState == QStringLiteral("authed") ||
                 authState == QStringLiteral("ready") ||
                 authState == QStringLiteral("connected")},
        });
    }
    recordTaterActivity(
        QStringLiteral("tater_tube"), QStringLiteral("session"),
        QStringLiteral("tater-tube-session"), QStringLiteral("Tater Tube"),
        QVariantMap{{QStringLiteral("action"), QStringLiteral("booted")},
                    {QStringLiteral("app_version"), appVersion()},
                    {QStringLiteral("modules"), modules}});
}

void AppCore::sendTaterRecommendationFeedback(const QString &recommendationId,
                                              const QString &feedback) {
    const QString cleanId = recommendationId.trimmed();
    const QString token = taterServerToken();
    const QString endpoint = taterServerApiUrl(
        QStringLiteral("tater/recommendations/%1/feedback")
            .arg(QString::fromUtf8(QUrl::toPercentEncoding(cleanId))));
    if (cleanId.isEmpty() || token.isEmpty() || endpoint.isEmpty())
        return;

    QNetworkRequest request{QUrl(endpoint)};
    request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    request.setRawHeader("Accept", "application/json");
    request.setRawHeader("Authorization", QByteArray("Bearer ") + token.toUtf8());
    const QByteArray payload = QJsonDocument(
        QJsonObject{{QStringLiteral("feedback"), feedback.trimmed().toLower()}}
    ).toJson(QJsonDocument::Compact);
    QNetworkReply *reply = m_updateNetwork->post(request, payload);
    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        const bool ok = reply->error() == QNetworkReply::NoError;
        if (!ok)
            qWarning("[AppCore] Tater recommendation feedback failed");
        reply->deleteLater();
        if (ok)
            refreshTaterRecommendations();
    });
}

bool AppCore::taterPicksNarrationEnabled() const {
    const QJsonObject config = loadConfig();
    const QJsonObject module =
        config["modules"].toObject()["com.240mp.usenet"].toObject();
    const QJsonValue value = module.value(QStringLiteral("tater_picks_narration"));
    if (value.isUndefined() || value.isNull())
        return true;
    if (value.isBool())
        return value.toBool();
    const QString normalized = value.toVariant().toString().trimmed().toLower();
    return normalized != QStringLiteral("off") &&
           normalized != QStringLiteral("false") &&
           normalized != QStringLiteral("0") &&
           normalized != QStringLiteral("no");
}

bool AppCore::taterBootGreetingEnabled() const {
    const QJsonObject module = loadConfig()
        .value(QStringLiteral("modules")).toObject()
        .value(QStringLiteral("com.240mp.usenet")).toObject();
    const QJsonValue value = module.value(QStringLiteral("tater_boot_greeting"));
    if (value.isUndefined() || value.isNull())
        return true;
    if (value.isBool())
        return value.toBool();
    const QString normalized = value.toVariant().toString().trimmed().toLower();
    return normalized != QStringLiteral("off") &&
           normalized != QStringLiteral("false") &&
           normalized != QStringLiteral("0") &&
           normalized != QStringLiteral("no");
}

void AppCore::setHomeScreenActive(bool active) {
    m_homeScreenActive = active;
    if (!active) {
        // Leaving the first home screen cancels a pending welcome and consumes
        // it for this process, so returning Home can never replay the greeting.
        if (!m_taterBootGreetingAttempted)
            m_taterBootGreetingAttempted = true;
        if (m_taterBootNarrationActive)
            stopTaterNarration();
        return;
    }
    maybeRequestTaterBootGreeting();
}

void AppCore::maybeRequestTaterBootGreeting() {
    if (m_taterBootGreetingAttempted || !m_homeScreenActive ||
        !taterBootGreetingEnabled()) {
        return;
    }
    QString batchId =
        m_taterRecommendationBatch.value(QStringLiteral("boot_batch_id")).toString().trimmed();
    if (batchId.isEmpty())
        batchId = m_taterRecommendationBatch.value(QStringLiteral("id")).toString().trimmed();
    if (batchId.isEmpty())
        return;

    m_taterBootGreetingAttempted = true;
    requestTaterNarration(QJsonObject{
        {QStringLiteral("batch_id"), batchId},
        {QStringLiteral("briefing_kind"), QStringLiteral("boot")},
        {QStringLiteral("local_hour"), QTime::currentTime().hour()},
    });
}

void AppCore::setTaterNarrating(bool narrating) {
    if (m_taterNarrating == narrating && !m_taterNarrationPending)
        return;
    m_taterNarrationPending = false;
    m_taterNarrating = narrating;
    emit taterNarratingChanged();
}

void AppCore::cancelTaterNarrationRequest(const QString &requestId) {
    const QString cleanId = requestId.trimmed();
    const QString token = taterServerToken();
    const QString endpoint = taterServerApiUrl(
        QStringLiteral("tater/tts/requests/%1")
            .arg(QString::fromUtf8(QUrl::toPercentEncoding(cleanId))));
    if (cleanId.isEmpty() || token.isEmpty() || endpoint.isEmpty())
        return;

    QNetworkRequest request{QUrl(endpoint)};
    request.setRawHeader("Accept", "application/json");
    request.setRawHeader("Authorization", QByteArray("Bearer ") + token.toUtf8());
    QNetworkReply *reply = m_updateNetwork->deleteResource(request);
    connect(reply, &QNetworkReply::finished, reply, &QObject::deleteLater);
}

void AppCore::stopTaterNarration() {
    ++m_taterNarrationGeneration;
    if (m_taterNarrationPollTimer)
        m_taterNarrationPollTimer->stop();

    if (m_taterNarrationAudioReply) {
        QNetworkReply *reply = m_taterNarrationAudioReply;
        m_taterNarrationAudioReply = nullptr;
        reply->disconnect(this);
        reply->abort();
        reply->deleteLater();
    }

    const QString requestId = m_taterNarrationRequestId;
    m_taterNarrationRequestId.clear();
    m_taterNarrationPollAttempts = 0;
    if (!requestId.isEmpty())
        cancelTaterNarrationRequest(requestId);

    emit taterNarrationStopRequested();
    m_taterBootNarrationActive = false;
    setTaterNarrating(false);
}

void AppCore::finishTaterNarrationPlayback(quint64 generation) {
    if (generation != m_taterNarrationGeneration)
        return;

    const QString requestId = m_taterNarrationRequestId;
    m_taterNarrationRequestId.clear();
    if (!requestId.isEmpty())
        cancelTaterNarrationRequest(requestId);
    m_taterBootNarrationActive = false;
    setTaterNarrating(false);
}

void AppCore::speakTaterRecommendation(const QString &recommendationId) {
    const QString cleanId = recommendationId.trimmed();
    if (cleanId.isEmpty())
        return;
    requestTaterNarration(QJsonObject{
        {QStringLiteral("recommendation_id"), cleanId},
    });
}

void AppCore::speakTaterBriefing(const QString &batchId) {
    const QString cleanId = batchId.trimmed();
    if (cleanId.isEmpty())
        return;
    requestTaterNarration(QJsonObject{
        {QStringLiteral("batch_id"), cleanId},
        {QStringLiteral("local_hour"), QTime::currentTime().hour()},
    });
}

void AppCore::speakWatchPlay(const QString &batchId, const QString &pickId,
                             const QString &gameId) {
    if (pickId.isEmpty() && gameId.isEmpty())
        return;
    requestTaterNarration(QJsonObject{
        {QStringLiteral("briefing_kind"), QStringLiteral("watch_play")},
        {QStringLiteral("batch_id"), pickId.isEmpty() ? QString() : batchId},
        {QStringLiteral("recommendation_id"), pickId},
        {QStringLiteral("game_id"), gameId},
        {QStringLiteral("local_hour"), QTime::currentTime().hour()},
    });
}

void AppCore::requestTaterNarration(const QJsonObject &identity) {
    stopTaterNarration();
    const bool isBootGreeting =
        identity.value(QStringLiteral("briefing_kind")).toString() ==
        QStringLiteral("boot");
    if ((isBootGreeting && !taterBootGreetingEnabled()) ||
        (!isBootGreeting && !taterPicksNarrationEnabled())) {
        return;
    }

    const QString token = taterServerToken();
    const QString endpoint = taterServerApiUrl(QStringLiteral("tater/tts/requests"));
    if (identity.isEmpty() || token.isEmpty() || endpoint.isEmpty()) {
        emit taterNarrationFailed();
        return;
    }

    m_taterBootNarrationActive =
        identity.value(QStringLiteral("briefing_kind")).toString() ==
        QStringLiteral("boot");

    const quint64 generation = ++m_taterNarrationGeneration;
    m_taterNarrationPending = true;
    emit taterNarratingChanged();
    QNetworkRequest request{QUrl(endpoint)};
    request.setTransferTimeout(15000);
    request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    request.setRawHeader("Accept", "application/json");
    request.setRawHeader("Authorization", QByteArray("Bearer ") + token.toUtf8());
    QJsonObject payloadObject = identity;
    payloadObject[QStringLiteral("profile_id")] = QStringLiteral("household");
    const QByteArray payload =
        QJsonDocument(payloadObject).toJson(QJsonDocument::Compact);
    QNetworkReply *reply = m_updateNetwork->post(request, payload);
    connect(reply, &QNetworkReply::finished, this, [this, reply, generation]() {
        const QByteArray body = reply->readAll();
        const bool ok = reply->error() == QNetworkReply::NoError;
        reply->deleteLater();
        const QJsonObject envelope = QJsonDocument::fromJson(body).object();
        const QString requestId =
            envelope.value(QStringLiteral("data")).toObject().value(QStringLiteral("id")).toString();
        if (generation != m_taterNarrationGeneration) {
            if (!requestId.isEmpty())
                cancelTaterNarrationRequest(requestId);
            return;
        }
        if (!ok || requestId.isEmpty()) {
            qWarning("[AppCore] Tater narration request failed");
            m_taterBootNarrationActive = false;
            setTaterNarrating(false);
            emit taterNarrationFailed();
            return;
        }
        m_taterNarrationRequestId = requestId;
        m_taterNarrationPollAttempts = 0;
        m_taterNarrationPollTimer->start(100);
    });
}

void AppCore::pollTaterNarrationRequest() {
    const QString requestId = m_taterNarrationRequestId;
    const quint64 generation = m_taterNarrationGeneration;
    const QString token = taterServerToken();
    const QString endpoint = taterServerApiUrl(
        QStringLiteral("tater/tts/requests/%1")
            .arg(QString::fromUtf8(QUrl::toPercentEncoding(requestId))));
    if (requestId.isEmpty() || token.isEmpty() || endpoint.isEmpty()) {
        setTaterNarrating(false);
        return;
    }
    if (++m_taterNarrationPollAttempts > 360) {
        qWarning("[AppCore] Tater narration request timed out");
        stopTaterNarration();
        emit taterNarrationFailed();
        return;
    }

    QNetworkRequest request{QUrl(endpoint)};
    request.setTransferTimeout(15000);
    request.setRawHeader("Accept", "application/json");
    request.setRawHeader("Authorization", QByteArray("Bearer ") + token.toUtf8());
    QNetworkReply *reply = m_updateNetwork->get(request);
    connect(reply, &QNetworkReply::finished, this,
            [this, reply, requestId, generation]() {
        const QByteArray body = reply->readAll();
        const bool ok = reply->error() == QNetworkReply::NoError;
        const int statusCode =
            reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        reply->deleteLater();
        if (generation != m_taterNarrationGeneration ||
            requestId != m_taterNarrationRequestId)
            return;
        if (!ok) {
            if (statusCode >= 400 && statusCode < 500) {
                qWarning("[AppCore] Tater narration status request was rejected");
                stopTaterNarration();
                emit taterNarrationFailed();
                return;
            }
            m_taterNarrationPollTimer->start(500);
            return;
        }
        const QJsonObject envelope = QJsonDocument::fromJson(body).object();
        const QJsonObject data = envelope.value(QStringLiteral("data")).toObject();
        const QString status = data.value(QStringLiteral("status")).toString().toLower();
        if (status == QStringLiteral("ready")) {
            playTaterNarrationAudio(requestId, generation);
            return;
        }
        if (status == QStringLiteral("failed") || status == QStringLiteral("canceled")) {
            const QString error = data.value(QStringLiteral("error")).toString();
            if (!error.isEmpty())
                qWarning("[AppCore] Tater narration failed: %s", qPrintable(error));
            m_taterNarrationRequestId.clear();
            m_taterBootNarrationActive = false;
            setTaterNarrating(false);
            emit taterNarrationFailed();
            return;
        }
        m_taterNarrationPollTimer->start(250);
    });
}

void AppCore::playTaterNarrationAudio(const QString &requestId, quint64 generation) {
    if (generation != m_taterNarrationGeneration ||
        requestId != m_taterNarrationRequestId)
        return;

    const QString token = taterServerToken();
    const QString endpoint = taterServerApiUrl(
        QStringLiteral("tater/tts/requests/%1/audio")
            .arg(QString::fromUtf8(QUrl::toPercentEncoding(requestId))));
    if (token.isEmpty() || endpoint.isEmpty()) {
        stopTaterNarration();
        return;
    }

    QNetworkRequest request{QUrl(endpoint)};
    request.setTransferTimeout(15000);
    request.setRawHeader("Accept", "audio/wav");
    request.setRawHeader("Authorization", QByteArray("Bearer ") + token.toUtf8());
    QNetworkReply *reply = m_updateNetwork->get(request);
    m_taterNarrationAudioReply = reply;
    connect(reply, &QNetworkReply::finished, this,
            [this, reply, requestId, generation]() {
        if (m_taterNarrationAudioReply == reply)
            m_taterNarrationAudioReply = nullptr;
        const QByteArray wavData = reply->readAll();
        const bool ok = reply->error() == QNetworkReply::NoError;
        reply->deleteLater();
        if (generation != m_taterNarrationGeneration ||
            requestId != m_taterNarrationRequestId)
            return;
        if (!ok || wavData.isEmpty()) {
            qWarning("[AppCore] Could not download Tater narration audio");
            stopTaterNarration();
            emit taterNarrationFailed();
            return;
        }

        setTaterNarrating(true);
        emit taterNarrationAudioReady(wavData, generation);
    });
}

bool AppCore::needs_server_setup() const {
    const auto config = loadConfig();
    const auto tube = config["modules"].toObject()["com.240mp.usenet"].toObject();
    return !config["app"].toObject()["server_setup_complete"].toBool()
        && (tube["tater_server_url"].toString().trimmed().isEmpty()
            || tube["tater_server_token"].toString().trimmed().isEmpty());
}

// Publish the new address and credentials together. Observers can immediately
// start a request when the first signal arrives, including after switching hosts.
bool AppCore::save_tater_pairing(const QString &url, const QString &token) {
    const auto address = url.trimmed();
    const auto secret = token.trimmed();
    if (address.isEmpty() != secret.isEmpty())
        return false;
    QJsonObject config = loadConfig();
    QJsonObject modules = config["modules"].toObject();
    const QString tube = QStringLiteral("com.240mp.usenet");
    auto connection = modules[tube].toObject();
    connection["tater_server_url"] = address;
    connection["tater_server_token"] = secret;
    modules[tube] = connection;
    auto app = config["app"].toObject();
    app["server_setup_complete"] = true;
    config["app"] = app;
    config["modules"] = modules;
    if (!saveConfig(config)) return false;
    emit moduleSettingChanged(tube, QStringLiteral("tater_server_url"), address);
    emit moduleSettingChanged(tube, QStringLiteral("tater_server_token"), secret);
    m_taterRecommendationsRetryAttempts = 0;
    if (m_taterRecommendationsRetryTimer) m_taterRecommendationsRetryTimer->stop();
    QTimer::singleShot(0, this, &AppCore::refreshTaterRecommendations);
    QTimer::singleShot(250, this, &AppCore::sendTaterStartupActivity);
    return true;
}

bool AppCore::save_setting(const QString &moduleId, const QString &key, const QVariant &value) {
    QJsonObject config = loadConfig();

    // Navigate to the target section
    auto getTarget = [&]() -> QJsonObject {
        if (moduleId.isEmpty())
            return config["app"].toObject();
        return config["modules"].toObject()[moduleId].toObject();
    };
    auto setTarget = [&](const QJsonObject &target) {
        if (moduleId.isEmpty()) {
            config["app"] = target;
        } else {
            QJsonObject modules = config["modules"].toObject();
            modules[moduleId] = target;
            config["modules"] = modules;
        }
    };

    QJsonObject target = getTarget();

    // Handle dot-notation: "libraries.somekey" -> target["libraries"]["somekey"]
    QStringList parts = key.split('.', Qt::KeepEmptyParts);
    if (parts.size() == 2) {
        QJsonObject sub = target[parts[0]].toObject();
        sub[parts[1]] = jsonValueFromVariant(value);
        target[parts[0]] = sub;
    } else {
        target[key] = jsonValueFromVariant(value);
    }

    setTarget(target);
    if (!saveConfig(config)) {
        emit moduleErrorOccurred(moduleId, QStringLiteral("COULD NOT SAVE SETTINGS"));
        return false;
    }

    qDebug("[AppCore] Setting saved: %s.%s = %s",
           qPrintable(moduleId.isEmpty() ? "app" : moduleId),
           qPrintable(key), (key.contains("token", Qt::CaseInsensitive) ||
                             key.contains("password", Qt::CaseInsensitive))
                            ? "[hidden]" : qPrintable(settingDebugValue(value)));

    if (moduleId.isEmpty())
        emit appSettingChanged(key, value.toString());
    else {
        emit moduleSettingChanged(moduleId, key, value);
        if (moduleId == QStringLiteral("com.240mp.usenet") &&
            (key == QStringLiteral("tater_server_url") ||
             key == QStringLiteral("tater_server_token"))) {
            m_taterRecommendationsRetryAttempts = 0;
            if (m_taterRecommendationsRetryTimer)
                m_taterRecommendationsRetryTimer->stop();
            QTimer::singleShot(0, this, &AppCore::refreshTaterRecommendations);
            QTimer::singleShot(250, this, &AppCore::sendTaterStartupActivity);
        }
    }
    return true;
}

QVariant AppCore::get_module_info(const QString &moduleId) {
    for (const auto &m : m_modules) {
        if (m.id == moduleId) {
            QString iconPath = QStringLiteral("%1/modules/%2/%3")
                                   .arg(m_appRoot, m.folder, m.iconRel);
            QString iconUrl = QUrl::fromLocalFile(iconPath).toString();
            return QVariantMap{{"name", m.name}, {"icon", iconUrl}};
        }
    }
    return QVariantMap{};
}

QVariant AppCore::get_module_settings_schema(const QString &moduleId) {
    for (const auto &m : m_modules) {
        if (m.id == moduleId)
            return m.settings;
    }
    return QVariantList{};
}

void AppCore::invoke_module_action(const QString &moduleId, const QString &slotName) {
    auto it = m_backends.find(moduleId);
    if (it == m_backends.end()) {
        qWarning("[AppCore] invoke_module_action: no backend for '%s'", qPrintable(moduleId));
        return;
    }
    bool ok = QMetaObject::invokeMethod(it.value(), slotName.toLatin1().constData(),
                                        Qt::QueuedConnection);
    if (!ok)
        qWarning("[AppCore] invoke_module_action: slot '%s' not found on backend '%s'",
                 qPrintable(slotName), qPrintable(moduleId));
}

void AppCore::registerModule(const QString &moduleId, const QString &contextProperty,
                             QObject *backend, QQmlContext *ctx) {
    m_backends[moduleId] = backend;
    if (ctx)
        ctx->setContextProperty(contextProperty, backend);
    if (!backend) return;

    const QMetaObject *bmo = backend->metaObject();
    const QMetaObject *amo = this->metaObject();

    // dynamicOptionsReady(key, options) -> onBackendDynamicOptions (re-emit with moduleId)
    int sig = bmo->indexOfSignal(
        QMetaObject::normalizedSignature("dynamicOptionsReady(QString,QVariant)"));
    if (sig >= 0) {
        int slot = amo->indexOfSlot(
            QMetaObject::normalizedSignature("onBackendDynamicOptions(QString,QVariant)"));
        QMetaObject::connect(backend, sig, this, slot);
    }

    // errorOccurred(message) -> onBackendErrorOccurred (re-emit with moduleId)
    sig = bmo->indexOfSignal(QMetaObject::normalizedSignature("errorOccurred(QString)"));
    if (sig >= 0) {
        int slot = amo->indexOfSlot(
            QMetaObject::normalizedSignature("onBackendErrorOccurred(QString)"));
        QMetaObject::connect(backend, sig, this, slot);
    }

    // authStateChanged() -> onBackendAuthStateChanged (re-emit with moduleId)
    sig = bmo->indexOfSignal(QMetaObject::normalizedSignature("authStateChanged()"));
    if (sig >= 0) {
        int slot = amo->indexOfSlot(
            QMetaObject::normalizedSignature("onBackendAuthStateChanged()"));
        QMetaObject::connect(backend, sig, this, slot);
    }

    // moduleSettingChanged(moduleId, key, value) -> backend.onSettingChanged(...)
    int slot = bmo->indexOfSlot(
        QMetaObject::normalizedSignature("onSettingChanged(QString,QString,QVariant)"));
    if (slot >= 0) {
        int s = amo->indexOfSignal(
            QMetaObject::normalizedSignature("moduleSettingChanged(QString,QString,QVariant)"));
        QMetaObject::connect(this, s, backend, slot);
    }
}

QString AppCore::moduleIdForBackend(QObject *backend) const {
    for (auto it = m_backends.constBegin(); it != m_backends.constEnd(); ++it) {
        if (it.value() == backend) return it.key();
    }
    return QString{};
}

void AppCore::onBackendDynamicOptions(const QString &key, const QVariant &options) {
    QString moduleId = moduleIdForBackend(sender());
    if (!moduleId.isEmpty())
        emit dynamicOptionsReady(moduleId, key, options);
}

void AppCore::onBackendErrorOccurred(const QString &message) {
    QString moduleId = moduleIdForBackend(sender());
    if (!moduleId.isEmpty())
        emit moduleErrorOccurred(moduleId, message);
}

void AppCore::onBackendAuthStateChanged() {
    QString moduleId = moduleIdForBackend(sender());
    if (!moduleId.isEmpty())
        emit moduleAuthStateChanged(moduleId);
}

QString AppCore::get_module_auth_state(const QString &moduleId) {
    auto it = m_backends.find(moduleId);
    if (it == m_backends.end()) {
        if (moduleId == QStringLiteral("com.240mp.ota")) {
            return get_setting(moduleId, QStringLiteral("hdhomerun_host")).toString().trimmed().isEmpty()
                ? QStringLiteral("none")
                : QStringLiteral("authed");
        }
        if (moduleId == QStringLiteral("com.240mp.audio_tapes"))
            return get_module_auth_state(QStringLiteral("com.240mp.usenet"));
        return QString{};
    }
    QString result;
    bool ok = QMetaObject::invokeMethod(
        it.value(), "get_auth_state",
        Qt::DirectConnection,
        Q_RETURN_ARG(QString, result)
    );
    if (!ok)
        return QStringLiteral("authed");
    return result;
}

QString AppCore::updateManifestUrl() const {
    const QByteArray envUrl = qgetenv("MP240_UPDATE_MANIFEST_URL");
    if (!envUrl.isEmpty())
        return QString::fromUtf8(envUrl);
    if (isSteamBuild())
        return QStringLiteral("https://github.com/TaterTotterson/Tater-Tube-Retro/releases/latest/download/steam-update-manifest.json");
    if (handheldBuild()) {
        const QString deviceFeed = handheldReleaseInfo().value("manifest_url").toString();
        if (!deviceFeed.isEmpty()) return deviceFeed;
    }
    return QString::fromUtf8(handheldBuild() ? HandheldUpdate::Feed : kDefaultUpdateManifestUrl);
}

bool AppCore::canInstallUpdates() const {
#ifdef TATER_TUBE_STEAM_BUILD
    const QFileInfo installer(desktopUpdateInstallerPath());
    return installer.isFile() && installer.isExecutable();
#endif
    if (handheldBuild())
        return QFileInfo(handheldUpdateHelper()).isExecutable()
            && QFileInfo(QStringLiteral("/usr/bin/tater-muos-update-recover")).isExecutable();
    if (!isAutostartSession() && qEnvironmentVariableIntValue("MP240_ALLOW_UPDATE_INSTALL") != 1)
        return false;

    const QFileInfo helperInfo(QString::fromUtf8(kPiUpdateHelper));
    return helperInfo.exists() && helperInfo.isExecutable();
}

QString AppCore::handheldUpdateHelper() const {
    return QDir::cleanPath(QDir(m_appRoot).absoluteFilePath(QStringLiteral("../../../ota-update.py")));
}

QJsonObject AppCore::handheldReleaseInfo() const {
    QFile file(QDir(m_appRoot).absoluteFilePath(QStringLiteral("../../../build-info.json")));
    if (!file.open(QIODevice::ReadOnly) || file.size() > 1024 * 1024) return {};
    return QJsonDocument::fromJson(file.readAll()).object().value("ota").toObject();
}

QVariantMap AppCore::getUpdateInfo() const {
    QVariantMap info{
        {"currentVersion", appVersion()},
        {"manifestUrl", updateManifestUrl()},
        {"repo", "https://github.com/TaterTotterson/Tater-Tube-Retro"},
        {"canInstall", canInstallUpdates()}
    };
    if (handheldBuild()) {
        info["currentRevision"] = handheldReleaseInfo().value("revision").toInt();
        info["target"] = handheldReleaseInfo().value("target").toString(QString::fromUtf8(HandheldUpdate::Target));
        QFile last(QStringLiteral("/opt/muos/config/tater-ota/last-result.json"));
        if (last.open(QIODevice::ReadOnly) && last.size() <= 16384)
            info["lastUpdate"] = QJsonDocument::fromJson(last.readAll()).object().toVariantMap();
    }
    return info;
}

void AppCore::pollHandheldUpdate() {
    QFile file(QStringLiteral("/run/muos/tater-tube/update-state.json"));
    if (!file.open(QIODevice::ReadOnly) || file.size() > 65536) {
        if (!m_handheldUpdatePid) { m_handheldUpdateTimer->stop(); return; }
        if (QFileInfo(QStringLiteral("/proc/%1").arg(m_handheldUpdatePid)).exists()) return;
        m_handheldUpdateTimer->stop();
        emit updateInstallFinished(QVariantMap{{"status", "error"}, {"ok", false},
            {"message", "THE UPDATE HELPER COULD NOT START. CHECK UPDATE.LOG."}});
        return;
    }
    const QByteArray raw = file.readAll();
    const QVariantMap state = QJsonDocument::fromJson(raw).object().toVariantMap();
    const QString status = state.value("status").toString();
    if (status == QLatin1String("running")) {
        const qint64 pid = state.value("pid").toLongLong();
        if (pid > 0 && !QFileInfo(QStringLiteral("/proc/%1").arg(pid)).exists()) {
            m_handheldUpdateTimer->stop();
            emit updateInstallFinished(QVariantMap{{"ok", false}, {"status", "error"},
                {"message", "UPDATE WAS INTERRUPTED. RESTART THE HANDHELD TO RECOVER."}});
            return;
        }
    }
    if (raw == m_handheldUpdateState) return;
    m_handheldUpdateState = raw;
    if (status == QLatin1String("running")) {
        emit updateInstallProgress(state);
    } else if (status == QLatin1String("error") || status == QLatin1String("installed")) {
        m_handheldUpdateTimer->stop();
        QVariantMap result = state;
        result["ok"] = status == QLatin1String("installed");
        result["message"] = state.value("message").toString() + QStringLiteral(" ") + state.value("detail").toString();
        emit updateInstallFinished(result);
    }
}

void AppCore::checkForUpdates() {
    m_checkedDesktopUpdate = {};
    m_checkedHandheldUpdate = {};
    QUrl url(updateManifestUrl());
    QVariantMap result = getUpdateInfo();

    if (!url.isValid() || url.scheme().isEmpty() || (handheldBuild() && url.scheme() != QLatin1String("https"))) {
        result["ok"] = false;
        result["status"] = "error";
        result["message"] = "UPDATE MANIFEST URL IS INVALID.";
        emit updateCheckFinished(result);
        return;
    }

    QNetworkRequest request(url);
    request.setRawHeader("User-Agent", QByteArray("Tater Tube/") + appVersion().toUtf8());
    request.setTransferTimeout(15000);
    QNetworkReply *reply = m_updateNetwork->get(request);
    connect(reply, &QNetworkReply::downloadProgress, this, [reply](qint64 received, qint64) {
        if (received > 65536) reply->abort();
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        QVariantMap result = getUpdateInfo();
        result["ok"] = false;
        result["status"] = "error";

        const QVariant statusAttr = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute);
        const int httpStatus = statusAttr.isValid() ? statusAttr.toInt() : 0;
        if (handheldBuild() && httpStatus == 404 && updateManifestUrl() == QLatin1String(HandheldUpdate::Feed)) {
            result["ok"] = true;
            result["status"] = "current";
            result["message"] = "NO HANDHELD UPDATES HAVE BEEN PUBLISHED YET.";
            reply->deleteLater();
            emit updateCheckFinished(result);
            return;
        }
        if (reply->error() != QNetworkReply::NoError || httpStatus >= 400) {
            const QString detail = reply->errorString().isEmpty()
                ? QStringLiteral("HTTP %1").arg(httpStatus)
                : reply->errorString().toUpper();
            result["message"] = QStringLiteral("UPDATE CHECK FAILED: %1").arg(detail);
            reply->deleteLater();
            emit updateCheckFinished(result);
            return;
        }

        QJsonParseError parseError;
        const QByteArray manifestData = reply->read(65537);
        const QJsonDocument doc = QJsonDocument::fromJson(manifestData, &parseError);
        reply->deleteLater();

        if (manifestData.size() > 65536 || parseError.error != QJsonParseError::NoError || !doc.isObject()) {
            result["message"] = "UPDATE MANIFEST IS NOT VALID JSON.";
            emit updateCheckFinished(result);
            return;
        }

        const QJsonObject manifest = doc.object();
        if (handheldBuild()) {
            QString error;
            if (!HandheldUpdate::validManifest(manifest, &error, handheldReleaseInfo())) {
                result["message"] = error;
                emit updateCheckFinished(result);
                return;
            }
            m_checkedHandheldUpdate = manifest;
            const QString latest = manifest.value("app_version").toString();
            const int revision = manifest.value("revision").toInt();
            const bool newer = HandheldUpdate::isNewer(manifest, appVersion(), handheldReleaseInfo().value("revision").toInt());
            result["latestVersion"] = latest;
            result["latestRevision"] = revision;
            result["ok"] = true;
            result["status"] = newer ? "available" : "current";
            result["message"] = newer ? "A HANDHELD UPDATE IS READY." : "YOUR HANDHELD IS UP TO DATE.";
            emit updateCheckFinished(result);
            return;
        }
        const QString manifestVersion = manifest.value("version").toString();
        const QString latestVersion = manifest.value("app_version").toString(manifestVersion);
        const QString sourceArchive = manifest.value("source_archive").toString();
        const QString binaryArchive = manifest.value("binary_archive").toString();
        const QString repo = manifest.value("repo").toString(result.value("repo").toString());

        if (isSteamBuild()) {
            const QString expected = QStringLiteral("https://github.com/TaterTotterson/Tater-Tube-Retro/releases/download/v%1/Tater-Tube-Steam-v%1-linux-x86_64.tar.zst").arg(latestVersion);
            if (!QRegularExpression(QStringLiteral("^[0-9]+\\.[0-9]+\\.[0-9]+$")).match(latestVersion).hasMatch()
                || manifestVersion != "v" + latestVersion || binaryArchive != expected
                || manifest.value("target") != "linux-x86_64"
                || !QRegularExpression(QStringLiteral("^[a-f0-9]{64}$")).match(manifest.value("binary_sha256").toString()).hasMatch()) {
                result["message"] = "THIS UPDATE IS NOT FOR STEAM DECK OR LINUX X86_64.";
                emit updateCheckFinished(result);
                return;
            }
            if (compareVersions(latestVersion, appVersion()) > 0)
                m_checkedDesktopUpdate = manifest;
        }
        result["latestVersion"] = latestVersion;
        result["manifestVersion"] = manifestVersion;
        result["sourceArchive"] = sourceArchive;
        result["binaryArchive"] = binaryArchive;
        result["repo"] = repo;

        if (latestVersion.isEmpty() || manifestVersion.isEmpty() || (sourceArchive.isEmpty() && binaryArchive.isEmpty())) {
            result["message"] = "UPDATE MANIFEST IS MISSING VERSION OR ARCHIVE.";
            emit updateCheckFinished(result);
            return;
        }

        result["ok"] = true;
        if (compareVersions(latestVersion, appVersion()) > 0) {
            result["status"] = "available";
            result["message"] = QStringLiteral("VERSION %1 IS READY.").arg(latestVersion);
        } else {
            result["status"] = "current";
            result["message"] = QStringLiteral("VERSION %1 IS CURRENT.").arg(appVersion());
        }

        emit updateCheckFinished(result);
    });
}

void AppCore::installUpdate() {
    QVariantMap result = getUpdateInfo();
    result["ok"] = false;
    result["status"] = "error";

    if (!canInstallUpdates()) {
        result["message"] = isSteamBuild() ? "THE DESKTOP INSTALLER IS MISSING." : handheldBuild() ? "THIS HANDHELD NEEDS THE ONE-TIME OTA SETUP UPDATE." : "UPDATES INSTALL FROM THE RASPBERRY PI IMAGE ONLY.";
        emit updateInstallFinished(result);
        return;
    }

#ifdef TATER_TUBE_STEAM_BUILD
    installDesktopUpdate();
    return;
#endif
    if (handheldBuild()) {
        if (m_checkedHandheldUpdate.isEmpty()) {
            result["message"] = "CHECK FOR UPDATES BEFORE INSTALLING.";
            emit updateInstallFinished(result);
            return;
        }
        QFile current(QStringLiteral("/run/muos/tater-tube/update-state.json"));
        if (current.open(QIODevice::ReadOnly)) {
            const auto state = QJsonDocument::fromJson(current.readAll()).object();
            const qint64 pid = state.value("pid").toInteger();
            QFile args(QStringLiteral("/proc/%1/cmdline").arg(pid));
            if (state.value("status").toString() == QLatin1String("running") && args.open(QIODevice::ReadOnly)
                && args.readAll().contains("ota-update.py")) {
                result["message"] = "AN UPDATE IS ALREADY RUNNING.";
                emit updateInstallFinished(result);
                return;
            }
        }
        current.close();
        QFile::remove(QStringLiteral("/run/muos/tater-tube/update-state.json"));
        QProcess helper;
        RuntimePlatform::prepareDetachedHelper(helper);
        helper.setProgram(QStringLiteral("/usr/bin/python3"));
        helper.setArguments({handheldUpdateHelper(), QStringLiteral("--manifest"), updateManifestUrl(),
            QStringLiteral("--expected-sha256"), m_checkedHandheldUpdate.value("archive_sha256").toString(),
            QStringLiteral("--data-root"), m_dataRoot});
        helper.setWorkingDirectory(m_dataRoot);
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        for (const QString &key : {QStringLiteral("LD_LIBRARY_PATH"), QStringLiteral("LD_PRELOAD"),
                                   QStringLiteral("PYTHONHOME"), QStringLiteral("PYTHONPATH")}) env.remove(key);
        helper.setProcessEnvironment(env);
        helper.setStandardOutputFile(m_dataRoot + QStringLiteral("/update.log"), QIODevice::Append);
        helper.setStandardErrorFile(m_dataRoot + QStringLiteral("/update.log"), QIODevice::Append);
        const bool started = helper.startDetached(&m_handheldUpdatePid);
        result["ok"] = started;
        result["status"] = started ? "started" : "error";
        result["message"] = started ? "DOWNLOADING UPDATE. KEEP POWER CONNECTED." : "COULD NOT START THE HANDHELD UPDATER.";
        if (started) {
            m_handheldUpdateState.clear();
            m_handheldUpdateTimer->start();
        }
        emit updateInstallFinished(result);
        return;
    }

    const QFileInfo sudoInfo("/usr/bin/sudo");
    const QString sudoPath = sudoInfo.exists() ? QStringLiteral("/usr/bin/sudo") : QStringLiteral("sudo");
    const QStringList args{QString::fromUtf8(kPiUpdateHelper), updateManifestUrl()};
    const bool started = QProcess::startDetached(sudoPath, args);

    result["ok"] = started;
    result["status"] = started ? "started" : "error";
    result["message"] = started
        ? "INSTALLING UPDATE. TATER TUBE WILL RESTART."
        : "COULD NOT START THE UPDATE HELPER.";
    emit updateInstallFinished(result);
}

QVariantMap AppCore::getSshInfo() const {
    return runSshControl(QStringLiteral("status"));
}

QVariantMap AppCore::setSshEnabled(bool enabled) {
    return runSshControl(enabled ? QStringLiteral("enable") : QStringLiteral("disable"));
}

QVariantMap AppCore::getBluetoothInfo() const {
    return runBluetoothControl({QStringLiteral("status")});
}

QVariantMap AppCore::setBluetoothEnabled(bool enabled) {
    return runBluetoothControl({enabled ? QStringLiteral("enable") : QStringLiteral("disable")});
}

QVariantMap AppCore::scanBluetoothDevices() {
    return runBluetoothControl({QStringLiteral("scan")}, 24000);
}

void AppCore::scanBluetoothDevicesAsync() {
    auto *watcher = new QFutureWatcher<QVariantMap>(this);
    connect(watcher, &QFutureWatcher<QVariantMap>::finished, this, [this, watcher]() {
        const QVariantMap result = watcher->result();
        watcher->deleteLater();
        emit bluetoothScanFinished(result);
    });
    watcher->setFuture(QtConcurrent::run([]() {
        return runBluetoothControl({QStringLiteral("scan")}, 24000);
    }));
}

QVariantMap AppCore::pairBluetoothDevice(const QString &address) {
    return runBluetoothControl({QStringLiteral("pair-connect"), address.trimmed()}, 95000);
}

void AppCore::pairBluetoothDeviceAsync(const QString &address) {
    const QString cleanAddress = address.trimmed();
    auto *watcher = new QFutureWatcher<QVariantMap>(this);
    connect(watcher, &QFutureWatcher<QVariantMap>::finished, this, [this, watcher]() {
        const QVariantMap result = watcher->result();
        watcher->deleteLater();
        emit bluetoothActionFinished(QStringLiteral("pair-connect"), result);
    });
    watcher->setFuture(QtConcurrent::run([cleanAddress]() {
        return runBluetoothControl({QStringLiteral("pair-connect"), cleanAddress}, 95000);
    }));
}

QVariantMap AppCore::connectBluetoothDevice(const QString &address) {
    return runBluetoothControl({QStringLiteral("connect"), address.trimmed()}, 30000);
}

void AppCore::connectBluetoothDeviceAsync(const QString &address) {
    const QString cleanAddress = address.trimmed();
    auto *watcher = new QFutureWatcher<QVariantMap>(this);
    connect(watcher, &QFutureWatcher<QVariantMap>::finished, this, [this, watcher]() {
        const QVariantMap result = watcher->result();
        watcher->deleteLater();
        emit bluetoothActionFinished(QStringLiteral("connect"), result);
    });
    watcher->setFuture(QtConcurrent::run([cleanAddress]() {
        return runBluetoothControl({QStringLiteral("connect"), cleanAddress}, 30000);
    }));
}

QVariantMap AppCore::forgetBluetoothDevice(const QString &address) {
    return runBluetoothControl({QStringLiteral("forget"), address.trimmed()}, 15000);
}

void AppCore::forgetBluetoothDeviceAsync(const QString &address) {
    const QString cleanAddress = address.trimmed();
    auto *watcher = new QFutureWatcher<QVariantMap>(this);
    connect(watcher, &QFutureWatcher<QVariantMap>::finished, this, [this, watcher]() {
        const QVariantMap result = watcher->result();
        watcher->deleteLater();
        emit bluetoothActionFinished(QStringLiteral("forget"), result);
    });
    watcher->setFuture(QtConcurrent::run([cleanAddress]() {
        return runBluetoothControl({QStringLiteral("forget"), cleanAddress}, 15000);
    }));
}

QVariantMap AppCore::getArgonFanInfo() const {
    return runArgonFanControl({QStringLiteral("status")});
}

QVariantMap AppCore::setArgonFanMode(const QString &mode) {
    return runArgonFanControl({QStringLiteral("set"), normalizeArgonFanMode(mode)});
}

QVariant AppCore::get_installed_modules() {
    QVariantList result;
    for (const auto &m : m_modules) {
        result.append(QVariantMap{
            {"id",           m.id},
            {"name",         m.name},
            {"has_settings", !m.settings.isEmpty()}
        });
    }
    return result;
}

QVariantMap AppCore::getCustomColorScheme() const {
    static const QStringList kRequiredKeys = {"primary","secondary","tertiary","surface","accent"};
    static const QRegularExpression kHexColor("^#[0-9A-Fa-f]{6}$");

    QFile f(m_dataRoot + "/custom_color_scheme.json");
    if (!f.exists()) return {};
    if (!f.open(QIODevice::ReadOnly)) return {};

    QJsonParseError err;
    QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) {
        qWarning("[AppCore] custom_color_scheme.json: invalid JSON");
        return {};
    }

    QJsonObject obj = doc.object();
    QVariantMap result;
    for (const QString &key : kRequiredKeys) {
        if (!obj.contains(key) || !obj[key].isString()) {
            qWarning("[AppCore] custom_color_scheme.json: missing or non-string key '%s'", qPrintable(key));
            return {};
        }
        QString value = obj[key].toString();
        if (!kHexColor.match(value).hasMatch()) {
            qWarning("[AppCore] custom_color_scheme.json: invalid hex color for '%s': %s",
                     qPrintable(key), qPrintable(value));
            return {};
        }
        result[key] = value;
    }
    return result;
}

QVariantList AppCore::listDirectories(const QString &path) {
    QVariantList result;
    QDir dir(path);
    if (!dir.exists()) return result;
    const QStringList names = dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::Hidden, QDir::Name);
    for (const QString &name : names) {
        QVariantMap item;
        item["name"] = name;
        item["path"] = dir.absoluteFilePath(name);
        result.append(item);
    }
    return result;
}

QString AppCore::parentDirectory(const QString &path) {
    QDir dir(path);
    if (!dir.cdUp()) return path;
    return dir.absolutePath();
}

QString AppCore::homePath() {
    return QDir::homePath();
}
