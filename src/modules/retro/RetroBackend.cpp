#include "RetroBackend.h"
#include "GamePortCatalog.h"
#include "platform/RuntimePlatform.h"

#include <QByteArrayView>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QSaveFile>
#include <QScreen>
#include <QStandardPaths>
#include <QTextStream>
#include <QTimer>
#include <QUrl>
#include <QUrlQuery>
#include <QtConcurrent/QtConcurrent>
#include <algorithm>

#ifdef Q_OS_LINUX
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <linux/vt.h>
#include <signal.h>
#include <sys/prctl.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <unistd.h>

#ifndef DRM_IOCTL_SET_MASTER
#define DRM_IOCTL_SET_MASTER   _IO('d', 0x1e)
#define DRM_IOCTL_DROP_MASTER  _IO('d', 0x1f)
#endif
#endif

namespace {
constexpr const char *kModuleId = "com.240mp.retro";
constexpr const char *kRetroMountHelper = "/usr/local/sbin/240mp-retro-mount";
constexpr const char *kRetroCoreHelper = "/usr/local/sbin/240mp-retro-core-control";
constexpr const char *kGameCacheFile = "game-cache.json";
constexpr const char *kPortRomHashCacheFile = "port-rom-hashes.json";
constexpr int kGameCacheVersion = 11;
const QStringList snesFolders{"SNES", "Super Nintendo", "SuperNintendo", "SFC",
    "Super Nintendo Entertainment System", "Super Famicom", "SuperFamicom",
    "Nintendo - Super Famicom", "Nintendo - Super Nintendo Entertainment System"};
const QStringList msuFolders{"MSU1", "MSU-1", "MSU_1", "MSU01", "MSU-01", "SNES-MSU1", "SNES MSU-1",
    "SNES-MSU-1", "SNESMSU1", "SFC-MSU1", "SFC-MSU-1", "SFC MSU-1", "Super Famicom MSU-1",
    "Super Famicom-MSU-1", "Super Famicom - MSU-1", "SuperFamicom-MSU-1", "SuperFamicom-MSU1",
    "Nintendo - Super Famicom MSU-1"};
constexpr const char *kPortsSystemId = "ports";
constexpr qsizetype kMaximumGamePortOutputBytes = 64 * 1024;

void appendGamePortOutput(QByteArray *output, const QByteArray &chunk)
{
    if (!output || chunk.isEmpty())
        return;
    output->append(chunk);
    if (output->size() > kMaximumGamePortOutputBytes)
        output->remove(0, output->size() - kMaximumGamePortOutputBytes);
}

QString gamePortFailureMessage(const QString &portId, const QByteArray &output,
                               const QString &logPath)
{
    if (portId == "perfectdark" && output.contains("Wrong ROM file"))
        return QStringLiteral("PERFECT DARK NEEDS THE USA REV 1 Z64 ROM");
    if (portId == "sonic3air" && output.contains("ROM loading failed"))
        return QStringLiteral("SONIC 3 A.I.R. NEEDS THE COMBINED SONIC 3 AND KNUCKLES ROM");
    if (portId == QLatin1String("dusklight")) {
        const QByteArray lower = output.toLower();
        if (lower.contains("failed to open dvd image")
            || lower.contains("disc-filesystem-open-failed")) {
            return QStringLiteral(
                "DUSKLIGHT COULD NOT READ THE DISC IMAGE. CHECK THE SERVER COPY AND DISC FORMAT");
        }
        if (lower.contains("dvd image from command line failed validation")) {
            return QStringLiteral(
                "DUSKLIGHT DOES NOT SUPPORT THIS GAME OR DISC REGION");
        }
        if (lower.contains("failed to create surface descriptor")
            || lower.contains("error creating window")) {
            return QStringLiteral(
                "DUSKLIGHT COULD NOT START THE PI DISPLAY RUNTIME. RUN TATER TUBE UPDATE");
        }
    }

    return logPath.isEmpty()
        ? QStringLiteral("GAME PORT CLOSED WITH AN ERROR")
        : QStringLiteral("GAME PORT CLOSED WITH AN ERROR. LOG SAVED TO %1").arg(logPath);
}

QSize activeCompositeDisplayMode()
{
#ifdef Q_OS_LINUX
    const QString override = qEnvironmentVariable("TATER_TUBE_COMPOSITE_MODE").trimmed();
    if (!override.isEmpty()) {
        const QString commandLine = override.contains(QStringLiteral("video="))
            ? override
            : QStringLiteral("video=Composite-1:") + override;
        return GamePortCatalog::compositeDisplayMode(commandLine);
    }

    QFile commandLineFile(QStringLiteral("/proc/cmdline"));
    if (commandLineFile.open(QIODevice::ReadOnly)) {
        return GamePortCatalog::compositeDisplayMode(
            QString::fromLatin1(commandLineFile.readAll()));
    }
#endif
    return {};
}

QSize activeWideDisplayMode()
{
    QScreen *screen = QGuiApplication::primaryScreen();
    if (!screen)
        return {};

    const QSize size = screen->size();
    if (size.width() < 640 || size.height() < 480
        || size.width() * 2 <= size.height() * 3) {
        return {};
    }
    return size;
}

QString managedPortConfigName(const QString &portId)
{
    if (portId == QLatin1String("2ship2harkinian"))
        return QStringLiteral("2ship2harkinian.json");
    if (portId == QLatin1String("shipwright"))
        return QStringLiteral("shipofharkinian.json");
    if (portId == QLatin1String("spaghettikart"))
        return QStringLiteral("spaghettify.cfg.json");
    if (portId == QLatin1String("starship"))
        return QStringLiteral("starship.cfg.json");
    return {};
}

void prepareManagedPortConfig(const QString &portId,
                              const QString &userRoot,
                              const QSize &wideDisplayMode)
{
    const QString configName = managedPortConfigName(portId);
    if (configName.isEmpty())
        return;

    const QString configPath = QDir(userRoot).absoluteFilePath(configName);
    QJsonObject root;
    QFile input(configPath);
    if (input.exists()) {
        if (!input.open(QIODevice::ReadOnly))
            return;
        QJsonParseError parseError;
        const QJsonDocument document = QJsonDocument::fromJson(input.readAll(), &parseError);
        if (parseError.error != QJsonParseError::NoError || !document.isObject())
            return;
        root = document.object();
    }

    QJsonObject window = root.value(QStringLiteral("Window")).toObject();
    bool changed = false;
    const QString audioBackend =
        window.value(QStringLiteral("AudioBackend")).toString().trimmed().toLower();
    if (audioBackend.isEmpty() || audioBackend == QLatin1String("null")) {
        window.insert(QStringLiteral("AudioBackend"), QStringLiteral("sdl"));
        changed = true;
    }

    if (wideDisplayMode.isValid()) {
        QJsonObject fullscreen =
            window.value(QStringLiteral("Fullscreen")).toObject();
        if (!fullscreen.contains(QStringLiteral("Enabled"))) {
            fullscreen.insert(QStringLiteral("Enabled"), true);
            changed = true;
        }
        if (!fullscreen.contains(QStringLiteral("Width"))) {
            fullscreen.insert(QStringLiteral("Width"), wideDisplayMode.width());
            changed = true;
        }
        if (!fullscreen.contains(QStringLiteral("Height"))) {
            fullscreen.insert(QStringLiteral("Height"), wideDisplayMode.height());
            changed = true;
        }
        window.insert(QStringLiteral("Fullscreen"), fullscreen);
    }

    if (!changed)
        return;

    root.insert(QStringLiteral("Window"), window);
    QDir().mkpath(userRoot);
    QSaveFile output(configPath);
    if (!output.open(QIODevice::WriteOnly))
        return;
    output.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    if (output.commit()) {
        qInfo("[RetroBackend] updated managed port defaults: %s",
              qPrintable(configPath));
    }
}

QString cleanGameTitle(const QString &fileName)
{
    QString title = QFileInfo(fileName).completeBaseName();
    title.replace('_', ' ');
    title.replace(QRegularExpression("\\s+"), " ");
    return title.trimmed();
}

bool parseGamePortVirtualPath(const QString &path, QString *portId, QString *romPath)
{
    const QUrl url(path);
    if (url.scheme() != QLatin1String("tater-port") || url.host().isEmpty())
        return false;
    if (portId)
        *portId = url.host();
    if (romPath)
        *romPath = QUrlQuery(url).queryItemValue(QStringLiteral("rom"), QUrl::FullyDecoded);
    return true;
}

QString escapeRetroValue(QString value)
{
    value.replace('\\', "\\\\");
    value.replace('"', "\\\"");
    return value;
}

QString connectedPiHdmiAudioCard()
{
#ifdef Q_OS_LINUX
    QDir drmDir(QStringLiteral("/sys/class/drm"));
    const QStringList connectors = drmDir.entryList(
        QStringList{QStringLiteral("card*-HDMI-A-*")},
        QDir::Dirs | QDir::NoDotAndDotDot,
        QDir::Name);
    for (const QString &connector : connectors) {
        QFile statusFile(drmDir.absoluteFilePath(connector + QStringLiteral("/status")));
        if (!statusFile.open(QIODevice::ReadOnly))
            continue;
        const QString status = QString::fromLatin1(statusFile.readAll()).trimmed();
        if (status != QStringLiteral("connected"))
            continue;

        QString card;
        if (connector.endsWith(QStringLiteral("HDMI-A-1")))
            card = QStringLiteral("vc4hdmi0");
        else if (connector.endsWith(QStringLiteral("HDMI-A-2")))
            card = QStringLiteral("vc4hdmi1");

        if (!card.isEmpty() && QFile::exists(QStringLiteral("/proc/asound/") + card))
            return card;
    }
#endif
    return QString();
}

QString connectedPiAudioDevice()
{
#ifdef Q_OS_LINUX
    // Composite output on the Pi uses the analogue Headphones device.
    if (QFile::exists(QStringLiteral("/sys/class/drm/card1-Composite-1"))
            && QFile::exists(QStringLiteral("/proc/asound/Headphones"))) {
        return QStringLiteral("sysdefault:CARD=Headphones");
    }

    const QString hdmiCard = connectedPiHdmiAudioCard();
    if (!hdmiCard.isEmpty())
        return QStringLiteral("sysdefault:CARD=%1").arg(hdmiCard);
#endif
    return {};
}

QVariantMap loadControllerMapping(const QString &dataRoot)
{
    QFile file(QDir(dataRoot).absoluteFilePath(QStringLiteral("controller-map.json")));
    if (!file.open(QIODevice::ReadOnly))
        return {};

    QJsonParseError error;
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &error);
    if (error.error != QJsonParseError::NoError || !doc.isObject())
        return {};

    return doc.object().toVariantMap();
}

void writeRetroBinding(QTextStream &out, int player, const QString &retroKey,
                       const QVariantMap &binding)
{
    const QString type = binding.value(QStringLiteral("retroType")).toString();
    const QString value = binding.value(QStringLiteral("retroValue")).toString();
    if (player < 1 || retroKey.isEmpty() || value.isEmpty())
        return;

    const QString prefix = QStringLiteral("input_player%1_%2").arg(player).arg(retroKey);
    if (type == QStringLiteral("axis")) {
        out << prefix << "_axis = \"" << escapeRetroValue(value) << "\"\n";
        out << prefix << "_btn = \"nul\"\n";
    } else {
        out << prefix << "_axis = \"nul\"\n";
        out << prefix << "_btn = \"" << escapeRetroValue(value) << "\"\n";
    }
}

void writeRetroCommandBinding(QTextStream &out, const QString &commandKey,
                              const QVariantMap &binding)
{
    const QString type = binding.value(QStringLiteral("retroType")).toString();
    const QString value = binding.value(QStringLiteral("retroValue")).toString();
    if (commandKey.isEmpty() || value.isEmpty())
        return;

    if (type == QStringLiteral("axis")) {
        out << commandKey << "_axis = \"" << escapeRetroValue(value) << "\"\n";
    } else {
        out << commandKey << "_btn = \"" << escapeRetroValue(value) << "\"\n";
    }
}

bool pathIsInside(const QString &child, const QString &parent)
{
    const QString c = QFileInfo(child).canonicalFilePath();
    const QString p = QFileInfo(parent).canonicalFilePath();
    if (c.isEmpty() || p.isEmpty())
        return false;
    return c == p || c.startsWith(p + QDir::separator());
}

QStringList executableSearchPaths()
{
    QStringList paths = qEnvironmentVariable("PATH").split(':', Qt::SkipEmptyParts);
    const QStringList extra{"/opt/homebrew/bin", "/usr/local/bin", "/usr/bin", "/bin"};
    for (const QString &path : extra) {
        if (!paths.contains(path))
            paths.append(path);
    }
    return paths;
}
}

RetroBackend::RetroBackend(const QString &appRoot, const QString &dataRoot, QObject *parent)
    : QObject(parent)
    , m_appRoot(appRoot)
    , m_dataRoot(dataRoot)
{
    if (RuntimePlatform::handheldBuild()) {
        m_preparationPowerGuard = new QProcess(this);
        m_preparationPowerGuard->setStandardOutputFile(QProcess::nullDevice());
        m_preparationPowerGuard->setStandardErrorFile(QProcess::nullDevice());
        connect(this, &RetroBackend::gamePreparing, this, [this]() {
            if (m_preparationPowerGuard->state() == QProcess::NotRunning)
                m_preparationPowerGuard->start(QStringLiteral("/usr/bin/tater-muos-setup"),
                    {QStringLiteral("guard"), QString::number(QCoreApplication::applicationPid())});
        });
        const auto releaseGuard = [this]() {
            if (m_preparationPowerGuard->state() != QProcess::NotRunning) {
                m_preparationPowerGuard->terminate();
                if (!m_preparationPowerGuard->waitForFinished(500)) {
                    m_preparationPowerGuard->kill();
                    m_preparationPowerGuard->waitForFinished(500);
                }
            }
        };
        connect(this, &RetroBackend::gameStarted, this, releaseGuard);
        connect(this, &RetroBackend::gameFinished, this, releaseGuard);
        connect(this, &RetroBackend::errorOccurred, this, releaseGuard);
    }

    RomCache romCache(m_dataRoot);
    for (const auto &port : GamePortCatalog::load(m_appRoot)) {
        if (port.romAccess == QLatin1String("direct")) continue;
        for (const auto &rom : port.romRequirements) {
            const QString path = GamePortCatalog::stagedRomPath(m_dataRoot, port, rom.fileName);
            if (QFileInfo(path).isFile()) romCache.touch(path, nullptr, true);
        }
    }
    QDir().mkpath(m_dataRoot + "/retroarch");
    initServerGames();
}

RetroBackend::~RetroBackend()
{
    stop_game();
    if (m_portPreparationWatcher) {
        m_portPreparationWatcher->waitForFinished();
        delete m_portPreparationWatcher;
        m_portPreparationWatcher = nullptr;
    }
    if (m_gameCacheWatcher) {
        m_gameCacheWatcher->cancel();
        m_gameCacheWatcher->waitForFinished();
        delete m_gameCacheWatcher;
        m_gameCacheWatcher = nullptr;
    }
    if (m_coreInstallProcess) {
        m_coreInstallProcess->disconnect(this);
        m_coreInstallProcess->deleteLater();
        m_coreInstallProcess = nullptr;
    }
}

bool RetroBackend::isRunning() const
{
    return (m_portPreparationWatcher && m_portPreparationCancelled && !m_portPreparationCancelled->load())
        || (m_process && m_process->state() != QProcess::NotRunning);
}

QVariantMap RetroBackend::moduleConfig() const
{
    QFile file(m_dataRoot + "/config.json");
    if (!file.open(QIODevice::ReadOnly))
        return {};

    QJsonParseError error;
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &error);
    if (error.error != QJsonParseError::NoError || !doc.isObject())
        return {};

    return doc.object()["modules"].toObject()[QString::fromUtf8(kModuleId)]
        .toObject().toVariantMap();
}

QString RetroBackend::setting(const QString &key, const QString &fallback) const
{
    const QVariantMap cfg = moduleConfig();
    const QString value = cfg.value(key).toString().trimmed();
    return value.isEmpty() ? fallback : value;
}

QString RetroBackend::configuredPortsPath() const
{
    return setting(QStringLiteral("ports_path"));
}

QString RetroBackend::retroarchPath() const
{
    const auto bundled = QDir(m_appRoot).filePath("vendor/retroarch/bin/retroarch");
    if (RuntimePlatform::steamBuild() && QFileInfo(bundled).isExecutable()) return bundled;
    return QStandardPaths::findExecutable(QStringLiteral("retroarch"), executableSearchPaths());
}

QVariantList RetroBackend::coreInstallStatusOptions() const
{
    QString label = m_coreInstallStatus;
    if (m_coreInstallProcess && m_coreInstallProcess->state() != QProcess::NotRunning) {
        label = QStringLiteral("INSTALLING...");
    } else if (label.isEmpty() && RuntimePlatform::handheldBuild()) {
        label = QDir(QStringLiteral("/opt/muos/share/core")).exists()
            ? QStringLiteral("INSTALLED") : QStringLiteral("MISSING");
    } else if (label.isEmpty()) {
#ifdef Q_OS_LINUX
        const QFileInfo helperInfo(QString::fromUtf8(kRetroCoreHelper));
        label = helperInfo.exists() && helperInfo.isExecutable()
            ? QStringLiteral("READY")
            : QStringLiteral("N/A");
#else
        label = QStringLiteral("PI ONLY");
#endif
    }

    QString id = label.toLower();
    id.replace(QRegularExpression("[^a-z0-9]+"), QStringLiteral("-"));

    return QVariantList{
        QVariantMap{
            {QStringLiteral("id"), id},
            {QStringLiteral("label"), label}
        }
    };
}

void RetroBackend::emitCoreInstallStatus()
{
    emit dynamicOptionsReady(QStringLiteral("core_install_status"), coreInstallStatusOptions());
}

QList<RetroBackend::SystemDef> RetroBackend::systemDefinitions() const
{
    return {
        {"3do", "3DO",
         {"3DO", "3DO Interactive Multiplayer", "The 3DO Company - 3DO", "Panasonic 3DO", "Panasonic 3DO Interactive Multiplayer", "The 3DO Company - 3DO Interactive Multiplayer"},
         {"iso", "bin", "chd", "cue"},
         {"opera_libretro.so"},
         "opera"},
        {"amiga", "Amiga",
         {"Amiga", "Commodore Amiga", "Commodore - Amiga", "Amiga500", "Amiga 500", "Amiga1200", "Amiga 1200"},
         {"adf", "adz", "dms", "fdi", "ipf", "hdf", "hdz", "lha", "zip", "7z"},
         {"puae_libretro.so", "puae2021_libretro.so"},
         "puae"},
        {"amstradcpc", "Amstrad CPC",
         {"Amstrad CPC", "amstradcpc", "CPC", "Amstrad - CPC", "Caprice32"},
         {"dsk", "sna", "zip", "tap", "cdt", "voc", "cpr"},
         {"cap32_libretro.so"},
         "cap32"},
        {"atari800", "Atari 8-bit",
         {"Atari 8-bit", "atari800", "Atari 800", "Atari 8-bit Family", "Atari - 8-bit Family", "Atari8bit", "Atari XL", "Atari XE"},
         {"xfd", "atr", "dcm", "cas", "atx", "car", "xex", "rom", "bin", "zip"},
         {"atari800_libretro.so"},
         "atari800"},
        {"atarist", "Atari ST",
         {"Atari ST", "atarist", "Atari - ST", "Atari ST Series", "Atari STE"},
         {"st", "msa", "stx", "dim", "ipf", "zip"},
         {"hatari_libretro.so"},
         "hatari"},
        {"jaguar", "Atari Jaguar",
         {"Atari Jaguar", "jaguar", "AtariJaguar", "Atari - Jaguar"},
         {"jag", "j64"},
         {"virtualjaguar_libretro.so"},
         "virtualjaguar"},
        {"c64", "Commodore 64",
         {"Commodore 64", "c64", "Commodore64", "Commodore - 64", "C-64"},
         {"d64", "d71", "d80", "d81", "d82", "g64", "g41", "x64", "t64", "tap", "prg", "p00", "crt", "bin", "zip", "gz", "nib", "nbz"},
         {"vice_x64_libretro.so", "vice_x64sc_libretro.so"},
         "vice_x64"},
        {"dreamcast", "Dreamcast",
         {"Dreamcast", "DC", "Sega Dreamcast", "Sega - Dreamcast", "SegaDreamcast"},
         {"chd", "cdi", "gdi", "cue", "m3u"},
         {"flycast_libretro.so"},
         "flycast"},
        {"neogeocd", "Neo Geo CD",
         {"Neo Geo CD", "neogeocd", "NeoGeo CD", "Neo-CD", "NeoCD", "NGCD", "SNK Neo Geo CD", "SNK - Neo Geo CD"},
         {"cue", "chd"},
         {"neocd_libretro.so"},
         "neocd"},
        {"nds", "Nintendo DS",
         {"Nintendo DS", "nds", "NintendoDS", "Nintendo - Nintendo DS", "DS"},
         {"nds"},
         {"desmume2015_libretro.so", "melonds_libretro.so", "desmume_libretro.so"},
         "desmume2015"},
        {"pcecd", "PC Engine CD",
         {"PC Engine CD", "pcecd", "PCE-CD", "PCEngineCD", "PC Engine CD-ROM2", "TurboGrafx-CD", "TurboGrafx CD", "TurboGrafxCD", "TGCD", "TG16CD", "NEC - PC Engine CD - TurboGrafx-CD"},
         {"chd", "cue", "m3u"},
         {"mednafen_pce_fast_libretro.so", "mednafen_pce_libretro.so"},
         "mednafen_pce_fast"},
        {"pcfx", "PC-FX",
         {"PC-FX", "pcfx", "NEC PC-FX", "NEC - PC-FX"},
         {"cue", "chd"},
         {"mednafen_pcfx_libretro.so"},
         "mednafen_pcfx"},
        {"saturn", "Sega Saturn",
         {"Sega Saturn", "saturn", "SegaSaturn", "Sega - Saturn"},
         {"chd", "cue", "iso"},
         {"yabasanshiro_libretro.so"},
         "yabasanshiro"},
        {"psp", "PSP",
         {"PSP", "PlayStation Portable", "Sony PSP", "Sony PlayStation Portable", "Sony - PlayStation Portable"},
         {"iso", "cso", "pbp", "chd"},
         {"ppsspp_libretro.so"},
         "ppsspp"},
        {"zxspectrum", "ZX Spectrum",
         {"ZX Spectrum", "zxspectrum", "Spectrum", "Sinclair ZX Spectrum", "Sinclair - ZX Spectrum", "ZXSpec"},
         {"tzx", "tap", "z80", "rzx", "scl", "trd", "dsk", "dck", "sna", "szx", "zip"},
         {"fuse_libretro.so"},
         "fuse"},
        {"atari2600", "Atari 2600",
         {"Atari2600", "Atari 2600", "A2600", "2600"},
         {"a26", "bin", "rom", "zip", "7z"},
         {"stella_libretro.so", "stella2014_libretro.so"},
         "stella"},
        {"atari5200", "Atari 5200",
         {"Atari5200", "Atari 5200", "A5200", "5200"},
         {"a52", "bin", "rom", "zip", "7z"},
         {"atari800_libretro.so"},
         "atari800"},
        {"atari7800", "Atari 7800",
         {"Atari7800", "Atari 7800", "A7800", "7800"},
         {"a78", "bin", "rom", "zip", "7z"},
         {"prosystem_libretro.so"},
         "prosystem"},
        {"lynx", "Atari Lynx",
         {"AtariLynx", "Atari Lynx", "Lynx"},
         {"lnx", "zip", "7z"},
         {"handy_libretro.so"},
         "handy"},
        {"coleco", "ColecoVision",
         {"ColecoVision", "Coleco", "CV"},
         {"col", "rom", "bin", "zip", "7z"},
         {"bluemsx_libretro.so", "gearcoleco_libretro.so"},
         "bluemsx"},
        {"intellivision", "Intellivision",
         {"Intellivision", "INTV"},
         {"int", "bin", "rom", "zip", "7z"},
         {"freeintv_libretro.so"},
         "freeintv"},
        {"odyssey2", "Odyssey2",
         {"Odyssey2", "Odyssey 2", "Videopac"},
         {"o2", "bin", "rom", "zip", "7z"},
         {"o2em_libretro.so"},
         "o2em"},
        {"vectrex", "Vectrex",
         {"Vectrex", "VEC"},
         {"vec", "bin", "rom", "zip", "7z"},
         {"vecx_libretro.so"},
         "vecx"},
        {"msx", "MSX",
         {"MSX", "MSX1", "MSX2"},
         {"rom", "mx1", "mx2", "dsk", "cas", "zip", "7z"},
         {"bluemsx_libretro.so", "fmsx_libretro.so"},
         "bluemsx"},
        {"nes", "NES",
         {"NES", "Famicom", "FC"},
         {"nes", "fds", "zip", "7z"},
         {"nestopia_libretro.so", "fceumm_libretro.so", "quicknes_libretro.so"},
         "nestopia"},
        {"n64", "Nintendo 64",
         {"N64", "Nintendo64", "Nintendo 64"},
         {"n64", "v64", "z64", "ndd", "bin", "u1", "zip", "7z"},
         {"mupen64plus_next_libretro.so", "parallel_n64_libretro.so"},
         "mupen64plus-next"},
        {"sg1000", "SG-1000",
         {"SG1000", "SG-1000", "Sega SG-1000"},
         {"sg", "zip", "7z"},
         {"genesis_plus_gx_libretro.so", "gearsystem_libretro.so"},
         "genesis-plus-gx"},
        {"sms", "Master System",
         {"SMS", "Master System", "Sega Master System"},
         {"sms", "zip", "7z"},
         {"genesis_plus_gx_libretro.so", "gearsystem_libretro.so"},
         "genesis-plus-gx"},
        {"gamegear", "Game Gear",
         {"GameGear", "Game Gear", "GG"},
         {"gg", "zip", "7z"},
         {"genesis_plus_gx_libretro.so", "gearsystem_libretro.so"},
         "genesis-plus-gx"},
        {"genesis", "Genesis",
         {"Genesis", "MegaDrive", "Mega Drive", "MD"},
         {"md", "gen", "smd", "bin", "zip", "7z"},
         {"genesis_plus_gx_libretro.so", "picodrive_libretro.so"},
         "genesis-plus-gx"},
        {"segacd", "Sega CD",
         {"SegaCD", "Sega CD", "MegaCD", "Mega-CD"},
         {"cue", "chd", "iso", "bin", "zip", "7z"},
         {"genesis_plus_gx_libretro.so", "picodrive_libretro.so"},
         "genesis-plus-gx"},
        {"sega32x", "Sega 32X",
         {"32X", "Sega32X", "Sega 32X"},
         {"32x", "bin", "zip", "7z"},
         {"picodrive_libretro.so"},
         "picodrive"},
        {"gb", "Game Boy",
         {"Gameboy", "Game Boy", "GB"},
         {"gb", "zip", "7z"},
         {"gambatte_libretro.so"},
         "gambatte"},
        {"gbc", "Game Boy Color",
         {"Gameboy Color", "Game Boy Color", "GBC"},
         {"gbc", "zip", "7z"},
         {"gambatte_libretro.so"},
         "gambatte"},
        {"gba", "Game Boy Advance",
         {"GBA", "Game Boy Advance"},
         {"gba", "zip", "7z"},
         {"mgba_libretro.so"},
         "mgba"},
        {"pokemonmini", "Pokemon Mini",
         {"PokemonMini", "Pokemon Mini", "PokeMini"},
         {"min", "zip", "7z"},
         {"pokemini_libretro.so"},
         "pokemini"},
        {"snes", "SNES",
         snesFolders,
         {"sfc", "smc", "bs", "fig", "zip", "7z"},
         {"snes9x_libretro.so", "bsnes_libretro.so", "bsnes_mercury_balanced_libretro.so"},
         "snes9x"},
        {"snesmsu1", "Super Famicom MSU-1",
         msuFolders + snesFolders,
         {"sfc", "smc", "fig", "zip", "7z"},
         {"snes9x_libretro.so"},
         "snes9x"},
        {"satellaview", "Satellaview",
         {"Satellaview", "BS-X", "BSX"},
         {"bs", "sfc", "smc", "zip", "7z"},
         {"snes9x_libretro.so", "bsnes_libretro.so", "bsnes_mercury_balanced_libretro.so"},
         "snes9x"},
        {"pce", "TurboGrafx-16",
         {"TGFX16", "TurboGrafx16", "TurboGrafx-16", "PC Engine", "PCEngine", "PCE"},
         {"pce", "sgx", "cue", "chd", "zip", "7z"},
         {"mednafen_pce_fast_libretro.so", "mednafen_supergrafx_libretro.so"},
         "beetle-pce-fast"},
        {"supergrafx", "SuperGrafx",
         {"SuperGrafx", "Super Grafx"},
         {"sgx", "pce", "zip", "7z"},
         {"mednafen_supergrafx_libretro.so", "mednafen_pce_fast_libretro.so"},
         "beetle-supergrafx"},
        {"virtualboy", "Virtual Boy",
         {"VirtualBoy", "Virtual Boy", "VB"},
         {"vb", "vboy", "bin", "zip", "7z"},
         {"mednafen_vb_libretro.so"},
         "beetle-vb"},
        {"wonderswan", "WonderSwan",
         {"WonderSwan", "Wonder Swan", "WS"},
         {"ws", "wsc", "zip", "7z"},
         {"mednafen_wswan_libretro.so"},
         "beetle-wswan"},
        {"ngp", "Neo Geo Pocket",
         {"NGP", "NGPC", "NeoGeo Pocket", "Neo Geo Pocket", "NeoGeo Pocket Color", "Neo Geo Pocket Color"},
         {"ngp", "ngc", "zip", "7z"},
         {"race_libretro.so", "mednafen_ngp_libretro.so"},
         "race"},
        {"neogeo", "Neo Geo",
         {"NeoGeo", "Neo Geo", "NEOGEO"},
         {"zip", "7z"},
         {"fbneo_libretro.so", "fbalpha2012_neogeo_libretro.so"},
         "fbneo"},
        {"fbneo", "Arcade FBNeo",
         {"FBNeo", "FBN", "FinalBurnNeo", "Final Burn Neo", "Arcade"},
         {"zip", "7z"},
         {"fbneo_libretro.so"},
         "fbneo"},
        {"mame2003", "Arcade MAME 2003",
         {"MAME2003", "MAME 2003", "MAME", "Arcade MAME"},
         {"zip", "7z"},
         {"mame2003_plus_libretro.so", "mame2003_libretro.so", "mame2000_libretro.so"},
         "mame2003-plus"},
        {"psx", "PlayStation",
         {"PSX", "PS1", "PlayStation", "Playstation", "PlayStation1"},
         {"cue", "chd", "pbp", "m3u"},
         {"pcsx_rearmed_libretro.so", "mednafen_psx_hw_libretro.so",
          "mednafen_psx_libretro.so", "beetle_psx_hw_libretro.so",
          "beetle_psx_libretro.so", "swanstation_libretro.so"},
         "pcsx-rearmed"},
        {"doom", "Doom",
         {"Doom", "DOOM", "PrBoom"},
         {"wad", "iwad", "zip", "7z"},
         {"prboom_libretro.so"},
         "prboom"},
        {"quake", "Quake",
         {"Quake", "TyrQuake"},
         {"pak", "zip", "7z"},
         {"tyrquake_libretro.so"},
         "tyrquake"}
    };
}

const RetroBackend::SystemDef *RetroBackend::systemById(const QString &systemId) const
{
    static const QList<SystemDef> defs = systemDefinitions();
    for (const SystemDef &def : defs) {
        if (def.id == systemId)
            return &def;
    }
    return nullptr;
}

QString RetroBackend::corePath(const SystemDef &def, const QString &) const
{
    QStringList roots{
        QDir(m_appRoot).absoluteFilePath(QStringLiteral("vendor/retroarch/cores")),
        "/usr/lib/aarch64-linux-gnu/libretro",
        "/usr/lib/arm-linux-gnueabihf/libretro",
        "/usr/lib/x86_64-linux-gnu/libretro",
        "/usr/lib/libretro",
        "/usr/local/lib/libretro",
        "/opt/homebrew/lib/libretro"
    };
    if (RuntimePlatform::handheldBuild())
        roots.prepend(QStringLiteral("/opt/muos/share/core"));

    for (const QString &root : roots) {
        for (const QString &name : def.coreNames) {
            const QString candidate = QDir(root).absoluteFilePath(name);
            if (QFileInfo::exists(candidate))
                return candidate;
        }
    }

    return QString();
}

QVariantList RetroBackend::cachedSystems() const
{
    return m_serverSystems;
}

QVariantList RetroBackend::cachedGamesForSystem(const QString &systemId) const
{
    return m_serverGroups.value(systemId).toList();
}

QString RetroBackend::get_auth_state()
{
    return GameServer(m_dataRoot).paired() ? "authed" : "none";
}

QVariantMap RetroBackend::get_setup_status()
{
    return {{"paired", GameServer(m_dataRoot).paired()}, {"gameCacheAvailable", !m_serverSystems.isEmpty()}};
}

void RetroBackend::load_systems()
{
    loadServerGames(true);
}
void RetroBackend::load_games(const QString &systemId)
{
    emit gamesLoaded(cachedGamesForSystem(systemId));
}

void RetroBackend::refresh_game_cache()
{
    loadServerGames(true);
}

QVariantList RetroBackend::api_search_games(const QString &query, int limit)
{
    QVariantList result;
    const QString needle = query.trimmed();
    if (needle.isEmpty())
        return result;

    const int maxResults = std::max(1, std::min(limit <= 0 ? 10 : limit, 50));
    for (const QVariant &systemValue : cachedSystems()) {
        const QVariantMap system = systemValue.toMap();
        const QString systemId = system.value(QStringLiteral("id")).toString();
        if (systemId == "favorites" || systemId == "recent") continue;
        const QString systemLabel = system.value(QStringLiteral("label")).toString();

        for (const QVariant &gameValue : cachedGamesForSystem(systemId)) {
            QVariantMap game = gameValue.toMap();
            const QString title = game.value(QStringLiteral("title")).toString();
            if (!title.contains(needle, Qt::CaseInsensitive))
                continue;

            const QString path = game.value(QStringLiteral("path")).toString();
            QVariantMap item;
            item[QStringLiteral("id")] = QStringLiteral("game:%1:%2").arg(
                systemId,
                QString::fromLatin1(QUrl::toPercentEncoding(path)));
            item[QStringLiteral("module")] = QStringLiteral("game_center");
            item[QStringLiteral("kind")] = QStringLiteral("game");
            item[QStringLiteral("title")] = title.toUpper();
            item[QStringLiteral("system_id")] = systemId;
            item[QStringLiteral("system")] = systemLabel;
            item[QStringLiteral("path")] = path;
            item[QStringLiteral("folder")] = game.value(QStringLiteral("folder")).toString();
            result.append(item);

            if (result.size() >= maxResults)
                return result;
        }
    }

    return result;
}

QString RetroBackend::localBiosRoot() const
{
    // Tests must use the fixture's firmware, even in the ARM handheld build.
    if (RuntimePlatform::handheldBuild() && !QStandardPaths::isTestModeEnabled())
        return QStringLiteral("/run/muos/storage/bios");
    return QDir(m_dataRoot).filePath("retroarch/system");
}

// Check before downloading a large disc. A shared BIOS for another console
// must not mask firmware that is already on the player.
bool RetroBackend::checkFirmware(const QString &system, const QString &game, QVariantList *downloads)
{
    const QDir local(localBiosRoot());
    if (system == "psp") {
        if (downloads) downloads->clear();
        if (local.exists("PPSSPP/ppge_atlas.zim")) return true;
        // muOS ships the assets beside its standalone emulator. RetroArch
        // expects uppercase PPSSPP, and the SD filesystem may not support links.
        const QString assets = RuntimePlatform::handheldBuild()
            ? QStringLiteral("/opt/muos/share/emulator/ppsspp")
            : QStringLiteral("/usr/local/share/tater-tube/PPSSPP");
        if (QFileInfo::exists(assets + "/ppge_atlas.zim")) {
            if (!m_pspSystem) m_pspSystem = std::make_unique<QTemporaryDir>();
            if (m_pspSystem->isValid()) {
                const auto link = m_pspSystem->filePath("PPSSPP");
                if (QFileInfo::exists(link) || QFile::link(assets, link)) return true;
            }
        }
        emit errorOccurred("PSP NEEDS PPSSPP ASSETS IN BIOS/PPSSPP");
        return false;
    }
    QStringList required;
    const auto ext = QFileInfo(game).suffix().toLower();
    if (system == "3do") {
        required = {"panafz1.bin", "panafz10.bin", "panafz1j.bin", "panafz1j-norsa.bin",
                    "panafz10-norsa.bin", "panafz10e-anvil.bin", "panafz10e-anvil-norsa.bin",
                    "goldstar.bin", "sanyotry.bin", "3do_arcade_saot.bin"};
    } else if (system == "pcecd" || (system == "pce" && (ext == "cue" || ext == "chd"))) {
        required = {"syscard3.pce", "syscard3u.pce", "syscard2.pce", "syscard2u.pce", "syscard1.pce", "gexpress.pce"};
    } else if (system == "pcfx") required = {"pcfx.rom"};
    else if (system == "atarist") required = {"tos.img"};
    else if (system == "saturn") required = {"saturn_bios.bin"};
    else if (system == "neogeocd" || system == "dreamcast") {
        // These cores can use built-in firmware on some versions.
        const auto prefix = system == "neogeocd" ? QStringLiteral("neocd/") : QStringLiteral("dc/");
        if (downloads) downloads->removeIf([&](const QVariant &file) {
            return !file.toMap().value("name").toString().startsWith(prefix);
        });
        return true;
    } else return true;

    if (downloads) {
        downloads->removeIf([&](const QVariant &file) {
            const auto name = file.toMap().value("name").toString();
            return !required.contains(name) && !(system == "3do" && name.endsWith("-kanji.bin"));
        });
        for (const auto &file : *downloads)
            if (required.contains(file.toMap().value("name").toString())) return true;
        downloads->clear();
    }
    const auto serverRoot = m_serverSession.value("biosRoot").toString();
    const QDir root(serverRoot.isEmpty() ? local.path() : serverRoot);
    for (const auto &name : required) {
        if (QFileInfo(root.filePath(name)).isFile()) return true;
    }
    emit errorOccurred(QStringLiteral("%1 NEEDS BIOS: %2").arg(system.toUpper(), required.first()));
    return false;
}

QString RetroBackend::writeRetroarchConfig(const QString &system)
{
    const QString retroRoot = QDir(m_dataRoot).absoluteFilePath("retroarch");
    QDir().mkpath(retroRoot);
    QDir().mkpath(QDir(retroRoot).absoluteFilePath("saves"));
    QDir().mkpath(QDir(retroRoot).absoluteFilePath("states"));
    QDir().mkpath(QDir(retroRoot).absoluteFilePath("system"));

    const auto sessionPath = [this, &retroRoot](const QString &name) {
        return m_serverSession.value(name, QDir(retroRoot).absoluteFilePath(name)).toString();
    };
    const auto serverBios = m_serverSession.value("biosRoot").toString();
    const QString cfgPath = QDir(retroRoot).absoluteFilePath("retroarch-240mp.cfg");
    QSaveFile file(cfgPath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        qWarning("[RetroBackend] could not write RetroArch config: %s",
                 qPrintable(file.errorString()));
        return QString();
    }

    QTextStream out(&file);
    out << "video_fullscreen = \"true\"\n";
    out << "pause_nonactive = \"false\"\n";
    out << "quit_press_twice = \"false\"\n";
    out << "input_exit_emulator = \"escape\"\n";
    out << "input_exit_emulator_axis = \"nul\"\n";
    out << "input_exit_emulator_btn = \"nul\"\n";
    out << "input_driver = \"udev\"\n";
    out << "input_autodetect_enable = \"false\"\n";
    for (int player = 1; player <= 4; ++player) {
        out << "input_libretro_device_p" << player << " = \"1\"\n";
        out << "input_device_p" << player << " = \"1\"\n";
    }
    out << "menu_show_start_screen = \"false\"\n";
    if (!m_serverSession.isEmpty()) {
        out << "sort_savefiles_enable = \"false\"\n"
            << "sort_savestates_enable = \"false\"\n"
            << "savefiles_in_content_dir = \"false\"\n"
            << "savestates_in_content_dir = \"false\"\n";
    }
    out << "savestate_directory = \"" << escapeRetroValue(sessionPath("states")) << "\"\n";
    out << "savefile_directory = \"" << escapeRetroValue(sessionPath("saves")) << "\"\n";
    QString biosRoot = system == "psp" && m_pspSystem ? m_pspSystem->path() : localBiosRoot();
    // blueMSX needs its Databases and Machines directories alongside user BIOS files.
    if (RuntimePlatform::steamBuild() && (system == "msx" || system == "coleco")) {
        const QDir packaged(QDir(m_appRoot).filePath("vendor/retroarch/system/bluemsx"));
        const QDir destination(serverBios.isEmpty() ? biosRoot : serverBios);
        if (packaged.exists()) {
            QDirIterator it(packaged.path(), QDir::Files, QDirIterator::Subdirectories);
            while (it.hasNext()) {
                const auto from = it.next();
                const auto to = destination.filePath(packaged.relativeFilePath(from));
                if (!QFileInfo::exists(to)) {
                    QDir().mkpath(QFileInfo(to).absolutePath());
                    QFile::copy(from, to);
                }
            }
        }
    }
    out << "system_directory = \"" << escapeRetroValue(serverBios.isEmpty() ? biosRoot : serverBios) << "\"\n";
    out << "assets_directory = \"" << escapeRetroValue(QDir(retroRoot).absoluteFilePath("assets")) << "\"\n";

    const QVariantMap controllerMapping = loadControllerMapping(m_dataRoot);
    const QVariantMap bindings = controllerMapping.value(QStringLiteral("bindings")).toMap();
    if (!bindings.isEmpty()) {
        out << "input_joypad_driver = \"udev\"\n";

        const auto players = controllerMapping.value("players").toList();
        int unusedIndex = 0;
        for (const auto &entry : players) unusedIndex = qMax(unusedIndex, entry.toMap().value("joystick_index").toInt() + 1);
        for (int player = 1; player <= 4; ++player) {
            const auto profile = player <= players.size() ? players[player - 1].toMap() : QVariantMap();
            const auto playerBindings = players.isEmpty() ? bindings : profile.value("bindings").toMap();
            const int index = players.isEmpty() ? player - 1
                : profile.isEmpty() ? unusedIndex++ : profile.value("joystick_index").toInt();
            out << "input_player" << player << "_joypad_index = \"" << index << "\"\n";

            const auto writeMapped = [&](const QString &retroKey, const QString &bindingKey) {
                writeRetroBinding(out, player, retroKey, playerBindings.value(bindingKey).toMap());
            };

            writeMapped(QStringLiteral("up"), QStringLiteral("up"));
            writeMapped(QStringLiteral("down"), QStringLiteral("down"));
            writeMapped(QStringLiteral("left"), QStringLiteral("left"));
            writeMapped(QStringLiteral("right"), QStringLiteral("right"));
            writeMapped(QStringLiteral("b"), QStringLiteral("a"));
            writeMapped(QStringLiteral("a"), QStringLiteral("b"));
            writeMapped(QStringLiteral("y"), QStringLiteral("x"));
            writeMapped(QStringLiteral("x"), QStringLiteral("y"));
            writeMapped(QStringLiteral("select"), QStringLiteral("select"));
            writeMapped(QStringLiteral("start"), QStringLiteral("start"));
            writeMapped(QStringLiteral("l"), QStringLiteral("l"));
            writeMapped(QStringLiteral("r"), QStringLiteral("r"));
            writeMapped(QStringLiteral("l2"), QStringLiteral("l2"));
            writeMapped(QStringLiteral("r2"), QStringLiteral("r2"));
            writeMapped(QStringLiteral("l3"), QStringLiteral("l3"));
            writeMapped(QStringLiteral("r3"), QStringLiteral("r3"));
            writeMapped(QStringLiteral("l_x_minus"), QStringLiteral("l_x_minus"));
            writeMapped(QStringLiteral("l_x_plus"), QStringLiteral("l_x_plus"));
            writeMapped(QStringLiteral("l_y_minus"), QStringLiteral("l_y_minus"));
            writeMapped(QStringLiteral("l_y_plus"), QStringLiteral("l_y_plus"));
            writeMapped(QStringLiteral("r_x_minus"), QStringLiteral("r_x_minus"));
            writeMapped(QStringLiteral("r_x_plus"), QStringLiteral("r_x_plus"));
            writeMapped(QStringLiteral("r_y_minus"), QStringLiteral("r_y_minus"));
            writeMapped(QStringLiteral("r_y_plus"), QStringLiteral("r_y_plus"));
        }
    }

    if (detectHeadlessMode()) {
        out << "audio_driver = \"alsa\"\n";
        const QString hdmiCard = connectedPiHdmiAudioCard();
        if (!hdmiCard.isEmpty())
            out << "audio_device = \"sysdefault:CARD=" << hdmiCard << "\"\n";
        else if (hasPiHeadphonesAudioDevice())
            out << "audio_device = \"sysdefault:CARD=Headphones\"\n";
    }

    out.flush();
    if (!file.commit()) {
        qWarning("[RetroBackend] could not commit RetroArch config: %s",
                 qPrintable(file.errorString()));
        return QString();
    }
    return cfgPath;
}

void RetroBackend::launch_game(const QString &systemId, const QString &path)
{
    if (m_cacheMaintenance) { emit errorOccurred("Storage maintenance is running. Please try again shortly."); return; }
    if (systemId == QLatin1String(kPortsSystemId)) {
        QString portId;
        QString romPath;
        if (!parseGamePortVirtualPath(path, &portId, &romPath)) {
            emit errorOccurred(QStringLiteral("INVALID GAME PORT ENTRY"));
            return;
        }
        launch_port(portId, romPath);
        return;
    }
    beginServerGame(systemId, path);
}

void RetroBackend::launchLocalGame(const QString &systemId, const QString &path)
{
    const SystemDef *def = systemById(systemId);
    if (!def) {
        emit errorOccurred(QStringLiteral("UNKNOWN RETRO SYSTEM"));
        return;
    }

    const QString bin = retroarchPath();
    if (bin.isEmpty()) {
        emit errorOccurred(QStringLiteral("RETROARCH IS NOT INSTALLED"));
        return;
    }

    const QString core = corePath(*def);
    if (core.isEmpty()) {
        emit errorOccurred(QStringLiteral("MISSING RETRO CORE: %1").arg(def->corePackage));
        return;
    }

    if (!pathIsInside(path, QDir(m_dataRoot).filePath("rom-cache/files"))) {
        emit errorOccurred(QStringLiteral("ROM IS OUTSIDE THE DOWNLOAD CACHE"));
        return;
    }
    if (!checkFirmware(systemId, path)) return;

    const QFileInfo gameInfo(path);
    if (!gameInfo.exists() || !gameInfo.isFile()) {
        emit errorOccurred(QStringLiteral("ROM FILE NOT FOUND"));
        return;
    }

    stop_game();

    const QString cfgPath = writeRetroarchConfig(systemId);
    if (cfgPath.isEmpty()) {
        emit errorOccurred(QStringLiteral("COULD NOT WRITE RETROARCH CONFIG"));
        return;
    }

    m_currentTitle = cleanGameTitle(gameInfo.fileName());
    m_processLogName = QStringLiteral("retroarch");
    m_processFailureMessage = QStringLiteral("RETROARCH PLAYBACK FAILED");
    qInfo("[RetroBackend] selected game: system=%s title=%s path=%s",
          qPrintable(systemId),
          qPrintable(m_currentTitle),
          qPrintable(gameInfo.canonicalFilePath()));
    m_process = new QProcess(this);
    m_process->setProcessChannelMode(QProcess::MergedChannels);
    connect(m_process, &QProcess::readyRead, this, [this]() {
        const QByteArray out = m_process ? m_process->readAll() : QByteArray();
        if (!out.isEmpty())
            qWarning("[%s] %s", qPrintable(m_processLogName), out.trimmed().constData());
    });
    connect(m_process, &QProcess::started, this, [this]() {
        emit runningChanged(true);
        emit gameStarted(m_currentTitle);
    });
    connect(m_process,
            QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, &RetroBackend::onProcessFinished);
    connect(m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart || !m_process)
            return;
        m_process->deleteLater();
        m_process = nullptr;
        restoreHeadlessDisplay();
        emit runningChanged(false);
        emit gameFinished();
        emit errorOccurred(QStringLiteral("COULD NOT START GAME"));
    });

    QStringList args{
        QStringLiteral("--config"), cfgPath,
        QStringLiteral("--verbose"),
        QStringLiteral("-L"), core,
        gameInfo.canonicalFilePath()
    };
    if (RuntimePlatform::handheldBuild()) {
        args = {QStringLiteral("--config"),
                QStringLiteral("/opt/muos/share/emulator/retroarch/retroarch.default.cfg"),
                QStringLiteral("--appendconfig"), cfgPath + QStringLiteral("|/opt/muos/device/control/retroarch.device.cfg"),
                QStringLiteral("--verbose"), QStringLiteral("-L"), core,
                gameInfo.canonicalFilePath()};
    }

    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("APP_ROOT"), m_appRoot);
    env.insert(QStringLiteral("XDG_CONFIG_HOME"), QDir(m_dataRoot).absoluteFilePath("retroarch/config"));
    env.insert(QStringLiteral("XDG_DATA_HOME"), QDir(m_dataRoot).absoluteFilePath("retroarch/data"));
    env.insert(QStringLiteral("XDG_CACHE_HOME"), QDir(m_dataRoot).absoluteFilePath("retroarch/cache"));

    m_headlessMode = detectHeadlessMode();
    if (m_headlessMode) {
        env.remove(QStringLiteral("DISPLAY"));
        env.remove(QStringLiteral("WAYLAND_DISPLAY"));
        prepareHeadlessLaunch();
    } else {
        env.remove(QStringLiteral("WAYLAND_DISPLAY"));
    }
    m_process->setProcessEnvironment(env);

    qInfo("[RetroBackend] launching RetroArch: %s %s",
          qPrintable(bin), qPrintable(args.join(' ')));
    m_process->start(bin, args);
}

void RetroBackend::launch_port(const QString &portId, const QString &romPath)
{
    if (m_cacheMaintenance) { emit errorOccurred("Storage maintenance is running. Please try again shortly."); return; }
    beginServerGame("ports", romPath, portId);
}

RomCache::Progress RetroBackend::preparationProgress(const std::shared_ptr<std::atomic_bool> &cancelled,
                                                    const QString &localPhase)
{
    auto timer = std::make_shared<QElapsedTimer>();
    auto last = std::make_shared<qint64>(-100);
    return [this, cancelled, timer, last, localPhase](qint64 received, qint64 total) {
        if (!timer->isValid()) timer->start();
        const qint64 elapsed = timer->elapsed();
        if (cancelled->load() || (received != total && elapsed - *last < 100)) return;
        *last = elapsed;
        const double speed = received * 1000.0 / std::max(qint64(1), elapsed);
        QMetaObject::invokeMethod(this, [this, cancelled, received, total, speed, localPhase]() {
            if (cancelled->load() || cancelled != m_portPreparationCancelled) return;
            if (localPhase.isEmpty()) emit downloadProgress(received, total, speed);
            else emit portSetupProgress(localPhase, received, total);
        }, Qt::QueuedConnection);
    };
}

void RetroBackend::preparePort(const QString &portId, const QString &engine, const QString &romPath)
{
    if (m_portPreparationWatcher) {
        emit errorOccurred(QStringLiteral("THE PREVIOUS PORT PREPARATION IS STILL CLOSING"));
        return;
    }
    stop_game();
    GamePortDefinition port;
    for (const auto &candidate : GamePortCatalog::load(m_appRoot))
        if (candidate.id == portId) { port = candidate; break; }
    if (m_serverSession.value("port").toString() == portId)
        port.storageId = m_serverSession.value("portStorageId").toString();
    const bool managed = engine == GamePortCatalog::managedLauncher(m_appRoot);
    const QString dataRoot = m_dataRoot;
    const qint64 limit = RomCache::configuredLimit(setting(QStringLiteral("rom_cache_limit")));
    auto cancelled = std::make_shared<std::atomic_bool>(false);
    m_portPreparationCancelled = cancelled;
    auto *watcher = new QFutureWatcher<QVariantMap>(this);
    m_portPreparationWatcher = watcher;
    connect(watcher, &QFutureWatcher<QVariantMap>::finished, this, [this, watcher, cancelled, portId]() {
        const QVariantMap result = watcher->result();
        m_portPreparationWatcher = nullptr;
        watcher->deleteLater();
        emit runningChanged(false);
        if (cancelled->load()) return;
        if (!result.value(QStringLiteral("ok")).toBool()) {
            emit errorOccurred(result.value(QStringLiteral("error")).toString());
            return;
        }
        launchLocalPort(portId, result.value(QStringLiteral("path")).toString());
    });
    const auto phase = QStringLiteral("PREPARING PORT DATA");
    const auto progress = preparationProgress(cancelled, phase);
    emit runningChanged(true);
    emit gamePreparing(port.title);
    emit portSetupProgress(phase, 0, QFileInfo(romPath).size());
    const auto setupProgress = [this, cancelled](const QString &phase, qint64 received, qint64 total) {
        QMetaObject::invokeMethod(this, [this, cancelled, phase, received, total]() {
            if (!cancelled->load()) emit portSetupProgress(phase, received, total);
        }, Qt::QueuedConnection);
    };
    watcher->setFuture(QtConcurrent::run([port, engine, romPath, dataRoot, cancelled, progress, limit,
                                         managed, setupProgress]() {
        QString staged, error;
        const bool ok = GamePortCatalog::stageRom(port, romPath, dataRoot, &staged, &error, engine,
                                                  [cancelled]() { return cancelled->load(); }, progress, limit);
        if (ok && managed && !cancelled->load()) {
            setupProgress(QStringLiteral("CHECKING PORT ENGINE"), 0, 0);
            error = GamePortCatalog::prepareEngine(engine, port.id,
                GamePortCatalog::portUserRoot(dataRoot, port), staged,
                [cancelled]() { return cancelled->load(); }, setupProgress);
            if (!error.isEmpty())
                return QVariantMap{{"ok", false}, {"error", error}};
        }
        return QVariantMap{{QStringLiteral("ok"), ok}, {QStringLiteral("path"), staged},
                           {QStringLiteral("error"), error.isEmpty() ? QStringLiteral("PORT ROM PREPARATION FAILED") : error}};
    }));
}

void RetroBackend::launchLocalPort(const QString &portId, const QString &romPath)
{
    GamePortDefinition port;
    bool found = false;
    for (const GamePortDefinition &candidate : GamePortCatalog::load(m_appRoot)) {
        if (candidate.id == portId) {
            port = candidate;
            found = true;
            break;
        }
    }
    if (!found || GamePortCatalog::executableNames(port).isEmpty()) {
        emit errorOccurred(QStringLiteral("THIS GAME PORT IS NOT AVAILABLE ON THIS SYSTEM"));
        return;
    }

    const QString engine = GamePortCatalog::findEngine(
        port, m_appRoot, m_dataRoot, configuredPortsPath());
    if (engine.isEmpty()) {
        emit errorOccurred(QStringLiteral("PORT ENGINE NOT INSTALLED. SET PORT ENGINES PATH IN GAME CENTER SETTINGS"));
        return;
    }

    const bool headlessMode = detectHeadlessMode();
    QString launchProgram = engine;
    const bool useWaylandCompositor = port.id == QLatin1String("dusklight")
        && headlessMode && !RuntimePlatform::handheldBuild();
    if (romPath.trimmed().isEmpty()) {
        emit errorOccurred(QStringLiteral("SUPPORTED ORIGINAL ROM NOT FOUND. REFRESH THE GAME LIST AFTER ADDING IT"));
        return;
    }

    if (!QFileInfo(romPath).isFile()) {
        emit errorOccurred(QStringLiteral("PORT ROM FILE NOT FOUND. REFRESH THE GAME LIST"));
        return;
    }

    if (m_serverSession.value("port").toString() == portId)
        port.storageId = m_serverSession.value("portStorageId").toString();
    const QString userRoot = GamePortCatalog::portUserRoot(m_dataRoot, port);
    const bool allowedRom = pathIsInside(romPath, QDir(m_dataRoot).filePath("rom-cache/files"))
        || pathIsInside(romPath, userRoot);
    if (!allowedRom) {
        emit errorOccurred(QStringLiteral("PORT ROM PATH IS OUTSIDE THE GAME LIBRARY"));
        return;
    }

    if (useWaylandCompositor) {
        launchProgram = QStandardPaths::findExecutable(
            QStringLiteral("cage"), executableSearchPaths());
        if (launchProgram.isEmpty()) {
            emit errorOccurred(QStringLiteral(
                "DUSKLIGHT DISPLAY RUNTIME IS NOT INSTALLED. RUN TATER TUBE UPDATE"));
            return;
        }
    }

    QString stagedRom = romPath;

    stop_game();

    QDir().mkpath(userRoot);
    QStringList preparationArchives;
    // Lighthouse and PaperBoat have interactive setup screens. Give them
    // the display immediately so the player can answer their prompts.
    if (RuntimePlatform::handheldBuild()) {
        if (port.id == QLatin1String("starship"))
            preparationArchives = {QStringLiteral("sf64.o2r")};
        else if (port.id == QLatin1String("spaghettikart"))
            preparationArchives = {QStringLiteral("mk64.o2r")};
        else if (port.id == QLatin1String("2ship2harkinian"))
            preparationArchives = {QStringLiteral("mm.o2r"), QStringLiteral("mm.otr")};
        for (QString &path : preparationArchives)
            path = QDir(userRoot).absoluteFilePath(path);
    }
    const auto archivesReady = [preparationArchives]() {
        return std::any_of(preparationArchives.begin(), preparationArchives.end(),
                           [](const QString &path) { return QFileInfo(path).size() > 0; });
    };
    const bool needsPreparation = !preparationArchives.isEmpty() && !archivesReady();
    m_currentTitle = port.title;
    m_currentPortId = port.id;
    m_gamePortOutput.clear();
    m_processLogName = QStringLiteral("game-port");
    m_processFailureMessage = QStringLiteral("GAME PORT CLOSED WITH AN ERROR");
    m_process = new QProcess(this);
#ifdef Q_OS_LINUX
    // Keep ROM extraction helpers in the port's own group so Home stops the
    // complete launch, including a helper still generating local game assets.
    m_process->setChildProcessModifier([]() {
        ::setpgid(0, 0);
        ::prctl(PR_SET_PDEATHSIG, SIGTERM);
    });
#endif
    m_process->setWorkingDirectory(QFileInfo(engine).absolutePath());
    m_process->setProcessChannelMode(QProcess::MergedChannels);
    connect(m_process, &QProcess::readyRead, this, [this]() {
        const QByteArray out = m_process ? m_process->readAll() : QByteArray();
        appendGamePortOutput(&m_gamePortOutput, out);
        if (!out.isEmpty())
            qWarning("[%s] %s", qPrintable(m_processLogName), out.trimmed().constData());
    });
    connect(m_process, &QProcess::started, this, [this, needsPreparation, archivesReady]() {
        emit runningChanged(true);
        if (!needsPreparation) {
            emit gameStarted(m_currentTitle);
            return;
        }
        emit gamePreparing(m_currentTitle);
        auto *timer = new QTimer(m_process);
        timer->setInterval(100);
        connect(timer, &QTimer::timeout, m_process, [this, timer, archivesReady]() {
            if (!m_process || m_process->state() != QProcess::Running) {
                timer->stop();
                return;
            }
            if (archivesReady()) {
                timer->stop();
                prepareHeadlessLaunch();
                emit gameStarted(m_currentTitle);
            }
        });
        timer->start();
    });
    connect(m_process,
            QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, &RetroBackend::onProcessFinished);
    connect(m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart || !m_process)
            return;
        m_process->deleteLater();
        m_process = nullptr;
        restoreHeadlessDisplay();
        emit runningChanged(false);
        emit gameFinished();
        emit errorOccurred(QStringLiteral("COULD NOT START GAME"));
    });

    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("APP_ROOT"), m_appRoot);
    env.insert(QStringLiteral("XDG_CONFIG_HOME"), QDir(userRoot).absoluteFilePath("config"));
    env.insert(QStringLiteral("XDG_DATA_HOME"), QDir(userRoot).absoluteFilePath("data"));
    env.insert(QStringLiteral("XDG_CACHE_HOME"), QDir(userRoot).absoluteFilePath("cache"));
    env.insert(QStringLiteral("TATER_TUBE_PORT_ID"), port.id);
    env.insert(QStringLiteral("TATER_TUBE_PORT_ENGINE_DIR"), QFileInfo(engine).absolutePath());
    env.insert(QStringLiteral("TATER_TUBE_PORT_USER_ROOT"), userRoot);
    env.insert(QStringLiteral("TATER_TUBE_PORT_ROM"), stagedRom);
    env.remove(QStringLiteral("TATER_TUBE_CRT_WIDTH"));
    env.remove(QStringLiteral("TATER_TUBE_CRT_HEIGHT"));
#ifdef Q_OS_LINUX
    // SDL's default ALSA device can point at a disconnected Pi HDMI port.
    // Route only the native game-port child to the connector Tater Tube is
    // displaying on, without changing mpv or the app-wide audio environment.
    const QString piAudioDevice = connectedPiAudioDevice();
    if (!piAudioDevice.isEmpty()) {
        env.insert(QStringLiteral("SDL_AUDIODRIVER"), QStringLiteral("alsa"));
        env.insert(QStringLiteral("AUDIODEV"), piAudioDevice);
        env.insert(QStringLiteral("SDL_AUDIO_ALSA_DEFAULT_DEVICE"), piAudioDevice);
    }
#endif
#ifdef Q_OS_LINUX
    // Native ports must not inherit the app's private library stack. Keeping
    // only sibling port libraries avoids mixing incompatible dependency sets.
    QStringList libraries{QFileInfo(engine).absolutePath()};
    // This Steam engine depends on SDL and libcurl in the portable app.
    if (RuntimePlatform::steamBuild() && port.id == "sm64coopdx")
        libraries += env.value("LD_LIBRARY_PATH").split(':', Qt::SkipEmptyParts);
    env.insert(QStringLiteral("LD_LIBRARY_PATH"), libraries.join(':'));
#endif

    const QSize compositeMode = activeCompositeDisplayMode();
    const QSize wideDisplayMode =
        compositeMode.isValid() ? QSize() : activeWideDisplayMode();
    prepareManagedPortConfig(port.id, userRoot, wideDisplayMode);
    if (compositeMode.isValid()) {
        env.insert(QStringLiteral("TATER_TUBE_CRT_WIDTH"),
                   QString::number(compositeMode.width()));
        env.insert(QStringLiteral("TATER_TUBE_CRT_HEIGHT"),
                   QString::number(compositeMode.height()));
        qInfo("[RetroBackend] applying composite port mode: %dx%d",
              compositeMode.width(), compositeMode.height());
    }

    m_headlessMode = headlessMode;
    if (m_headlessMode) {
        env.remove(QStringLiteral("DISPLAY"));
        env.remove(QStringLiteral("WAYLAND_DISPLAY"));
        if (useWaylandCompositor)
            env.insert(QStringLiteral("SDL_VIDEODRIVER"), QStringLiteral("wayland"));
        if (needsPreparation)
            m_framebufferSession.begin(false);
        else
            prepareHeadlessLaunch();
    } else {
        env.remove(QStringLiteral("WAYLAND_DISPLAY"));
    }
    m_process->setProcessEnvironment(env);

    QStringList args = GamePortCatalog::launchArguments(
        port, engine, stagedRom, userRoot, compositeMode);
    if (engine == GamePortCatalog::managedLauncher(m_appRoot)) {
        launchProgram = QStringLiteral("/usr/bin/python3");
        args = {QStringLiteral("-I"), engine, QStringLiteral("--launch")};
    }
    if (useWaylandCompositor) {
        args.prepend(engine);
        args.prepend(QStringLiteral("--"));
    }
    qInfo("[RetroBackend] launching game port %s: %s %s",
          qPrintable(port.id), qPrintable(launchProgram), qPrintable(args.join(' ')));
    m_process->start(launchProgram, args);
}

void RetroBackend::stop_game()
{
    if (m_portPreparationWatcher && m_portPreparationCancelled
            && !m_portPreparationCancelled->exchange(true)) {
        emit runningChanged(false);
        emit gameFinished();
    }
    if (!m_process)
        return;

    if (m_process->state() != QProcess::NotRunning) {
#ifdef Q_OS_LINUX
        const pid_t portGroup = m_currentPortId.isEmpty()
            ? 0 : static_cast<pid_t>(m_process->processId());
        if (portGroup > 0)
            ::kill(-portGroup, SIGTERM);
#endif
        m_process->terminate();
        if (!m_process->waitForFinished(2500)) {
            if (m_process) {
                m_process->kill();
                m_process->waitForFinished(1000);
            }
        }
#ifdef Q_OS_LINUX
        if (portGroup > 0)
            ::kill(-portGroup, SIGKILL);
#endif
    }
}

void RetroBackend::get_retro_system_options()
{
    QVariantList options;
    for (const QVariant &item : cachedSystems()) {
        const QVariantMap system = item.toMap();
        QVariantMap option;
        option["id"] = system.value("id");
        option["label"] = system.value("label");
        options.append(option);
    }
    emit dynamicOptionsReady(QStringLiteral("systems"), options);
}

void RetroBackend::load_core_install_status_options()
{
    emitCoreInstallStatus();
}

void RetroBackend::install_game_cores()
{
    if (RuntimePlatform::steamBuild()) {
        m_coreInstallStatus = QStringLiteral("BUNDLED WITH TATER TUBE");
        emitCoreInstallStatus();
        return;
    }
    if (RuntimePlatform::handheldBuild()) {
        m_coreInstallStatus = QDir(QStringLiteral("/opt/muos/share/core")).exists()
            ? QStringLiteral("ALREADY INSTALLED") : QStringLiteral("MISSING");
        emitCoreInstallStatus();
        return;
    }
#ifndef Q_OS_LINUX
    m_coreInstallStatus = QStringLiteral("PI ONLY");
    emitCoreInstallStatus();
    return;
#else
    if (m_coreInstallProcess && m_coreInstallProcess->state() != QProcess::NotRunning) {
        m_coreInstallStatus = QStringLiteral("INSTALLING...");
        emitCoreInstallStatus();
        return;
    }

    const QFileInfo helperInfo(QString::fromUtf8(kRetroCoreHelper));
    if (!helperInfo.exists() || !helperInfo.isExecutable()) {
        m_coreInstallStatus = QStringLiteral("HELPER N/A");
        emitCoreInstallStatus();
        return;
    }

    const QFileInfo sudoInfo(QStringLiteral("/usr/bin/sudo"));
    const QString sudoPath = sudoInfo.exists() ? QStringLiteral("/usr/bin/sudo")
                                               : QStringLiteral("sudo");

    if (m_coreInstallProcess) {
        m_coreInstallProcess->deleteLater();
        m_coreInstallProcess = nullptr;
    }

    m_coreInstallProcess = new QProcess(this);
    m_coreInstallProcess->setProcessChannelMode(QProcess::MergedChannels);
    connect(m_coreInstallProcess,
            QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, &RetroBackend::onCoreInstallFinished);
    m_coreInstallProcess->start(sudoPath, {
        QStringLiteral("-n"),
        QString::fromUtf8(kRetroCoreHelper),
        QStringLiteral("install")
    });

    if (!m_coreInstallProcess->waitForStarted(2000)) {
        m_coreInstallStatus = QStringLiteral("START FAILED");
        m_coreInstallProcess->deleteLater();
        m_coreInstallProcess = nullptr;
        emitCoreInstallStatus();
        return;
    }

    m_coreInstallStatus = QStringLiteral("INSTALLING...");
    emitCoreInstallStatus();
#endif
}

void RetroBackend::onSettingChanged(const QString &moduleId, const QString &key, const QVariant &value)
{
    Q_UNUSED(value)
    const bool pairing = moduleId == "com.240mp.usenet"
        && (key == "tater_server_url" || key == "tater_server_token");
    if (moduleId != QString::fromUtf8(kModuleId) && !pairing) return;
    if (pairing || key == "ports_path" || key == "enabled") {
        if (pairing) m_coreGamePicks.clear();
        m_serverGroups.clear();
        m_serverSystems.clear();
        m_serverCatalog.clear();
        m_gamePicks.clear();
        emit gamePicksChanged();
        loadServerGames(false);
    }
    if (pairing || key == "ports_path") emit authStateChanged();
}

void RetroBackend::onProcessFinished(int exitCode, QProcess::ExitStatus exitStatus)
{
    finishServerGame();
    const QString logName = m_processLogName;
    const QString failureMessage = m_processFailureMessage;
    const QString portId = m_currentPortId;
    QProcess *finished = m_process;
    if (finished) {
        const QByteArray remaining = finished->readAll();
        appendGamePortOutput(&m_gamePortOutput, remaining);
        if (!remaining.isEmpty())
            qWarning("[%s] %s", qPrintable(logName), remaining.trimmed().constData());
        finished->deleteLater();
        m_process = nullptr;
    }

    restoreHeadlessDisplay();
    emit runningChanged(false);
    emit gameFinished();

    // Sonic returns success even when the combined ROM failed to load.
    if (exitStatus != QProcess::NormalExit || exitCode != 0
        || (portId == "sonic3air" && m_gamePortOutput.contains("ROM loading failed"))) {
        qWarning("[RetroBackend] %s exited with code %d", qPrintable(logName), exitCode);
        QString errorMessage = failureMessage;
        if (!portId.isEmpty()) {
            const QString logDirectory = QDir(m_dataRoot).absoluteFilePath(
                QStringLiteral("logs"));
            const QString logPath = QDir(logDirectory).absoluteFilePath(
                QStringLiteral("game-port-%1.log").arg(portId));
            QDir().mkpath(logDirectory);
            QSaveFile log(logPath);
            QString savedLogPath;
            if (log.open(QIODevice::WriteOnly | QIODevice::Text)) {
                log.write("PORT_ID=" + portId.toUtf8() + '\n');
                log.write("EXIT_CODE=" + QByteArray::number(exitCode) + '\n');
                log.write("EXIT_STATUS="
                          + QByteArray::number(static_cast<int>(exitStatus)) + "\n\n");
                log.write(m_gamePortOutput);
                if (log.commit())
                    savedLogPath = logPath;
            }
            errorMessage = gamePortFailureMessage(
                portId, m_gamePortOutput, savedLogPath);
        }
        emit errorOccurred(errorMessage);
    }

    m_currentPortId.clear();
    m_gamePortOutput.clear();
    m_processLogName = QStringLiteral("retroarch");
    m_processFailureMessage = QStringLiteral("RETROARCH PLAYBACK FAILED");
}

void RetroBackend::onCoreInstallFinished(int exitCode, QProcess::ExitStatus exitStatus)
{
    QProcess *finished = m_coreInstallProcess;
    if (finished) {
        const QByteArray remaining = finished->readAll();
        if (!remaining.isEmpty())
            qInfo("[retro-core] %s", remaining.trimmed().constData());
        finished->deleteLater();
        m_coreInstallProcess = nullptr;
    }

    const bool ok = exitStatus == QProcess::NormalExit && exitCode == 0;
    m_coreInstallStatus = ok ? QStringLiteral("DONE") : QStringLiteral("FAILED");
    if (ok) {
        loadServerGames(false);
        emit authStateChanged();
    }
    emitCoreInstallStatus();
}

bool RetroBackend::detectHeadlessMode() const
{
#ifdef Q_OS_LINUX
    return qEnvironmentVariableIsEmpty("DISPLAY") && qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY");
#else
    return false;
#endif
}

bool RetroBackend::hasPiHeadphonesAudioDevice() const
{
#ifdef Q_OS_LINUX
    QFile cards(QStringLiteral("/proc/asound/cards"));
    if (!cards.open(QIODevice::ReadOnly | QIODevice::Text))
        return false;
    return QString::fromUtf8(cards.readAll()).contains(QStringLiteral("Headphones"),
                                                       Qt::CaseInsensitive);
#else
    return false;
#endif
}

int RetroBackend::getActiveVt() const
{
#ifdef Q_OS_LINUX
    QFile f("/sys/class/tty/tty0/active");
    if (!f.open(QIODevice::ReadOnly))
        return -1;
    const QString name = QString::fromLatin1(f.readAll()).trimmed();
    bool ok = false;
    const int n = name.mid(3).toInt(&ok);
    return ok ? n : -1;
#else
    return -1;
#endif
}

int RetroBackend::findFreeVt() const
{
#ifdef Q_OS_LINUX
    bool envOk = false;
    int configuredVt = qEnvironmentVariableIntValue("MP240_RETRO_VT", &envOk);
    if (!envOk)
        configuredVt = qEnvironmentVariableIntValue("MP240_MPV_VT", &envOk);
    const int preferredVt = envOk ? configuredVt : 12;
    const int activeVt = getActiveVt();
    if (preferredVt > 0 && preferredVt <= 63 && preferredVt != activeVt)
        return preferredVt;

    int fd = ::open("/dev/tty0", O_WRONLY);
    if (fd < 0)
        return 7;
    int n = -1;
    ::ioctl(fd, VT_OPENQRY, &n);
    ::close(fd);
    return (n > 0) ? n : 7;
#else
    return -1;
#endif
}

void RetroBackend::switchToVt(int vt)
{
#ifdef Q_OS_LINUX
    int fd = ::open("/dev/tty0", O_WRONLY);
    if (fd < 0) {
        qWarning("[RetroBackend] switchToVt %d: open /dev/tty0 failed: %s",
                 vt, strerror(errno));
        return;
    }
    if (::ioctl(fd, VT_ACTIVATE, vt) < 0)
        qWarning("[RetroBackend] VT_ACTIVATE %d failed: %s", vt, strerror(errno));
    if (::ioctl(fd, VT_WAITACTIVE, vt) < 0)
        qWarning("[RetroBackend] VT_WAITACTIVE %d failed: %s", vt, strerror(errno));
    ::close(fd);
#else
    Q_UNUSED(vt)
#endif
}

int RetroBackend::findQtDrmFd() const
{
#ifdef Q_OS_LINUX
    QDir fdDir("/proc/self/fd");
    const QStringList entries = fdDir.entryList(QDir::Files | QDir::System);
    for (const QString &entry : entries) {
        bool ok = false;
        const int fd = entry.toInt(&ok);
        if (!ok)
            continue;
        struct stat st {};
        if (::fstat(fd, &st) < 0)
            continue;
        if (!S_ISCHR(st.st_mode))
            continue;
        if (major(st.st_rdev) != 226)
            continue;
        if (minor(st.st_rdev) >= 64)
            continue;
        if (::ioctl(fd, DRM_IOCTL_DROP_MASTER, 0) == 0)
            return fd;
    }
    return -1;
#else
    return -1;
#endif
}

void RetroBackend::prepareHeadlessLaunch()
{
    if (RuntimePlatform::handheldBuild()
            && RuntimePlatform::framebufferVideo(QProcessEnvironment::systemEnvironment())) {
        m_framebufferSession.begin();
        return;
    }
#ifdef Q_OS_LINUX
    if (m_previousVt > 0)
        return;

    m_previousVt = getActiveVt();
    m_qtDrmFd = -1;
    m_qtDrmMasterDropped = false;

    switchToVt(findFreeVt());
    m_qtDrmFd = findQtDrmFd();
    if (m_qtDrmFd < 0) {
        qWarning("[RetroBackend] could not find Qt DRM fd");
        return;
    }

    m_qtDrmMasterDropped = true;
    saveDrmCrtcState(m_qtDrmFd);
#endif
}

void RetroBackend::restoreHeadlessDisplay()
{
    if (m_framebufferSession.active()) {
        m_framebufferSession.restore();
        return;
    }
#ifdef Q_OS_LINUX
    if (m_qtDrmFd >= 0) {
        if (m_qtDrmMasterDropped && ::ioctl(m_qtDrmFd, DRM_IOCTL_SET_MASTER, 0) < 0)
            qWarning("[RetroBackend] drmSetMaster failed: %s", strerror(errno));
        restoreDrmCrtcState(m_qtDrmFd);
    }

    const int previous = m_previousVt;
    m_previousVt = -1;
    m_qtDrmFd = -1;
    m_qtDrmMasterDropped = false;
    if (previous > 0)
        switchToVt(previous);
#endif
}

#ifdef Q_OS_LINUX
void RetroBackend::saveDrmCrtcState(int fd)
{
    m_savedDrm = {};
    drmModeResPtr res = drmModeGetResources(fd);
    if (!res) {
        qWarning("[RetroBackend] saveDrmCrtcState: drmModeGetResources failed");
        return;
    }

    for (int i = 0; i < res->count_crtcs && !m_savedDrm.valid; ++i) {
        drmModeCrtcPtr crtc = drmModeGetCrtc(fd, res->crtcs[i]);
        if (!crtc)
            continue;

        if (crtc->mode_valid) {
            m_savedDrm.crtcId = crtc->crtc_id;
            m_savedDrm.fbId = crtc->buffer_id;
            m_savedDrm.x = crtc->x;
            m_savedDrm.y = crtc->y;
            m_savedDrm.mode = crtc->mode;

            for (int j = 0; j < res->count_connectors; ++j) {
                drmModeConnectorPtr conn = drmModeGetConnector(fd, res->connectors[j]);
                if (!conn)
                    continue;
                if (conn->encoder_id) {
                    drmModeEncoderPtr enc = drmModeGetEncoder(fd, conn->encoder_id);
                    if (enc) {
                        if (enc->crtc_id == m_savedDrm.crtcId) {
                            m_savedDrm.connectorId = conn->connector_id;
                            m_savedDrm.valid = true;
                        }
                        drmModeFreeEncoder(enc);
                    }
                }
                drmModeFreeConnector(conn);
                if (m_savedDrm.valid)
                    break;
            }
        }
        drmModeFreeCrtc(crtc);
    }
    drmModeFreeResources(res);
}

void RetroBackend::restoreDrmCrtcState(int fd)
{
    if (!m_savedDrm.valid)
        return;

    const int ret = drmModeSetCrtc(fd,
                                   m_savedDrm.crtcId,
                                   m_savedDrm.fbId,
                                   m_savedDrm.x,
                                   m_savedDrm.y,
                                   &m_savedDrm.connectorId,
                                   1,
                                   &m_savedDrm.mode);
    if (ret < 0)
        qWarning("[RetroBackend] drmModeSetCrtc restore failed: %s", strerror(errno));

    m_savedDrm.valid = false;
}
#endif
