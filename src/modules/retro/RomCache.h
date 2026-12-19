#pragma once

#include <QStringList>
#include <QVariantMap>
#include <functional>

// Only explicitly registered ROM copies are disposable. Saves, engine assets,
// local libraries and the network source are never registered here.
class RomCache {
public:
    using Progress = std::function<void(qint64, qint64)>;
    using Cancelled = std::function<bool()>;
    explicit RomCache(const QString &dataRoot, qint64 limitBytes = 0,
                      qint64 reserveBytes = -1);
    bool makeRoom(qint64 incomingBytes, const QStringList &protectedFiles,
                  QString *error);
    bool touch(const QString &path, QString *error = nullptr, bool onlyIfUntracked = false);
    bool copy(const QString &source, const QString &destination,
              const QStringList &protectedFiles, QString *error,
              const Cancelled &cancelled = {}, const Progress &progress = {});
    static bool discCompanions(const QString &path, QStringList *companions, QString *error = nullptr);
    bool stageLibraryGame(const QString &sourceRoot, const QString &source,
                          QString *destination, QString *error,
                          const Cancelled &cancelled = {}, const Progress &progress = {},
                          const QString &sourceIdentity = QString());
    bool canStore(const QString &path) const { return !safeRelative(path).isEmpty(); }
    qint64 limitBytes() const;
    qint64 reserveBytes() const;
    static qint64 configuredLimit(const QString &value);
    QVariantMap summary(QString *error = nullptr) const;
    bool clear(QString *error = nullptr);

private:
    QString safeRelative(const QString &path) const;
    QString m_root;
    qint64 m_limit;
    qint64 m_reserve;
};
