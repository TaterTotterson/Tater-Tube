#include "GameServer.h"
#include "GamePortCatalog.h"
#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QEventLoop>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLockFile>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStorageInfo>
#include <QTimer>
#include <QUuid>

namespace {
constexpr qint64 MiB = 1024 * 1024;

QByteArray read(const QString &path, qint64 limit = MiB)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly) || f.size() > limit) return {};
    return f.readAll();
}

bool write(const QString &path, const QByteArray &data)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile f(path);
    return f.open(QIODevice::WriteOnly) && f.write(data) == data.size() && f.commit();
}

QByteArray hash(const QByteArray &data)
{
    return QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex();
}

bool contained(const QString &root, const QString &name)
{
    if (!GameServer::safePath(name)) return false;
    QString path = root;
    for (const auto &piece : name.split('/')) {
        path += '/' + piece;
        if (QFileInfo(path).isSymLink()) return false;
    }
    return true;
}

QByteArray compact(const QJsonObject &o)
{
    return QJsonDocument(o).toJson(QJsonDocument::Compact);
}
}

bool GameServer::validId(const QString &id)
{
    static const QRegularExpression hex("^[a-f0-9]{64}$");
    return id.size() == 64 && hex.match(id).hasMatch();
}

bool GameServer::safePath(const QString &path)
{
    static const QRegularExpression invalid(R"([\\:"\x00-\x1f])");
    if (path.isEmpty() || path.size() > 1024 || invalid.match(path).hasMatch()) return false;
    for (const auto &p : path.split('/'))
        if (p.isEmpty() || p.startsWith('.')) return false;
    return true;
}

GameServer::GameServer(const QString &root) : dataRoot(root)
{
    const auto modules = QJsonDocument::fromJson(read(root + "/config.json", 8 * MiB))
                             .object()["modules"].toObject();
    const auto retro = modules["com.240mp.retro"].toObject();
    const auto tube = modules["com.240mp.usenet"].toObject();
    QString url = tube["tater_server_url"].toString().trimmed();
    if (!url.isEmpty() && !url.contains("://")) url.prepend("http://");
    while (url.endsWith('/')) url.chop(1);
    if (url.endsWith("/api", Qt::CaseInsensitive)) url.chop(4);
    const QUrl parsed(url);
    if (parsed.isValid() && !parsed.host().isEmpty() && parsed.userInfo().isEmpty()
        && !parsed.hasQuery() && !parsed.hasFragment()
        && (parsed.scheme() == "http" || parsed.scheme() == "https"))
        base = url + "/api/v1/player/games/";
    token = tube["tater_server_token"].toString().trimmed().toUtf8();
    limit = RomCache::configuredLimit(retro["rom_cache_limit"].toString());
    cloud = retro["game_sync"].toBool(true) && retro["game_sync"].toString("ON") != "OFF";
    directory = root + "/game-server/" + QString::fromLatin1(hash(base.toUtf8()));
}

GameServer::Response GameServer::request(const QString &route, qint64 maxBytes, const QByteArray &body,
                                          const QByteArray &revision, QIODevice *stream,
                                          const RomCache::Cancelled &cancel,
                                          const RomCache::Progress &progress) const
{
    Response result;
    if (!paired() || (cancel && cancel())) return result;
    QNetworkAccessManager manager;
    QNetworkRequest req{QUrl(base + route)};
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    req.setRawHeader("Authorization", "Bearer " + token);
    if (route == "catalog" || route.startsWith("files/"))
        req.setRawHeader("X-Tater-Retro", "1");
    // Conditional refresh avoids transferring the entire library for every visit.
    if (route == "catalog" && QFileInfo(directory + "/catalog.json").isFile()) {
        const auto tag = read(directory + "/catalog.etag", 100);
        if (tag.size() == 66 && validId(QString::fromLatin1(tag.mid(1, 64))))
            req.setRawHeader("If-None-Match", tag);
    }
    req.setTransferTimeout(stream ? 30000 : 8000);
    QNetworkReply *reply;
    if (!revision.isEmpty()) {
        req.setRawHeader("Content-Type", "application/octet-stream");
        req.setRawHeader("X-Game-Revision", revision);
        reply = manager.put(req, body);
    } else if (!body.isEmpty()) {
        req.setRawHeader("Content-Type", "application/json");
        reply = manager.post(req, body);
    } else reply = manager.get(req);
    reply->setReadBufferSize(MiB);
    QEventLoop loop;
    QTimer timer;
    timer.setInterval(100);
    QObject::connect(&timer, &QTimer::timeout, reply, [&] {
        if (cancel && cancel()) reply->abort();
    });
    if (cancel) timer.start();
    qint64 bytes = 0;
    bool failed = false;
    auto drain = [&] {
        while (reply->bytesAvailable() > 0) {
            const auto chunk = reply->read(256 * 1024);
            bytes += chunk.size();
            if (chunk.isEmpty() || bytes > maxBytes || (stream && stream->write(chunk) != chunk.size())) {
                failed = true;
                reply->abort();
                return;
            }
            if (!stream) result.bytes += chunk;
            if (progress) progress(bytes, maxBytes);
        }
    };
    QObject::connect(reply, &QNetworkReply::readyRead, &loop, drain);
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    if (!reply->isFinished()) loop.exec();
    if (!failed) drain();
    result.status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (failed || (result.ok() && reply->error() != QNetworkReply::NoError)) result.status = 0;
    result.revision = reply->rawHeader("X-Game-Revision");
    result.version = reply->rawHeader(route == "catalog" ? "ETag" : "X-Game-Version");
    return result;
}

bool GameServer::enqueue(const QString &id, const QString &key, const QVariant &value) const
{
    static const QRegularExpression activityId("^[a-f0-9]{64}(:[a-z0-9][a-z0-9._-]{0,63})?$");
    if (!activityId.match(id).hasMatch()) return false;
    const auto uuid = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const auto stamp = QString::number(QDateTime::currentMSecsSinceEpoch());
    return write(directory + "/events/" + stamp + "-" + uuid + ".json",
                 compact({{"id", uuid}, {"game", id}, {key, QJsonValue::fromVariant(value)}}));
}

QVariantMap GameServer::activity(bool refresh) const
{
    const auto file = directory + "/activity.json";
    QDir queue(directory + "/events");
    QDir().mkpath(queue.path());
    QLockFile lock(file + ".lock");
    if (!lock.tryLock(12000)) return {};
    QJsonArray pending;
    const auto files = queue.entryList({"*.json"}, QDir::Files, QDir::Name);
    for (const auto &name : files)
        pending.append(QJsonDocument::fromJson(read(queue.filePath(name))).object());
    // A long offline period can leave more than one server batch queued.
    if (refresh) {
        auto it = files.cbegin();
        do {
            QJsonArray batch;
            const int count = qMin(500, int(pending.size()));
            for (int i = 0; i < count; ++i) batch.append(pending.at(i));
            auto reply = request("activity", 16 * MiB, QJsonDocument(batch).toJson(QJsonDocument::Compact));
            auto data = QJsonDocument::fromJson(reply.bytes).object().value("data");
            if (!reply.ok() || !data.isObject() || !write(file, compact(data.toObject()))) break;
            for (int i = 0; i < count; ++i) {
                QFile::remove(queue.filePath(*it++));
                pending.removeFirst();
            }
            if (pending.isEmpty()) return data.toObject().toVariantMap();
        } while (!pending.isEmpty());
    }
    auto data = QJsonDocument::fromJson(read(file, 16 * MiB)).object();
    for (auto value : pending) {
        auto event = value.toObject();
        const QString id = event["game"].toString();
        auto item = data[id].toObject();
        for (auto key : {"favorite", "hidden"})
            if (event.contains(key)) item[key] = event[key];
        if (event.contains("seconds")) {
            item["seconds"] = item["seconds"].toInteger() + event["seconds"].toInteger();
            item["recent"] = QDateTime::currentMSecsSinceEpoch();
        }
        data[id] = item;
    }
    return data.toVariantMap();
}

QVariantMap GameServer::catalog(bool refresh) const
{
    if (!paired()) return {{"error", "PAIR A SERVER IN SETTINGS > TATER TUBE SERVER"}};
    const QString file = directory + "/catalog.json";
    Response reply;
    if (refresh) reply = request("catalog", 96 * MiB);
    if (reply.status == 401 || reply.status == 403)
        return {{"error", "PAIR AGAIN IN SETTINGS > TATER TUBE SERVER"}};
    auto data = QJsonDocument::fromJson(reply.bytes).object().value("data").toObject();
    if (reply.status == 404 || (reply.status == 200 && reply.bytes.trimmed().startsWith('<')))
        return {{"error", "UPDATE TATER TUBE SERVER TO USE GAME LIBRARY"}};
    const bool online = reply.status == 304 || (reply.ok() && data.value("games").isArray()
                                               && data.value("bios").isObject());
    if (reply.status == 304 || reply.status == 0 || reply.status >= 500) {
        data = QJsonDocument::fromJson(read(file, 96 * MiB)).object();
        if (reply.status == 304 && !data.value("games").isArray()) QFile::remove(directory + "/catalog.etag");
    } else if (online) {
        QFile::remove(directory + "/catalog.etag");
        if (write(file, compact(data))) write(directory + "/catalog.etag", reply.version);
    } else data = {};
    if (!data.value("games").isArray())
        return {{"error", "CHECK GAME LIBRARY ON TATER TUBE SERVER"}};
    auto map = data.toVariantMap();
    map["activity"] = activity(online);
    map["offline"] = !online;
    return map;
}

QString GameServer::artwork(const QString &art) const
{
    const auto id = art.left(64);
    if (art.size() < 66 || !validId(id) || art[64] != '-' || !safePath(art) || art.contains('/')) return {};
    auto path = directory + "/art/" + art;
    if (!contained(dataRoot, QDir(dataRoot).relativeFilePath(path))) return {};
    if (QFileInfo(path).isFile()) return QUrl::fromLocalFile(path).toString();
    if (QStorageInfo(dataRoot).bytesAvailable() < RomCache(dataRoot).reserveBytes() + 8 * MiB) return {};
    const auto reply = request("files/" + id, 8 * MiB);
    if (reply.status != 200 || reply.version != art.mid(65).toLatin1()
        || !write(path, reply.bytes)) return {};
    return QUrl::fromLocalFile(path).toString();
}

QVariantMap GameServer::prepare(const QVariantMap &game, const QVariantList &bios, const QString &core,
                                 const QString &port,
                                 const RomCache::Cancelled &cancel, const RomCache::Progress &progress) const
{
    auto fail = [](const QString &message) { return QVariantMap{{"error", message}}; };
    const auto id = game.value("id").toString();
    const auto files = game.value("files").toList();
    const bool msu = game.value("system").toString() == "snesmsu1" && port.isEmpty();
    if (!paired() || !validId(id) || files.isEmpty() || files.size() > (msu ? 512 : 257))
        return fail("INVALID SERVER GAME");
    QString marker;
    if (msu && files.size() > 1) {
        const QFileInfo cart(files.first().toMap().value("name").toString());
        const auto ext = cart.suffix().toLower();
        if (cart.filePath() != cart.fileName() || (ext != "sfc" && ext != "smc" && ext != "fig"))
            return fail("INVALID MSU-1 GAME");
        const auto stem = cart.completeBaseName();
        marker = stem + ".msu";
        if (files[1].toMap().value("name").toString() != marker)
            return fail("INVALID MSU-1 DATA FILE");
        const QRegularExpression track("^" + QRegularExpression::escape(stem) + "-([0-9]+)\\.pcm$");
        for (qsizetype i = 2; i < files.size(); ++i) {
            const auto match = track.match(files[i].toMap().value("name").toString());
            bool valid = false;
            match.captured(1).toUShort(&valid);
            if (!valid) return fail("INVALID MSU-1 TRACK");
        }
    }
    const auto fingerprint = [this](const QVariantList &list) {
        return QString::fromLatin1(hash(base.toUtf8() + QJsonDocument::fromVariant(list).toJson(QJsonDocument::Compact)));
    };
    const QString romRoot = dataRoot + "/rom-cache/files/server/" + fingerprint(files);
    const QString biosRoot = directory + "/bios/" + fingerprint(bios);
    const QString saveRoot = directory + "/games/" + id;
    RomCache cache(dataRoot, limit);
    QString error;
    QStringList pinned;
    struct Transfer { QString path, id, version; qint64 size; bool rom; };
    QList<Transfer> transfers;
    qint64 total = 0, romBytes = 0;
    for (bool rom : {true, false}) {
        const QString root = rom ? romRoot : biosRoot;
        const auto group = rom ? files : bios;
        QSet<QString> names;
        for (const auto &item : group) {
            auto file = item.toMap();
            const auto name = file.value("name").toString();
            const auto key = file.value("id").toString();
            bool validSize = false;
            const auto size = file.value("size").toLongLong(&validSize);
            const bool emptyMarker = rom && !marker.isEmpty() && name == marker;
            const auto path = root + '/' + name;
            if (names.contains(name.toCaseFolded()) || !validId(key) || !safePath(name)
                || !contained(dataRoot, QDir(dataRoot).relativeFilePath(path))
                || !validSize || size < 0 || (size == 0 && !emptyMarker)
                || size > (rom ? 256 * 1024 : 64) * MiB || (!rom && group.size() > 2048))
                return fail("INVALID GAME OR BIOS FILE");
            names.insert(name.toCaseFolded());
            if (rom) pinned.append(path);
            if (QFileInfo(path).isFile() && QFileInfo(path).size() == size) {
                if (rom && !cache.touch(path, &error)) return fail(error);
                continue;
            }
            total += size;
            if (rom) romBytes += size;
            transfers.append({path, key, file.value("version").toString(), size, rom});
        }
    }
    if (romBytes > 0 && !cache.makeRoom(romBytes, pinned, &error)) return fail(error);
    if (total > 0 && QStorageInfo(dataRoot).bytesAvailable() - cache.reserveBytes() < total)
        return fail("NOT ENOUGH FREE SPACE FOR GAME AND BIOS");
    qint64 done = 0;
    // Report one start per game, after excluding all cached files. The UI
    // can show a real total even while waiting for the first network packet.
    if (total > 0 && progress && !(cancel && cancel())) progress(0, total);
    for (const auto &t : transfers) {
        if (cancel && cancel()) return fail("CANCELLED");
        QDir().mkpath(QFileInfo(t.path).absolutePath());
        QSaveFile out(t.path);
        if (!out.open(QIODevice::WriteOnly)) return fail("CANNOT WRITE DOWNLOAD");
        auto result = request("files/" + t.id, t.size, {}, {}, &out, cancel,
                              [&](qint64 n, qint64) { if (progress) progress(done + n, total); });
        if (result.status != 200 || result.version != t.version.toLatin1() || out.size() != t.size
            || (cancel && cancel()) || !out.commit())
            return fail("DOWNLOAD FAILED. CHECK SERVER AND REFRESH GAME LIST");
        if (t.rom && !cache.touch(t.path, &error)) return fail(error);
        done += t.size;
    }

    // Separate state files by the actual emulator binary. Saves can roam
    // between cores, serialized memory cannot safely do so.
    QString state;
    if (!core.isEmpty()) {
        QFile f(core);
        QCryptographicHash h(QCryptographicHash::Sha256);
        if (f.open(QIODevice::ReadOnly) && h.addData(&f))
            state = "state-" + QString::fromLatin1(h.result().toHex());
    }
    // Local and RetroNAS launches already have a user directory per port.
    // Never collect their saves when a player enables server sync.
    GamePortDefinition storage;
    QString portRoot;
    if (!port.isEmpty()) {
        storage.storageId = "server-" + QString::fromLatin1(hash((base + id + "/" + port).toUtf8()));
        portRoot = GamePortCatalog::portUserRoot(dataRoot, storage);
    }
    const QString saves = saveRoot + "/saves";
    const QString states = saveRoot + "/" + (state.isEmpty() ? QStringLiteral("states") : state);
    if (!contained(dataRoot, QDir(dataRoot).relativeFilePath(saves))
        || !contained(dataRoot, QDir(dataRoot).relativeFilePath(states))
        || (!port.isEmpty() && !contained(dataRoot, QDir(dataRoot).relativeFilePath(portRoot)))
        || !QDir().mkpath(saves) || !QDir().mkpath(states)) return fail("CANNOT CREATE SAVE DIRECTORY");
    QVariantMap session{{"path", pinned.first()}, {"id", id}, {"saves", saves}, {"states", states},
                        {"stateKey", state}, {"port", port}, {"portRoot", portRoot},
                        {"portStorageId", storage.storageId},
                        {"biosRoot", bios.isEmpty() ? QString() : biosRoot}};
    if (cloud && !(cancel && cancel()) && !game.value("offline").toBool())
        session["warning"] = sync(session, false);
    return session;
}

namespace {
// An opaque save bundle contains only game progress. Never restore emulator
// configuration, binaries or arbitrary paths supplied by another player.
bool permitted(const QString &slot, const QString &name)
{
    if (!GameServer::safePath(name)) return false;
    if (slot == "profile") return name == "controller-profiles.json" || name == "controller-map.json";
    static const QRegularExpression state(R"(\.state(?:[0-9]+|\.auto)?$)", QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression saves(R"(\.(srm|sav|rtc|mcr|mcd|eep|sra|fla|mpk|dsv|brm|nv|ram|hi|nvram)$)",
                                           QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression native(R"((^|/)(?:save[^/]*\.(?:dat|bin|json|s[0-9]+)|[a-z0-9_-]+\.sav)$)",
                                            QRegularExpression::CaseInsensitiveOption);
    if (slot.startsWith("state-")) return state.match(name).hasMatch();
    return saves.match(name).hasMatch() || (slot.startsWith("port-") && native.match(name).hasMatch());
}

bool pack(const QString &root, const QString &slot, QByteArray *result)
{
    QJsonObject entries;
    QDirIterator it(root, QDir::Files | QDir::NoSymLinks, QDirIterator::Subdirectories);
    qint64 bytes = 0;
    while (it.hasNext()) {
        const auto path = it.next();
        const auto name = QDir(root).relativeFilePath(path);
        if (!permitted(slot, name) || (slot == "profile" && name.contains('/'))) continue;
        const auto size = it.fileInfo().size();
        if (!size) continue;
        bytes += size;
        if (bytes > 45 * MiB || entries.size() >= 256) return false;
        const auto file = read(path, size);
        if (file.size() != size) return false;
        entries[name] = QString::fromLatin1(file.toBase64());
    }
    if (!entries.isEmpty()) *result = compact(entries);
    return true;
}

bool unpack(const QString &root, const QString &slot, const QByteArray &bytes)
{
    auto files = QJsonDocument::fromJson(bytes).object();
    if (files.isEmpty() || files.size() > 256) return false;
    QMap<QString, QByteArray> decoded;
    for (auto it = files.begin(); it != files.end(); ++it) {
        const auto name = it.key();
        if (!permitted(slot, name) || !contained(root, name) || !it.value().isString()) return false;
        auto data = QByteArray::fromBase64(it.value().toString().toLatin1(), QByteArray::AbortOnBase64DecodingErrors);
        if (data.isEmpty()) return false;
        if (slot == "profile") {
            auto config = QJsonDocument::fromJson(data).object();
            if (name == "controller-map.json" && !config.value("bindings").isObject()) return false;
            if (name == "controller-profiles.json" && !config.value("profiles").isObject()) return false;
        }
        decoded.insert(name, data);
    }
    for (auto it = decoded.begin(); it != decoded.end(); ++it)
        if (!write(root + "/" + it.key(), it.value())) return false;
    return true;
}
}

QString GameServer::sync(const QVariantMap &session, bool upload) const
{
    if (!cloud) return {};
    const auto id = session.value("id").toString();
    if (!validId(id)) return "INVALID SAVE";
    const auto dir = directory + "/games/" + id;
    QLockFile lock(dir + "/sync.lock");
    if (!lock.tryLock(15000)) return "SAVE SYNC BUSY";
    QMap<QString, QString> slotsByPath;
    const auto port = session.value("port").toString();
    if (!port.isEmpty()) slotsByPath["port-" + port] = session.value("portRoot").toString();
    else {
        slotsByPath["sram"] = session.value("saves").toString();
        const QString state = session.value("stateKey").toString();
        if (!state.isEmpty()) slotsByPath[state] = session.value("states").toString();
    }
    QString warning;
    for (auto it = slotsByPath.begin(); it != slotsByPath.end(); ++it) {
        const QString slot = it.key();
        const QString marker = dir + "/" + slot + ".revision";
        const auto endpoint = "sync/" + id + "/" + slot;
        const auto baseRev = read(marker);
        QByteArray local;
        if (!pack(it.value(), slot, &local)) return "SAVE TOO LARGE OR UNREADABLE";
        const auto current = local.isEmpty() ? QByteArray("new") : hash(local);
        if (upload && (local.isEmpty() || baseRev == current)) continue;
        const auto remote = request(endpoint, 64 * MiB);
        if (!remote.ok() || remote.revision != (remote.status == 204 ? QByteArray("new") : hash(remote.bytes)))
            return "SAVES LOCAL • SYNC PENDING";
        if (current == remote.revision) {
            if (!write(marker, current)) return "SAVE SYNC ERROR";
            continue;
        }
        if (!local.isEmpty() && current != baseRev) {
            if (remote.revision != "new" && baseRev != remote.revision) {
                write(marker + ".conflict", remote.bytes);
                warning = "SAVE CONFLICT • KEPT BOTH COPIES";
                continue;
            }
            auto response = request(endpoint, 1024, local, remote.revision);
            if (!response.ok() || response.revision != current || !write(marker, current))
                return "SAVES LOCAL • SYNC PENDING";
        } else if (!upload && remote.status == 200) {
            if ((!local.isEmpty() && !write(marker + ".bak", local))
                || !unpack(it.value(), slot, remote.bytes) || !write(marker, remote.revision))
                return "SAVE RESTORE FAILED • CHECK STORAGE";
        }
    }
    return warning;
}

QString GameServer::profile(bool restore) const
{
    if (!paired()) return "PAIR A SERVER IN GAME CENTER SETTINGS";
    QDir().mkpath(directory);
    QLockFile lock(directory + "/controllers.lock");
    if (!lock.tryLock(0)) return "CONTROLLER BACKUP BUSY";
    const QString endpoint = "sync/controller/profile";
    const auto remote = request(endpoint, MiB);
    if (!remote.ok() || remote.revision.isEmpty()) return "CONTROLLER SERVER UNAVAILABLE";
    QJsonObject files;
    for (auto name : {"controller-map.json", "controller-profiles.json"}) {
        const auto data = read(dataRoot + "/" + name);
        if (!data.isEmpty() && QJsonDocument::fromJson(data).isObject())
            files[name] = QString::fromLatin1(data.toBase64());
    }
    if (restore) {
        if (remote.status == 204) return "NO BACKUP FOR THIS PLAYER";
        if (hash(remote.bytes) != remote.revision || (!files.isEmpty() && !write(directory + "/controllers.bak", compact(files)))
            || !unpack(dataRoot, "profile", remote.bytes)) return "CONTROLLER RESTORE FAILED";
        return "PROFILE RESTORED • RESTART APP";
    }
    if (files.isEmpty()) return "MAP A CONTROLLER FIRST";
    const auto data = compact(files);
    if (data.size() > MiB || !request(endpoint, 1024, data, remote.revision).ok())
        return "CONTROLLER BACKUP FAILED";
    return "CONTROLLER PROFILE BACKED UP";
}
