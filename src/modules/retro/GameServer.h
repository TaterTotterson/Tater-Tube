#pragma once

#include "RomCache.h"
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QVariantMap>

// Value snapshot for one player connection. Workers keep the original
// endpoint if the player is re-paired while a request is running.
class GameServer {
public:
    explicit GameServer(const QString &root);
    QString base, directory, dataRoot;
    bool paired() const { return !base.isEmpty() && !token.isEmpty(); }
    bool samePlayer(const GameServer &other) const { return base == other.base && token == other.token; }
    bool cloud = true;
    qint64 limit = 0;
    QVariantMap catalog(bool refresh = true) const;
    QVariantMap prepare(const QVariantMap &game, const QVariantList &bios, const QString &core,
                        const QString &port, const RomCache::Cancelled &cancel,
                        const RomCache::Progress &progress) const;
    QString artwork(const QString &art) const;
    bool enqueue(const QString &id, const QString &key, const QVariant &value) const;
    QVariantMap activity(bool refresh = true) const;
    QString sync(const QVariantMap &session, bool upload) const;
    QString profile(bool restore) const;
    static bool validId(const QString &id);
    static bool safePath(const QString &path);
private:
    QByteArray token;
    struct Response {
        int status = 0;
        QByteArray bytes, revision, version;
        bool ok() const { return status == 200 || status == 204; }
    };
    Response request(const QString &route, qint64 maxBytes, const QByteArray &body = {},
                     const QByteArray &revision = {}, QIODevice *stream = nullptr,
                     const RomCache::Cancelled &cancel = {}, const RomCache::Progress &progress = {}) const;
};
