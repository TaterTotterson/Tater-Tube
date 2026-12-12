#include "platform/HandheldUpdate.h"
#include <QtTest>

class HandheldUpdateTest : public QObject {
    Q_OBJECT
    QJsonObject release() const {
        return {{"schema_version", 1}, {"target", HandheldUpdate::Target},
                {"firmware", "2606.0_ANDROMEDA"}, {"firmware_build", "db2a3bd0"},
                {"app_version", "1.9.7"}, {"revision", 18},
                {"archive_url", "https://example.org/app.muxapp"},
                {"archive_sha256", QString(64, 'a')}, {"archive_bytes", 1000}, {"unpacked_bytes", 2000}};
    }
private slots:
    void usesInstalledModelIdentityForCrossDeviceProtection() {
        auto vita = release(); vita["target"] = "rg-vita-pro-muos2606-aarch64";
        const QJsonObject identity{{"target", "rg-vita-pro-muos2606-aarch64"},
                                  {"firmware", "2606.0_ANDROMEDA"}, {"firmware_build", "db2a3bd0"}};
        QString error;
        QVERIFY(HandheldUpdate::validManifest(vita, &error, identity));
        QVERIFY(!HandheldUpdate::validManifest(release(), &error, identity));
        QVERIFY(!HandheldUpdate::validManifest(vita, &error));
    }
    void acceptsOnlyCompleteCompatibleHandheldPackages() {
        QString error;
        QVERIFY(HandheldUpdate::validManifest(release(), &error));
        for (const auto &change : QList<QPair<QString, QJsonValue>>{
                 {"target", "linux-arm64"}, {"firmware", "other"}, {"firmware_build", "other"},
                 {"archive_sha256", ""}, {"archive_url", "http://example.org/app"},
                 {"archive_url", "https://user:pass@example.org/app"}, {"revision", 1.5},
                 {"archive_bytes", -1}, {"unpacked_bytes", 0}, {"app_version", ""}}) {
            auto candidate = release(); candidate[change.first] = change.second;
            QVERIFY2(!HandheldUpdate::validManifest(candidate, &error), qPrintable(change.first));
        }
        QVERIFY(!HandheldUpdate::validManifest(QJsonObject{{"app_version", "9.0.0"},
            {"binary_archive", "https://example.org/pi.tar.gz"}}, &error));
    }
    void recognizesNewAppVersionsAndSameVersionHandheldBuilds() {
        QVERIFY(HandheldUpdate::isNewer(release(), "1.9.7", 17));
        QVERIFY(!HandheldUpdate::isNewer(release(), "1.9.7", 18));
        QVERIFY(!HandheldUpdate::isNewer(release(), "1.9.8", 1));
        auto next = release(); next["app_version"] = "1.9.8"; next["revision"] = 1;
        QVERIFY(HandheldUpdate::isNewer(next, "1.9.7", 18));
    }
};
QTEST_GUILESS_MAIN(HandheldUpdateTest)
#include "HandheldUpdateTest.moc"
