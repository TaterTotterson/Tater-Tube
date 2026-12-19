#pragma once

#include <QObject>
#include <QByteArray>
#include <QHash>
#include <QHostAddress>
#include <QJsonObject>
#include <QJsonValue>
#include <QVariantList>
#include <QVariantMap>

class AppCore;
class MpvController;
class MoonlightBackend;
class RetroBackend;
class QTcpServer;
class QTcpSocket;
class QTimer;

class ControlApiServer : public QObject {
    Q_OBJECT

public:
    explicit ControlApiServer(MpvController *player,
                              AppCore *appCore = nullptr,
                              RetroBackend *retroBackend = nullptr,
                              MoonlightBackend *moonlightBackend = nullptr,
                              QObject *parent = nullptr);

    bool startFromEnvironment();
    bool start(const QHostAddress &address, quint16 port);

private:
    struct HttpRequest {
        QByteArray method;
        QString path;
        QHash<QString, QString> query;
        QHash<QByteArray, QByteArray> headers;
        QByteArray body;
    };

    void onNewConnection();
    void onReadyRead(QTcpSocket *socket);
    bool tryParseRequest(const QByteArray &buffer, HttpRequest &request) const;
    void handleRequest(QTcpSocket *socket, const HttpRequest &request);

    bool isAuthorized(const HttpRequest &request) const;
    bool handleSetupStaticRequest(QTcpSocket *socket, const HttpRequest &request);
    bool handleSetupApiRequest(QTcpSocket *socket, const HttpRequest &request);
    QJsonObject discoveryData() const;
    QJsonObject playbackStatus() const;
    QJsonObject setupStatus() const;
    QJsonObject setupData() const;
    QJsonObject parseBodyObject(const HttpRequest &request, bool &ok) const;
    QVariant jsonValueToSaveValue(const QString &moduleId, const QString &key,
                                  const QJsonValue &value) const;
    bool isSecretSettingKey(const QString &key) const;
    QVariantMap redactedSettingsMap(const QVariantMap &settings) const;
    QString moduleIconAssetPath(const QString &moduleName) const;
    void handleSetupSaveRequest(QTcpSocket *socket, const HttpRequest &request);
    void handleSetupActionRequest(QTcpSocket *socket, const HttpRequest &request);
    void handleSetupMoonlightPairRequest(QTcpSocket *socket, const HttpRequest &request);
    void handleSetupMoonlightStatusRequest(QTcpSocket *socket);
    void handleSetupTubePairRequest(QTcpSocket *socket, const HttpRequest &request);
    QString commercialsRootPath() const;
    QJsonObject commercialsLibrary() const;
    int commercialsVideoCount() const;
    void notifyCommercialLibraryChanged();
    void handleSetupCommercialCategoryRequest(QTcpSocket *socket, const HttpRequest &request);
    void handleSetupCommercialUploadRequest(QTcpSocket *socket, const HttpRequest &request);
    void handleSetupCommercialFileRequest(QTcpSocket *socket, const HttpRequest &request);
    void handleSetupCommercialDeleteFileRequest(QTcpSocket *socket, const HttpRequest &request);
    void handleSetupCommercialDeleteCategoryRequest(QTcpSocket *socket, const HttpRequest &request);
    QJsonArray tubeCustomChannels() const;
    void saveTubeCustomChannels(const QJsonArray &channels);
    void handleSetupTubeCustomChannelsListRequest(QTcpSocket *socket);
    void handleSetupTubeCustomChannelSaveRequest(QTcpSocket *socket, const HttpRequest &request);
    void handleSetupTubeCustomChannelDeleteRequest(QTcpSocket *socket, const HttpRequest &request);
    void handleSetupTubeLocalCatalogRequest(QTcpSocket *socket);
    void handleSetupTubeLocalItemsRequest(QTcpSocket *socket, const HttpRequest &request);
    void handleSearchRequest(QTcpSocket *socket, const HttpRequest &request);
    void handleLaunchRequest(QTcpSocket *socket, const HttpRequest &request);
    QString normalizedKey(const QString &key) const;
    void pressKey(const QString &key, int repeat = 1);
    QStringList requestedTypes(const QJsonObject &body) const;
    bool wantsGames(const QStringList &types) const;
    QString percentDecode(const QString &value) const;
    void launchGame(QTcpSocket *socket, const QString &systemId, const QString &path);
    void writeBytes(QTcpSocket *socket, int statusCode, const QByteArray &payload,
                    const QByteArray &contentType) const;
    void writeJson(QTcpSocket *socket, int statusCode, const QJsonObject &body) const;
    void writeEmpty(QTcpSocket *socket, int statusCode) const;

    MpvController *m_player = nullptr;
    AppCore *m_appCore = nullptr;
    RetroBackend *m_retroBackend = nullptr;
    MoonlightBackend *m_moonlightBackend = nullptr;
    QTcpServer *m_server = nullptr;
    QHash<QTcpSocket *, QByteArray> m_buffers;
    QByteArray m_token;
    QString m_moonlightPairCode;
    QString m_moonlightPairMessage;
    bool m_moonlightPairing = false;
    bool m_moonlightPairOk = false;
};
