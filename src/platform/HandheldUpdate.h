#pragma once
#include <QJsonObject>
#include <QRegularExpression>
#include <QUrl>
#include <QVersionNumber>

namespace HandheldUpdate {
inline constexpr const char *Target = "rg40xxh-muos2606-aarch64";
inline constexpr const char *Feed = "https://github.com/TaterTotterson/Tater-Tube-Retro/releases/download/rg40xxh-stable/rg40xxh-update-manifest.json";

inline bool validManifest(const QJsonObject &manifest, QString *error, const QJsonObject &identity = {})
{
    const auto fail = [error](const QString &message) { if (error) *error = message; return false; };
    if (!manifest.value("schema_version").isDouble() || manifest.value("schema_version").toDouble() != 1
        || manifest.value("target").toString() != identity.value("target").toString(QString::fromLatin1(Target)))
        return fail(QStringLiteral("THIS UPDATE IS NOT FOR THIS HANDHELD."));
    if (manifest.value("firmware").toString() != identity.value("firmware").toString(QStringLiteral("2606.0_ANDROMEDA"))
        || manifest.value("firmware_build").toString() != identity.value("firmware_build").toString(QStringLiteral("db2a3bd0")))
        return fail(QStringLiteral("THIS UPDATE REQUIRES A DIFFERENT FIRMWARE BASE."));
    if (!QRegularExpression(QStringLiteral("^\\d+\\.\\d+\\.\\d+$")).match(manifest.value("app_version").toString()).hasMatch())
        return fail(QStringLiteral("UPDATE VERSION IS INVALID."));
    const auto integer = [&](const char *key, qint64 maximum) {
        const auto value = manifest.value(QLatin1String(key));
        const double number = value.toDouble(-1);
        return value.isDouble() && number >= 1 && number <= maximum && number == qint64(number);
    };
    if (!integer("revision", 2147483647) || !integer("archive_bytes", 2LL * 1024 * 1024 * 1024)
        || !integer("unpacked_bytes", 4LL * 1024 * 1024 * 1024))
        return fail(QStringLiteral("UPDATE BUILD OR PACKAGE SIZE IS INVALID."));
    const QUrl archive(manifest.value("archive_url").toString());
    if (!archive.isValid() || archive.scheme() != QLatin1String("https") || archive.host().isEmpty()
        || !archive.userInfo().isEmpty() || archive.hasFragment())
        return fail(QStringLiteral("UPDATE DOWNLOAD MUST USE HTTPS."));
    if (!QRegularExpression(QStringLiteral("^[a-f0-9]{64}$")).match(manifest.value("archive_sha256").toString()).hasMatch())
        return fail(QStringLiteral("UPDATE PACKAGE CHECKSUM IS MISSING."));
    return true;
}

inline bool isNewer(const QJsonObject &release, const QString &currentVersion, int currentRevision)
{
    const int compared = QVersionNumber::compare(QVersionNumber::fromString(release.value("app_version").toString()),
                                                QVersionNumber::fromString(currentVersion));
    return compared > 0 || (compared == 0 && release.value("revision").toInt() > currentRevision);
}
}
