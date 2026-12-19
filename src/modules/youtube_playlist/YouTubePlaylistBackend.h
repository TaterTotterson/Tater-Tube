#pragma once

#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QVariantList>
#include <functional>

class YouTubePlaylistBackend : public QObject {
    Q_OBJECT
public:
    explicit YouTubePlaylistBackend(const QString &appRoot, const QString &dataRoot, QObject *parent = nullptr);
    Q_INVOKABLE QString get_auth_state() const;
    Q_INVOKABLE void load_library();
    Q_INVOKABLE void load_playlist(const QString &id);
    Q_INVOKABLE void refresh_playlist(const QString &id);
    Q_INVOKABLE void cancel_playlist_load();
    Q_INVOKABLE void resolve_video_stream(const QString &requestId, const QString &item, const QString &quality);
    Q_INVOKABLE void cancel_video_stream_resolve();
    Q_INVOKABLE QVariantList get_commercial_categories() const;
    Q_INVOKABLE QVariantList get_commercial_videos_for_setting(const QString &key) const;
    Q_INVOKABLE void load_public_access_commercial_category_options();

signals:
    void libraryLoaded(const QVariantList &rows);
    void playlistLoaded(const QString &title, const QVariantList &items);
    void errorOccurred(const QString &message);
    void authStateChanged();
    void dynamicOptionsReady(const QString &key, const QVariant &options);
    void videoStreamResolved(const QString &requestId, const QVariantMap &result);

public slots:
    void onSettingChanged(const QString &moduleId, const QString &key, const QVariant &value);

private:
    struct Player { QString base; QByteArray token; };
    using Callback = std::function<void(const QJsonObject &, const QString &, const Player &)>;
    QJsonObject modules() const;
    Player player() const;
    void get(const QString &path, const Callback &done);
    void fetchPlaylist(const QString &id, bool refresh);

    QString m_dataRoot;
    QNetworkAccessManager m_network;
    QNetworkReply *m_pending = nullptr;
    QHash<QString, QString> m_titles;
};
