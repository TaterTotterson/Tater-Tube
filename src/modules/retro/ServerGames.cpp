#include "RetroBackend.h"
#include "GamePortCatalog.h"
#include <QDir>
#include <QFileInfo>
#include <QTimer>
#include <QUrlQuery>
#include <QtConcurrent/QtConcurrent>
#include <algorithm>

namespace {
QString serverPortPath(const QString &port, const QString &rom)
{
    QUrl url;
    url.setScheme("tater-port");
    url.setHost(port);
    QUrlQuery query;
    query.addQueryItem("rom", rom);
    url.setQuery(query);
    return url.toString(QUrl::FullyEncoded);
}

QVariantMap systemItem(const QString &id, const QString &label, int count)
{
    return {{"id", id}, {"label", label}, {"gameCount", count}};
}
}

void RetroBackend::initServerGames()
{
    // A failed launch must not redirect the next local game into a server save directory.
    connect(this, &RetroBackend::errorOccurred, this, [this] {
        if (!m_process) { m_serverSession.clear(); m_sessionServer.reset(); }
    });
    connect(this, &RetroBackend::gameStarted, this, [this] {
        if (m_sessionServer) m_playTimer.start();
    });
    connect(this, &RetroBackend::gameFinished, this, [this] {
        if (!m_process) { m_serverSession.clear(); m_sessionServer.reset(); }
    });
    QTimer::singleShot(1000, this, [this] {
        if (m_serverCatalog.isEmpty() && !isRunning()) loadServerGames(false);
    });
}

QVariantMap RetroBackend::filterServerGames(QVariantMap catalog) const
{
    if (catalog.contains("error")) return catalog;
    QHash<QString, SystemDef> supported;
    QVariantMap labels;
    if (!retroarchPath().isEmpty()) {
        for (const auto &def : systemDefinitions()) {
            if (corePath(def).isEmpty()) continue;
            supported.insert(def.id, def);
            labels[def.id] = def.label;
        }
    }
    const auto engines = configuredPortsPath();
    QList<GamePortDefinition> ports;
    for (const auto &port : GamePortCatalog::load(m_appRoot)) {
        if (!GamePortCatalog::executableNames(port).isEmpty()
            && !GamePortCatalog::findEngine(port, m_appRoot, m_dataRoot, engines).isEmpty())
            ports.append(port);
    }
    const QMap<QString, QString> aliases{{"n64","N64"}, {"snes","SNES"}, {"genesis","Genesis"},
                                          {"gamecube","GameCube"}, {"xbox","Xbox"}};
    QVariantList rows;
    QSet<QString> foundPorts;
    const auto games = catalog.take("games").toList();
    for (const auto &entry : games) {
        auto game = entry.toMap();
        const auto id = game.value("id").toString();
        const auto system = game.value("system").toString();
        const auto name = game.value("files").toList().value(0).toMap().value("name").toString();
        if (!GameServer::validId(id) || !GameServer::safePath(name) || name.contains('/')) continue;
        auto path = "server:" + id;
        game["path"] = path;
        if (supported.contains(system)
            && supported.value(system).extensions.contains(QFileInfo(name).suffix(), Qt::CaseInsensitive))
            rows.append(game);
        if (ports.isEmpty()) continue;
        for (const auto &port : ports) {
            if (foundPorts.contains(port.id)
                || !GamePortCatalog::remotePathCanProvideRom(port, aliases.value(system, system) + "/" + name)
                || !GamePortCatalog::matchesRomFileName(port, name)) continue;
            auto row = game;
            row["system"] = "ports";
            row["folder"] = "";
            row["portId"] = port.id;
            row["activityId"] = id + ":" + port.id;
            row["libraryTitle"] = game.value("title");
            row["title"] = port.title;
            row["romPath"] = path;
            row["path"] = serverPortPath(port.id, path);
            rows.append(row);
            foundPorts.insert(port.id);
        }
    }
    labels["ports"] = "Ports";
    catalog["labels"] = labels;
    catalog["rows"] = rows;
    return catalog;
}

void RetroBackend::loadServerGames(bool show)
{
    GameServer server(m_dataRoot);
    if (!show && (setting("enabled") == "false" || setting("enabled") == "OFF")) return;
    if (!server.paired()) {
        if (show) emit errorOccurred("PAIR A SERVER IN SETTINGS > TATER TUBE SERVER");
        return;
    }
    if (m_serverLoading) { m_serverRequested |= show; return; }
    if (m_gameCacheWatcher) {
        if (show) emit errorOccurred("LIBRARY BUSY. RETRY IN A MOMENT");
        return;
    }
    m_serverRequested = show;
    m_serverLoading = true;
    auto *watcher = new QFutureWatcher<QVariantMap>(this);
    m_gameCacheWatcher = watcher;
    connect(watcher, &QFutureWatcher<QVariantMap>::finished, this, [this, watcher, server] {
        const bool requested = m_serverRequested;
        m_serverLoading = false;
        m_serverRequested = false;
        m_gameCacheWatcher = nullptr;
        auto result = watcher->result();
        watcher->deleteLater();
        GameServer current(m_dataRoot);
        if (!current.paired() || setting("enabled") == "false" || setting("enabled") == "OFF") return;
        if (!current.samePlayer(server)) { loadServerGames(requested); return; }
        m_serverIdentity = server.directory;
        m_serverCatalog = result;
        rebuildServerLists();
        if (!requested) return;
        if (result.contains("error")) { emit errorOccurred(result.value("error").toString()); return; }
        emit authStateChanged();
        emit systemsLoaded(m_serverSystems);
        emit serverMessage(result.value("offline").toBool() ? "OFFLINE • DOWNLOADED GAMES ONLY" : QString());
    });
    watcher->setFuture(QtConcurrent::run([this, server] { return filterServerGames(server.catalog()); }));
}

void RetroBackend::setCoreGamePicks(const QVariant &rankedPicks)
{
    if (m_coreGamePicks == rankedPicks) return;
    m_coreGamePicks = rankedPicks;
    if (!m_serverCatalog.isEmpty()) rebuildServerLists();
}

void RetroBackend::rebuildServerLists()
{
    const auto activity = m_serverCatalog.value("activity").toMap();
    const auto labels = m_serverCatalog.value("labels").toMap();
    QMap<QString, QVariantList> groups;
    QVariantList favorites, recent, available;
    QSet<QString> seen;
    QSet<QString> excluded;
    for (auto it = activity.cbegin(); it != activity.cend(); ++it) {
        const auto a = it.value().toMap();
        if (a.value("favorite").toBool() || a.value("hidden").toBool()
            || a.value("recent").toLongLong() > 0 || a.value("seconds").toLongLong() > 0)
            excluded.insert(it.key().section(':', 0, 0));
    }
    QHash<QString, QVariantMap> playable;
    const auto ranked = m_coreGamePicks.toList();
    QSet<QString> requestedIds;
    for (const auto &pick : ranked)
        requestedIds.insert(pick.toMap().value("id").toString());
    QHash<QString, int> interests;
    const auto rows = m_serverCatalog.value("rows").toList();
    for (const auto &entry : rows) {
        auto row = entry.toMap();
        const auto id = row.value("id").toString();
        const auto system = row.value("system").toString();
        const auto stats = activity.value(row.value("activityId", id).toString()).toMap();
        row["favorite"] = stats.value("favorite").toBool();
        row["seconds"] = stats.value("seconds").toLongLong();
        row["recent"] = stats.value("recent").toLongLong();
        row["systemName"] = labels.value(system);
        groups[system].append(row);
        if (row.value("favorite").toBool()) favorites.append(row);
        if (row.value("recent").toLongLong()) recent.append(row);
        if (m_coreGamePicks.isValid()) {
            if (requestedIds.contains(id) && !excluded.contains(id) && !playable.contains(id))
                playable.insert(id, row);
            continue;
        }
        if (row.value("favorite").toBool() || row.value("recent").toLongLong()) {
            const int weight = row.value("favorite").toBool() ? 3 : 1;
            interests[system] += weight;
            if (!row.value("genre").toString().isEmpty()) interests[row.value("genre").toString()] += weight;
        } else if (!excluded.contains(id) && !seen.contains(id)) available.append(row);
        seen.insert(id);
    }
    std::sort(recent.begin(), recent.end(), [](const auto &a, const auto &b) {
        return a.toMap().value("recent").toLongLong() > b.toMap().value("recent").toLongLong();
    });
    m_serverSystems.clear();
    m_serverGroups.clear();
    auto add = [&](const QString &id, const QString &label, const QVariantList &list) {
        if (list.isEmpty()) return;
        m_serverSystems.append(systemItem(id, label, list.size()));
        m_serverGroups[id] = list;
    };
    add("favorites", "Favorites", favorites);
    add("recent", "Recently Played", recent.mid(0, 30));
    for (auto it = groups.cbegin(); it != groups.cend(); ++it)
        add(it.key(), labels.value(it.key()).toString(), it.value());

    m_gamePicks.clear();
    const auto addPick = [this](const QVariantMap &row, const QString &reason) {
        m_gamePicks.append(QVariantMap{{"id", row.value("id")},
                            {"title", row.value("libraryTitle", row.value("title"))},
                            {"source", "game_center"}, {"media_type", row.value("systemName")}, {"reason", reason},
                            {"art", row.value("art")}, {"genre", row.value("genre")},
                            {"gameSystem", row.value("system")}, {"portId", row.value("portId")}});
    };
    if (m_coreGamePicks.isValid()) {
        // Keep Core's order and explanation. The device only checks whether
        // its installed cores or port engines can run each title.
        for (const auto &entry : ranked) {
            const auto pick = entry.toMap();
            const auto row = playable.take(pick.value("id").toString());
            if (!row.isEmpty()) addPick(row, pick.value("reason").toString());
            if (m_gamePicks.size() == 3) break;
        }
        emit gamePicksChanged();
        return;
    }
    // Backward compatibility for libraries without a Core batch.
    QMultiMap<quint64, QVariantMap> best;
    const auto day = QDate::currentDate().toJulianDay();
    for (const auto &v : available) {
        const auto row = v.toMap();
        const auto system = row.value("system").toString();
        const auto genre = row.value("genre").toString();
        const int score = interests.value(system) + interests.value(genre);
        const quint64 rank = (quint64(score) << 32) | (qHash(row.value("id").toString(), day) & 0xffffffffu);
        best.insert(rank, row);
        if (best.size() > 3) best.erase(best.begin());
    }
    for (auto it = best.cend(); it != best.cbegin();) {
        const auto &row = (--it).value();
        const auto label = row.value("systemName").toString();
        const QString reason = interests.contains(row.value("genre").toString())
            ? "More " + row.value("genre").toString() + " from your library"
            : interests.contains(row.value("system").toString()) ? "More for your " + label + " collection"
            : "Try something new on " + label;
        addPick(row, reason);
    }
    emit gamePicksChanged();
}

void RetroBackend::serverEvent(const QString &id, const QString &key, const QVariant &value)
{
    const GameServer server(m_dataRoot);
    if (server.directory != m_serverIdentity || !server.enqueue(id, key, value)) return;
    auto activities = m_serverCatalog.value("activity").toMap();
    auto item = activities.value(id).toMap();
    if (key == "seconds") {
        item["recent"] = QDateTime::currentMSecsSinceEpoch();
        item["seconds"] = item.value("seconds").toLongLong() + value.toLongLong();
    } else item[key] = value;
    activities[id] = item;
    m_serverCatalog["activity"] = activities;
    rebuildServerLists();
    (void)QtConcurrent::run([server] { server.activity(); });
}

void RetroBackend::favorite_game(const QString &id, bool favorite)
{
    serverEvent(id, "favorite", favorite);
}

void RetroBackend::dismiss_game(const QString &id)
{
    serverEvent(id, "hidden", true);
}

void RetroBackend::game_art(const QString &art)
{
    m_nextArt = art;
    if (m_artLoading || art.isEmpty()) return;
    const GameServer server(m_dataRoot);
    if (!server.paired()) return;
    m_artLoading = true;
    auto *watcher = new QFutureWatcher<QString>(this);
    connect(watcher, &QFutureWatcher<QString>::finished, this, [this, watcher, art] {
        m_artLoading = false;
        if (art == m_nextArt) emit artworkReady(art, watcher->result());
        else game_art(m_nextArt);
        watcher->deleteLater();
    });
    watcher->setFuture(QtConcurrent::run([server, art] { return server.artwork(art); }));
}

void RetroBackend::beginServerGame(const QString &system, const QString &path, const QString &port)
{
    auto server = std::make_shared<GameServer>(m_dataRoot);
    if (isRunning() || m_portPreparationWatcher || !server->paired()
        || server->directory != m_serverIdentity || !path.startsWith("server:")) {
        emit errorOccurred("REOPEN GAME CENTER AND TRY AGAIN");
        return;
    }
    QVariantMap game;
    const auto rows = m_serverGroups.value(system).toList();
    for (const auto &v : rows) {
        auto row = v.toMap();
        if (row.value("system").toString() == system && row.value("portId").toString() == port
            && "server:" + row.value("id").toString() == path) { game = row; break; }
    }
    if (game.isEmpty()) { emit errorOccurred("GAME NOT FOUND. REFRESH GAME LIST"); return; }
    game["offline"] = m_serverCatalog.value("offline");
    const auto *def = systemById(system);
    const auto name = game.value("files").toList().value(0).toMap().value("name").toString();
    const auto core = def ? corePath(*def, name) : QString();
    const auto bios = m_serverCatalog.value("bios").toMap();
    auto firmware = bios.value("shared").toList();
    if (port.isEmpty()) {
        // A console-specific firmware file overrides a shared file of the same name.
        auto specific = bios.value(system).toList();
        if (system == "pcecd" && specific.isEmpty()) specific = bios.value("pce").toList();
        QSet<QString> overrides;
        for (const auto &f : specific) overrides.insert(f.toMap().value("name").toString().toCaseFolded());
        firmware.removeIf([&](const QVariant &f) {
            return overrides.contains(f.toMap().value("name").toString().toCaseFolded());
        });
        firmware.append(specific);
        if (!checkFirmware(system, name, &firmware)) return;
    }
    else firmware.clear();
    auto cancelled = std::make_shared<std::atomic_bool>(false);
    m_portPreparationCancelled = cancelled;
    auto *watcher = new QFutureWatcher<QVariantMap>(this);
    m_portPreparationWatcher = watcher;
    auto progress = preparationProgress(cancelled);
    connect(watcher, &QFutureWatcher<QVariantMap>::finished, this, [this, watcher, cancelled, server, system, port] {
        m_portPreparationWatcher = nullptr;
        const auto result = watcher->result();
        watcher->deleteLater();
        emit runningChanged(false);
        if (cancelled->load()) return;
        if (result.contains("error")) { emit errorOccurred(result.value("error").toString()); return; }
        const GameServer current(m_dataRoot);
        if (!current.samePlayer(*server)) {
            emit errorOccurred("GAME SOURCE CHANGED"); return;
        }
        m_serverSession = result;
        m_sessionServer = server;
        m_playTimer.invalidate();
        const auto file = result.value("path").toString();
        if (port.isEmpty()) launchLocalGame(system, file);
        else {
            for (const auto &p : GamePortCatalog::load(m_appRoot)) {
                if (p.id != port) continue;
                const auto engine = GamePortCatalog::findEngine(p, m_appRoot, m_dataRoot, configuredPortsPath());
                if (!engine.isEmpty()) { preparePort(port, engine, file); return; }
            }
            emit errorOccurred("PORT ENGINE NOT INSTALLED");
        }
    });
    emit gamePreparing(game.value("title").toString());
    emit runningChanged(true);
    watcher->setFuture(QtConcurrent::run([=] {
        return server->prepare(game, firmware, core, port, [cancelled] { return cancelled->load(); }, progress);
    }));
}

void RetroBackend::finishServerGame()
{
    auto server = std::move(m_sessionServer);
    const auto session = m_serverSession;
    m_serverSession.clear();
    if (!server || !m_playTimer.isValid()) return;
    const auto seconds = qMin(qint64(31*86400), m_playTimer.elapsed() / 1000);
    m_playTimer.invalidate();
    const auto port = session.value("port").toString();
    const auto key = session.value("id").toString() + (port.isEmpty() ? QString() : ":" + port);
    serverEvent(key, "seconds", seconds);
    if (!server->cloud) return;
    emit serverMessage("SYNCING SAVES…");
    auto *watcher = new QFutureWatcher<QString>(this);
    connect(watcher, &QFutureWatcher<QString>::finished, this, [this,watcher] {
        emit serverMessage(watcher->result());
        watcher->deleteLater();
    });
    watcher->setFuture(QtConcurrent::run([server, session] {
        const auto message = server->sync(session, true);
        return message.isEmpty() ? session.value("warning").toString() : message;
    }));
}

void RetroBackend::controllerBackup(bool restore)
{
    const GameServer server(m_dataRoot);
    auto *watcher = new QFutureWatcher<QString>(this);
    connect(watcher, &QFutureWatcher<QString>::finished, this, [this, watcher] {
        if (watcher->result().startsWith("PROFILE RESTORED")) emit controllerProfileRestored();
        emit serverMessage(watcher->result());
        watcher->deleteLater();
    });
    watcher->setFuture(QtConcurrent::run([server, restore] { return server.profile(restore); }));
}

void RetroBackend::backup_game_controller() { controllerBackup(false); }
void RetroBackend::restore_game_controller() { controllerBackup(true); }
