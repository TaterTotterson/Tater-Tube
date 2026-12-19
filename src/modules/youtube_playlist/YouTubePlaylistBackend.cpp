#include "YouTubePlaylistBackend.h"
#include "media/CommercialLibrary.h"
#include "platform/RuntimePlatform.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QTimer>

namespace {
constexpr auto moduleId = "com.240mp.youtube_playlist";
constexpr auto pairHint = "PAIR IN SETTINGS > TATER TUBE SERVER";
constexpr auto offline = "CANNOT REACH TATER TUBE SERVER. CHECK WI-FI AND SERVER.";
constexpr auto updateHint = "UPDATE TATER TUBE SERVER FOR PUBLIC ACCESS";
constexpr qint64 maxReply = 2 * 1024 * 1024;
}

YouTubePlaylistBackend::YouTubePlaylistBackend(const QString &, const QString &dataRoot, QObject *parent)
    : QObject(parent), m_dataRoot(dataRoot) {}

QJsonObject YouTubePlaylistBackend::modules() const
{
    QFile f(m_dataRoot + "/config.json");
    if (!f.open(QIODevice::ReadOnly)) return {};
    return QJsonDocument::fromJson(f.readAll()).object()["modules"].toObject();
}

YouTubePlaylistBackend::Player YouTubePlaylistBackend::player() const
{
    const auto cfg = modules()["com.240mp.usenet"].toObject();
    auto base = cfg["tater_server_url"].toString().trimmed();
    const auto token = cfg["tater_server_token"].toString().trimmed().toUtf8();
    if (base.isEmpty() || token.isEmpty()) return {};
    if (!base.contains("://")) base.prepend("http://");
    while (base.endsWith('/')) base.chop(1);
    if (base.endsWith("/api", Qt::CaseInsensitive)) base.chop(4);
    const QUrl url(base);
    if (!url.isValid() || url.host().isEmpty() || !url.userInfo().isEmpty() || url.hasQuery()
        || url.hasFragment() || (url.scheme() != "http" && url.scheme() != "https")) return {};
    return {base + "/api/v1/player/public-access", token};
}

QString YouTubePlaylistBackend::get_auth_state() const
{
    return player().token.isEmpty() ? "none" : "authed";
}

void YouTubePlaylistBackend::cancel_playlist_load()
{
    if (!m_pending) return;
    auto *reply = m_pending;
    m_pending = nullptr;
    reply->disconnect(this);
    reply->abort();
    reply->deleteLater();
}

void YouTubePlaylistBackend::cancel_video_stream_resolve()
{
    cancel_playlist_load();
}

void YouTubePlaylistBackend::get(const QString &path, const Callback &done)
{
    cancel_playlist_load();
    const auto paired = player();
    if (paired.token.isEmpty()) { done({}, pairHint, {}); return; }
    QNetworkRequest request(QUrl(paired.base + path));
    request.setRawHeader("Authorization", "Bearer " + paired.token);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    auto *reply = m_pending = m_network.get(request);
    QTimer::singleShot(path.isEmpty() ? 8000 : 46000, reply, [reply] {
        if (reply->isRunning()) reply->abort();
    });
    connect(reply, &QNetworkReply::readyRead, this, [reply] {
        if (reply->bytesAvailable() > maxReply) reply->abort();
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, paired, done] {
        reply->deleteLater();
        if (reply != m_pending) return;
        m_pending = nullptr;
        const auto current = player();
        if (current.token != paired.token || current.base != paired.base) {
            done({}, "SERVER CHANGED. REOPEN PUBLIC ACCESS", {});
            return;
        }
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const auto envelope = reply->isOpen() ? QJsonDocument::fromJson(reply->read(maxReply)).object() : QJsonObject{};
        QString error;
        if (status == 401 || status == 403) error = "PAIR AGAIN IN SETTINGS > TATER TUBE SERVER";
        else if (status == 0) error = offline;
        else if (status != 200 || !envelope["success"].toBool()) {
            error = envelope["error"].toObject()["message"].toString().left(150).toUpper();
            if (error.isEmpty()) error = status == 404 || status == 200 ? updateHint : offline;
        }
        done(envelope["data"].toObject(), error, current);
    });
}

void YouTubePlaylistBackend::load_library()
{
    m_titles.clear();
    get("", [this](const QJsonObject &data, const QString &error, const Player &) {
        if (!error.isEmpty()) { emit errorOccurred(error); return; }
        if (!data["playlists"].isArray()) { emit errorOccurred(updateHint); return; }
        QVariantList rows;
        static const QRegularExpression valid("^[a-zA-Z0-9_-]{10,128}$");
        for (const auto &value : data["playlists"].toArray()) {
            const auto obj = value.toObject();
            const auto id = obj["id"].toString();
            if (!valid.match(id).hasMatch() || m_titles.contains(id)) continue;
            const auto title = obj["title"].toString(id);
            m_titles.insert(id, title);
            rows.append(QVariantMap{{"id", id}, {"input", id}, {"title", title}});
        }
        emit libraryLoaded(rows);
    });
}

void YouTubePlaylistBackend::load_playlist(const QString &id) { fetchPlaylist(id, false); }
void YouTubePlaylistBackend::refresh_playlist(const QString &id) { fetchPlaylist(id, true); }

void YouTubePlaylistBackend::fetchPlaylist(const QString &id, bool refresh)
{
    if (!m_titles.contains(id)) { emit errorOccurred("REFRESH PUBLIC ACCESS"); return; }
    get("/" + id + "/items" + (refresh ? "?refresh=1" : ""),
        [this,id](const QJsonObject &data, const QString &error, const Player &) {
        if (!error.isEmpty()) { emit errorOccurred(error); return; }
        QVariantList items;
        static const QRegularExpression valid("^[a-zA-Z0-9_-]{11}$");
        for (const auto &value : data["items"].toArray()) {
            auto item = value.toObject().toVariantMap();
            const auto video = item.value("id").toString();
            if (!valid.match(video).hasMatch()) continue;
            // Keep a server-relative key until the viewer chooses the video.
            item["url"] = id + "/" + video;
            item["index"] = items.size();
            item.remove("local");
            items.append(item);
        }
        if (items.isEmpty()) { emit errorOccurred("NO VIDEOS AVAILABLE"); return; }
        emit playlistLoaded(m_titles.value(id), items);
    });
}

void YouTubePlaylistBackend::resolve_video_stream(const QString &requestId, const QString &item,
                                                  const QString &quality)
{
    static const QRegularExpression valid("^[a-zA-Z0-9_-]{10,128}/[a-zA-Z0-9_-]{11}$");
    if (!valid.match(item).hasMatch() || !m_titles.contains(item.section('/', 0, 0))) {
        emit videoStreamResolved(requestId, {{"ok",false},{"message","REFRESH PUBLIC ACCESS"}});
        return;
    }
    const bool best = quality.compare("best", Qt::CaseInsensitive) == 0;
    const QString height = best && !RuntimePlatform::handheldBuild() ? "best" :
                           (best || quality == "480p") ? "480" : "360";
    const auto path = "/" + item + "/";
    const auto query = "?quality=" + height;
    get(path + "resolve" + query, [this,requestId,path,query](const QJsonObject &data,
                                                const QString &error, const Player &paired) {
        if (!error.isEmpty() || !data["ready"].toBool()) {
            emit videoStreamResolved(requestId, {{"ok",false},{"message",error.isEmpty() ? "VIDEO UNAVAILABLE" : error}});
            return;
        }
        emit videoStreamResolved(requestId, {{"ok",true},{"url",paired.base + path + "stream" + query},
            {"headers","Authorization: Bearer " + QString::fromUtf8(paired.token)}});
    });
}

QVariantList YouTubePlaylistBackend::get_commercial_categories() const
{
    return CommercialLibrary(m_dataRoot).categoryOptions();
}

QVariantList YouTubePlaylistBackend::get_commercial_videos_for_setting(const QString &key) const
{
    return CommercialLibrary(m_dataRoot).videosForSetting(modules()[moduleId].toObject().toVariantMap(), key);
}

void YouTubePlaylistBackend::load_public_access_commercial_category_options()
{
    emit dynamicOptionsReady("public_access_commercial_categories", get_commercial_categories());
}

void YouTubePlaylistBackend::onSettingChanged(const QString &module, const QString &key, const QVariant &)
{
    if (module == "com.240mp.usenet" && (key == "tater_server_token" || key == "tater_server_url")) {
        cancel_playlist_load();
        m_titles.clear();
        emit authStateChanged();
    }
    if (module == moduleId && key == "commercial_library_updated_ms")
        load_public_access_commercial_category_options();
}
