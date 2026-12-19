#pragma once

#include <QFile>
#include <QDateTime>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMutex>
#include <QVariantMap>
#ifdef Q_OS_UNIX
#include <sys/stat.h>
#endif

// Retain a parsed local JSON object until its file metadata changes. The mutex also
// permits a background library scan to warm the completed catalog.
class JsonFileCache {
public:
    QVariantMap read(const QString &path) const {
        QMutexLocker lock(&m_mutex);
        const auto key = signature(path);
        if (!key.valid) {
            m_path.clear();
            m_value.clear();
            return {};
        }
        if (path == m_path && key == m_key)
            return m_value;
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly))
            return {};
        const auto document = QJsonDocument::fromJson(file.readAll());
        m_value = document.isObject() ? document.object().toVariantMap() : QVariantMap{};
        m_path = path;
        m_key = key;
        return m_value;
    }

    void clear() const {
        QMutexLocker lock(&m_mutex);
        m_path.clear();
        m_value.clear();
    }

private:
    struct Signature {
        bool valid = false;
        qint64 bytes = 0, modifiedSeconds = 0, modifiedNanos = 0;
        quint64 device = 0, inode = 0;
        bool operator==(const Signature &other) const {
            return valid == other.valid && bytes == other.bytes
                && modifiedSeconds == other.modifiedSeconds && modifiedNanos == other.modifiedNanos
                && device == other.device && inode == other.inode;
        }
    };
    static Signature signature(const QString &path) {
#ifdef Q_OS_UNIX
        struct stat info{};
        if (::stat(QFile::encodeName(path).constData(), &info) != 0 || !S_ISREG(info.st_mode))
            return {};
#ifdef Q_OS_MACOS
        const auto modified = info.st_mtimespec;
#else
        const auto modified = info.st_mtim;
#endif
        return {true, info.st_size, modified.tv_sec, modified.tv_nsec, static_cast<quint64>(info.st_dev), static_cast<quint64>(info.st_ino)};
#else
        const QFileInfo info(path);
        return {info.isFile(), info.size(), info.lastModified().toMSecsSinceEpoch(), 0, 0, 0};
#endif
    }
    mutable QMutex m_mutex;
    mutable Signature m_key;
    mutable QString m_path;
    mutable QVariantMap m_value;
};
