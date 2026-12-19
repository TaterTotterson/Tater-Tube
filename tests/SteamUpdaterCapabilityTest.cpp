#include "AppCore.h"

#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QUrl>
#include <QTemporaryDir>
#include <QtTest>

class SteamUpdaterCapabilityTest : public QObject {
    Q_OBJECT

private slots:
    void exposesBundledUpdater();
    void sanitizesDynamicLoaderEnvironment();
};

class EnvironmentGuard {
public:
    explicit EnvironmentGuard(const char *name)
        : m_name(name), m_wasSet(qEnvironmentVariableIsSet(name)), m_value(qgetenv(name))
    {
    }

    ~EnvironmentGuard()
    {
        if (m_wasSet)
            qputenv(m_name.constData(), m_value);
        else
            qunsetenv(m_name.constData());
    }

private:
    QByteArray m_name;
    bool m_wasSet;
    QByteArray m_value;
};

void SteamUpdaterCapabilityTest::exposesBundledUpdater()
{
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());

    const QString appRoot = temporary.filePath(QStringLiteral("app"));
    const QString dataRoot = temporary.filePath(QStringLiteral("data"));
    const QString scriptsRoot = QDir(appRoot).filePath(QStringLiteral("scripts"));
    QVERIFY(QDir().mkpath(scriptsRoot));
    QVERIFY(QDir().mkpath(dataRoot));

    const QString installerPath = QDir(scriptsRoot).filePath(
        QStringLiteral("install-steam-deck.sh"));
    QFile installer(installerPath);
    QVERIFY(installer.open(QIODevice::WriteOnly | QIODevice::Text));
    const QByteArray script("#!/usr/bin/env bash\nexit 0\n");
    QCOMPARE(installer.write(script), script.size());
    installer.close();
    QVERIFY(QFile::setPermissions(
        installerPath,
        QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));

    AppCore appCore(appRoot, dataRoot);
    QVERIFY(appCore.isSteamBuild());
    QCOMPARE(appCore.getUpdateInfo().value("manifestUrl").toString(),
             QStringLiteral("https://github.com/TaterTotterson/Tater-Tube-Retro/releases/latest/download/steam-update-manifest.json"));
    QVERIFY(appCore.getUpdateInfo().value(QStringLiteral("canInstall")).toBool());
}

void SteamUpdaterCapabilityTest::sanitizesDynamicLoaderEnvironment()
{
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());

    const QString appRoot = temporary.filePath(QStringLiteral("app"));
    const QString dataRoot = temporary.filePath(QStringLiteral("data"));
    const QString scriptsRoot = QDir(appRoot).filePath(QStringLiteral("scripts"));
    QVERIFY(QDir().mkpath(scriptsRoot));
    QVERIFY(QDir().mkpath(dataRoot));

    const QString installerPath = QDir(scriptsRoot).filePath(
        QStringLiteral("install-steam-deck.sh"));
    QFile installer(installerPath);
    QVERIFY(installer.open(QIODevice::WriteOnly | QIODevice::Text));
    const QByteArray script(
        "#!/usr/bin/env bash\n"
        "set -eu\n"
        "if [ -n \"${LD_LIBRARY_PATH+x}\" ] || [ -n \"${LD_PRELOAD+x}\" ]; then\n"
        "  printf dirty > \"${TATER_TUBE_UPDATE_ENV_PROBE}\"\n"
        "  exit 42\n"
        "fi\n"
        "test \"$TATER_TUBE_RELEASE_ASSET_BASE\" = https://github.com/TaterTotterson/Tater-Tube-Retro/releases/download/v999.0.0\n"
        "test \"$TATER_TUBE_EXPECTED_SHA256\" = aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\n"
        "printf clean > \"${TATER_TUBE_UPDATE_ENV_PROBE}\"\n");
    QCOMPARE(installer.write(script), script.size());
    installer.close();
    QVERIFY(QFile::setPermissions(
        installerPath,
        QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));

    EnvironmentGuard manifestGuard("MP240_UPDATE_MANIFEST_URL");
    const auto file = temporary.filePath("manifest.json");
    qputenv("MP240_UPDATE_MANIFEST_URL", QUrl::fromLocalFile(file).toEncoded());
    EnvironmentGuard homeGuard("HOME");
    EnvironmentGuard libraryPathGuard("LD_LIBRARY_PATH");
    EnvironmentGuard preloadGuard("LD_PRELOAD");
    EnvironmentGuard probeGuard("TATER_TUBE_UPDATE_ENV_PROBE");
    const QString probePath = temporary.filePath(QStringLiteral("environment-probe.txt"));
    qputenv("HOME", QFile::encodeName(temporary.path()));
    qputenv("LD_LIBRARY_PATH", QByteArrayLiteral("/broken/portable/lib"));
    qputenv("LD_PRELOAD", QByteArrayLiteral("/broken/steam-overlay.so"));
    qputenv("TATER_TUBE_UPDATE_ENV_PROBE", QFile::encodeName(probePath));

    AppCore appCore(appRoot, dataRoot);
    QSignalSpy checked(&appCore, &AppCore::updateCheckFinished);
    QSignalSpy finishedSpy(&appCore, &AppCore::updateInstallFinished);
    const QString version = "999.0.0";
    QJsonObject manifest{{"app_version", version}, {"version", "v" + version},
                         {"target", "linux-arm64"}, {"binary_sha256", QString(64, 'a')},
                         {"binary_archive", "https://github.com/TaterTotterson/Tater-Tube-Retro/releases/download/v999.0.0/Tater-Tube-Steam-v999.0.0-linux-x86_64.tar.zst"}};
    auto check = [&] {
        QFile out(file);
        QVERIFY(out.open(QIODevice::WriteOnly));
        out.write(QJsonDocument(manifest).toJson());
        out.close();
        checked.clear();
        appCore.checkForUpdates();
        QTRY_COMPARE(checked.count(), 1);
    };
    check();
    QCOMPARE(checked.first()[0].toMap()["status"].toString(), QString("error"));
    appCore.installUpdate();
    QCOMPARE(finishedSpy.takeFirst()[0].toMap()["status"].toString(), QString("error"));
    manifest["target"] = "linux-x86_64";
    check();
    QCOMPARE(checked.first()[0].toMap()["status"].toString(), QString("available"));
    appCore.installUpdate();
    QTRY_VERIFY_WITH_TIMEOUT(finishedSpy.count() >= 2, 5000);

    const QVariantMap result = finishedSpy.constLast().at(0).toMap();
    QCOMPARE(result.value(QStringLiteral("status")).toString(), QStringLiteral("installed"));
    QCOMPARE(result.value(QStringLiteral("restarting")).toBool(), false);

    QFile probe(probePath);
    QVERIFY(probe.open(QIODevice::ReadOnly));
    QCOMPARE(probe.readAll(), QByteArrayLiteral("clean"));
}

QTEST_GUILESS_MAIN(SteamUpdaterCapabilityTest)

#include "SteamUpdaterCapabilityTest.moc"
