#pragma once
#include <QObject>
#include <QVariantMap>
#include <QTimer>
#include <QNetworkAccessManager>
#include <functional>

// Lightweight local status polling. Service probes run only on request.
class SystemToolsBackend : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantMap wifi READ wifi NOTIFY wifiChanged)
    Q_PROPERTY(QVariantList checks READ checks NOTIFY checksChanged)
    Q_PROPERTY(bool checking READ checking NOTIFY checksChanged)
    Q_PROPERTY(QVariantMap storage READ storage NOTIFY storageChanged)
    Q_PROPERTY(bool storageBusy READ storageBusy NOTIFY storageChanged)
public:
    explicit SystemToolsBackend(const QString &dataRoot, QObject *parent = nullptr);
    QVariantMap wifi() const { return m_wifi; }
    QVariantList checks() const { return m_checks; }
    bool checking() const { return m_pending > 0; }
    QVariantMap storage() const { return m_storage; }
    bool storageBusy() const { return m_storageBusy; }
    void setGameBusyCheck(std::function<bool()> check) { m_gameBusy = std::move(check); }
    Q_INVOKABLE void refreshWifi();
    Q_INVOKABLE void runDiagnostics(const QVariantMap &settings);
    Q_INVOKABLE void cancelDiagnostics();
    Q_INVOKABLE void refreshStorage(const QString &limit);
    Q_INVOKABLE void clearDownloads(const QString &limit);
    static QVariantMap summarizeWifi(const QVariantList &interfaces);
signals:
    void wifiChanged();
    void checksChanged();
    void storageChanged();
    void storageFinished(bool ok, const QString &message);
private:
    int addCheck(const QString &title, const QString &status, const QString &detail);
    void finishCheck(int row, int generation, bool ok, const QString &detail);
    void httpCheck(const QString &title, const QUrl &url, const QString &success,
                   const QString &failure, int expectedCode = 0);
    void tcpCheck(const QString &title, const QString &host, quint16 port);
    void storageAction(const QString &limit, bool clear);
    QString m_dataRoot;
    QVariantMap m_wifi;
    QVariantList m_checks;
    QVariantMap m_storage;
    bool m_storageBusy = false;
    int m_generation = 0;
    int m_pending = 0;
    QTimer m_wifiTimer;
    QNetworkAccessManager m_network;
    QList<QObject *> m_probes;
    std::function<bool()> m_gameBusy;
};
