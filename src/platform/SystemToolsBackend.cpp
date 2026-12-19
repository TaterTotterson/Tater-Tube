#include "SystemToolsBackend.h"
#include "modules/retro/RomCache.h"
#include <QNetworkInterface>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTcpSocket>
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QFutureWatcher>
#include <QtConcurrent>

SystemToolsBackend::SystemToolsBackend(const QString &dataRoot, QObject *parent)
    : QObject(parent), m_dataRoot(dataRoot) {
    refreshWifi();
    m_wifiTimer.setInterval(5000);
    connect(&m_wifiTimer, &QTimer::timeout, this, &SystemToolsBackend::refreshWifi);
    m_wifiTimer.start();
}

QVariantMap SystemToolsBackend::summarizeWifi(const QVariantList &interfaces) {
    QVariantMap best{{"available", false}, {"connected", false}, {"connecting", false},
                     {"strength", -1}, {"address", ""}, {"interface", ""}};
    int bestScore = -1;
    for (const auto &entry : interfaces) {
        const auto item = entry.toMap();
        if (!item.value("wireless").toBool()) continue;
        const bool up = item.value("up").toBool();
        const bool link = up && item.value("running").toBool();
        const bool connected = link && !item.value("address").toString().isEmpty();
        const int score = connected ? 3 : link ? 2 : up ? 1 : 0;
        if (score <= bestScore) continue;
        bestScore = score;
        best = {{"available", true}, {"connected", connected},
                {"connecting", link && !connected}, {"strength", item.value("strength", -1)},
                {"address", item.value("address", "")}, {"interface", item.value("name")}};
    }
    return best;
}

void SystemToolsBackend::refreshWifi() {
    QVariantList interfaces;
    QFile wireless(QStringLiteral("/proc/net/wireless"));
    const QString levels = wireless.open(QIODevice::ReadOnly)
        ? QString::fromLatin1(wireless.read(65536)) : QString();
    for (const auto &net : QNetworkInterface::allInterfaces()) {
        const auto flags = net.flags();
        if (flags.testFlag(QNetworkInterface::IsLoopBack)) continue;
        const QString name = net.name();
        bool wifi = net.type() == QNetworkInterface::Ieee80211;
#ifdef Q_OS_LINUX
        wifi = wifi || QFileInfo::exists("/sys/class/net/" + name + "/wireless");
#endif
        QString address;
        for (const auto &entry : net.addressEntries()) {
            const auto ip = entry.ip();
            if (ip.isNull() || ip.isLoopback() || ip.isLinkLocal()) continue;
            if (ip.protocol() == QAbstractSocket::IPv4Protocol || address.isEmpty()) address = ip.toString();
        }
        int strength = -1;
        for (const auto &line : levels.split('\n')) {
            if (line.section(':', 0, 0).trimmed() != name) continue;
            const auto parts = line.section(':', 1).simplified().split(' ');
            bool ok = false;
            const double quality = parts.value(1).toDouble(&ok);
            if (ok) strength = qBound(0, qRound(quality * 100 / 70), 100);
        }
        interfaces.append(QVariantMap{{"name", name}, {"wireless", wifi},
            {"up", flags.testFlag(QNetworkInterface::IsUp)},
            {"running", flags.testFlag(QNetworkInterface::IsRunning)},
            {"address", address}, {"strength", strength}});
    }
    auto state = summarizeWifi(interfaces);
#ifdef TATER_TUBE_HANDHELD
    // All supported handheld profiles include Wi-Fi. Keep a disconnected icon
    // while firmware has unloaded the radio or has not created its interface.
    state["available"] = true;
#endif
    if (state != m_wifi) { m_wifi = state; emit wifiChanged(); }
}

int SystemToolsBackend::addCheck(const QString &title, const QString &status, const QString &detail) {
    m_checks.append(QVariantMap{{"title", title}, {"status", status}, {"detail", detail}});
    return m_checks.size() - 1;
}

void SystemToolsBackend::finishCheck(int row, int generation, bool ok, const QString &detail) {
    if (generation != m_generation || row < 0 || row >= m_checks.size()) return;
    auto item = m_checks[row].toMap();
    if (item.value("status") != "CHECKING") return;
    item["status"] = ok ? "OK" : "FAILED";
    item["detail"] = detail;
    m_checks[row] = item;
    --m_pending;
    emit checksChanged();
}

void SystemToolsBackend::cancelDiagnostics() {
    ++m_generation;
    m_pending = 0;
    for (auto *probe : std::as_const(m_probes)) {
        probe->disconnect(this);
        if (auto *reply = qobject_cast<QNetworkReply *>(probe)) reply->abort();
        if (auto *socket = qobject_cast<QTcpSocket *>(probe)) socket->abort();
        probe->deleteLater();
    }
    m_probes.clear();
    emit checksChanged();
}

void SystemToolsBackend::httpCheck(const QString &title, const QUrl &url,
        const QString &success, const QString &failure, int expectedCode) {
    const int row = addCheck(title, "CHECKING", "Checking connection...");
    const int generation = m_generation;
    ++m_pending;
    QNetworkRequest request(url);
    request.setTransferTimeout(7000);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    auto *reply = m_network.get(request);
    m_probes.append(reply);
    // A total deadline also bounds DNS, slow replies and redirect chains.
    QTimer::singleShot(8000, reply, [reply] { if (!reply->isFinished()) reply->abort(); });
    connect(reply, &QNetworkReply::readyRead, reply, [reply] {
        auto bytes = reply->property("probeBody").toByteArray();
        bytes += reply->readAll();
        if (bytes.size() > 65536) { reply->abort(); return; }
        reply->setProperty("probeBody", bytes);
    });
    connect(reply, &QNetworkReply::finished, this, [=] {
        const int code = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        bool ok = reply->error() == QNetworkReply::NoError
            && (expectedCode ? code == expectedCode : code >= 200 && code < 300);
        if (ok && url.path() == "/discover.json") {
            const auto device = QJsonDocument::fromJson(reply->property("probeBody").toByteArray()).object();
            ok = device.contains("DeviceID") && device.contains("BaseURL");
        }
        if (ok && url.path() == "/serverinfo")
            ok = reply->property("probeBody").toByteArray().contains("<root");
        finishCheck(row, generation, ok, ok ? success : failure);
        m_probes.removeAll(reply);
        reply->deleteLater();
    });
}

void SystemToolsBackend::tcpCheck(const QString &title, const QString &host, quint16 port) {
    const int row = addCheck(title, "CHECKING", "Checking server...");
    const int generation = m_generation;
    ++m_pending;
    auto *socket = new QTcpSocket(this);
    m_probes.append(socket);
    const auto finish = [=](bool ok) {
        finishCheck(row, generation, ok, ok
            ? "Server reachable. Sign-in and media access are checked when opening this feature."
            : "Server did not respond. Check its address, power and network, then retry.");
        socket->disconnect(this);
        socket->abort();
        m_probes.removeAll(socket);
        socket->deleteLater();
    };
    connect(socket, &QTcpSocket::connected, this, [finish] { finish(true); });
    connect(socket, &QTcpSocket::errorOccurred, this, [finish](QAbstractSocket::SocketError) { finish(false); });
    QTimer::singleShot(7000, socket, [finish] { finish(false); });
    socket->connectToHost(host, port);
}

void SystemToolsBackend::runDiagnostics(const QVariantMap &settings) {
    cancelDiagnostics();
    m_checks.clear();
    refreshWifi();
    if (m_wifi.value("available").toBool()) {
        const bool connected = m_wifi.value("connected").toBool();
        addCheck("Wi-Fi", connected ? "OK" : "DISCONNECTED", connected
            ? "Connected at " + m_wifi.value("address").toString()
            : "Connect in Wi-Fi settings. Ethernet can still provide a connection.");
    }
    httpCheck("Internet", QUrl("https://www.gstatic.com/generate_204"),
        "Internet check passed.", "Internet check failed. Check Wi-Fi, router, date/time or a sign-in portal.", 204);
    const auto modules = settings.value("modules").toMap();
    // Config files use module IDs at the top level in older installations.
    const auto module = [&](const QString &id) {
        return modules.contains(id) ? modules.value(id).toMap() : settings.value(id).toMap();
    };
    const QString tube = module("com.240mp.usenet").value("tater_server_url").toString().trimmed();
    if (tube.isEmpty()) addCheck("Tater Tube Server", "NOT SET UP", "Pair in Settings > Tater Tube Server.");
    else {
        const QUrl url(tube.contains("://") ? tube : "http://" + tube);
        if (url.host().isEmpty() || (url.scheme() != "http" && url.scheme() != "https"))
            addCheck("Tater Tube Server", "FAILED", "Check the address in Settings > Tater Tube Server.");
        else tcpCheck("Tater Tube Server", url.host(), url.port(url.scheme() == "https" ? 443 : 80));
    }
    const auto serverUrl = [](const QString &value, int port, const QString &path) {
        QUrl url(value.contains("://") ? value : "http://" + value);
        if (url.port() < 0 && port) url.setPort(port);
        url.setPath(path); url.setQuery(QString()); url.setFragment(QString());
        url.setUserInfo(QString());
        return url;
    };
    const QString hd = module("com.240mp.ota").value("hdhomerun_host").toString().trimmed();
    if (hd.isEmpty()) addCheck("HDHomeRun", "NOT SET UP", "Choose a tuner in Over The Air to save its address.");
    else httpCheck("HDHomeRun", serverUrl(hd, 0, "/discover.json"), "Tuner responded. Channel availability is checked in Over The Air.",
        "Tuner did not respond. Check its address, power and local network, then retry.");
    const QString pc = module("com.240mp.moonlight").value("sunshine_host").toString().trimmed();
    if (pc.isEmpty()) addCheck("PC Link", "NOT SET UP", "Add your Sunshine PC address in PC Link settings.");
    else httpCheck("PC Link", serverUrl(pc, 47989, "/serverinfo"), "Sunshine responded. Pairing and streaming are checked in PC Link.",
        "Sunshine did not respond. Check the PC address, Sunshine and firewall, then retry.");
    emit checksChanged();
}

void SystemToolsBackend::refreshStorage(const QString &limit) { storageAction(limit, false); }
void SystemToolsBackend::clearDownloads(const QString &limit) { storageAction(limit, true); }

void SystemToolsBackend::storageAction(const QString &limit, bool clear) {
    if (m_storageBusy) return;
    if (clear && m_gameBusy && m_gameBusy()) {
        emit storageFinished(false, "Exit the game or finish its download before clearing downloaded games.");
        return;
    }
    m_storageBusy = true;
    emit storageChanged();
    auto *watcher = new QFutureWatcher<QVariantMap>(this);
    connect(watcher, &QFutureWatcher<QVariantMap>::finished, this, [=] {
        const auto result = watcher->result();
        m_storageBusy = false;
        m_storage = result.value("storage").toMap();
        emit storageChanged();
        emit storageFinished(result.value("ok").toBool(), result.value("message").toString());
        watcher->deleteLater();
    });
    const QString root = m_dataRoot;
    watcher->setFuture(QtConcurrent::run([=] {
        RomCache cache(root, RomCache::configuredLimit(limit));
        QString error;
        bool ok = !clear || cache.clear(&error);
        const auto info = cache.summary(&error);
        ok = ok && !info.isEmpty();
        return QVariantMap{{"ok", ok}, {"storage", info}, {"message", error.isEmpty()
            ? (clear ? "Downloaded games cleared. Saves, engines and your original ROMs are unchanged." : QString()) : error}};
    }));
}
