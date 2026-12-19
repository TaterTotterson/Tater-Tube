#include "RomCache.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QMap>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QStorageInfo>
#include <algorithm>

namespace {
constexpr qint64 GiB = 1024LL * 1024 * 1024;
QString indexPath(const QString &root) { return root + "/rom-cache-index.json"; }
bool readIndex(const QString &root, QJsonObject *index, QString *error)
{
    QFile file(indexPath(root));
    if (!file.exists()) return true;
    if (file.open(QIODevice::ReadOnly) && file.size() < 4 * 1024 * 1024) {
        const auto doc = QJsonDocument::fromJson(file.readAll());
        if (doc.isObject()) { *index = doc.object(); return true; }
    }
    if (error) *error = QStringLiteral("COULD NOT READ ROM CACHE INDEX");
    return false;
}
bool writeIndex(const QString &root, const QJsonObject &index, QString *error)
{
    QSaveFile file(indexPath(root));
    if (file.open(QIODevice::WriteOnly)
        && file.write(QJsonDocument(index).toJson(QJsonDocument::Compact)) >= 0
        && file.commit()) return true;
    if (error) *error = QStringLiteral("COULD NOT SAVE ROM CACHE INDEX");
    return false;
}
}

RomCache::RomCache(const QString &dataRoot, qint64 limit, qint64 reserve)
    : m_root(QDir(dataRoot).absolutePath()), m_limit(limit), m_reserve(reserve)
{
    QDir().mkpath(m_root);
}

qint64 RomCache::configuredLimit(const QString &value)
{
    bool ok = false;
    const int size = value.section(' ', 0, 0).toInt(&ok);
    return ok && size > 0 && size <= 256 ? size * GiB : 0;
}

qint64 RomCache::reserveBytes() const
{
    if (m_reserve >= 0) return m_reserve;
    const QStorageInfo storage(m_root);
    return std::min(2 * GiB, std::max(GiB / 2, storage.bytesTotal() / 20));
}

qint64 RomCache::limitBytes() const
{
    const QStorageInfo storage(m_root);
    const qint64 capacity = std::max(qint64(0), storage.bytesTotal() - reserveBytes());
    return std::min(capacity, m_limit > 0 ? m_limit : std::min(128 * GiB, storage.bytesTotal() / 2));
}

QString RomCache::safeRelative(const QString &path) const
{
    const QString absolute = QDir::cleanPath(QFileInfo(path).absoluteFilePath());
    if (!absolute.startsWith(m_root + '/')) return {};
    const QString relative = absolute.mid(m_root.size() + 1);
    // Restrict the index to disposable download areas and canonical port ROMs.
    static const QRegularExpression portRom(
        QStringLiteral("^ports/[a-zA-Z0-9_-]+/user/[^/]+\\.(?:z64|n64|v64|nes|sfc|smc|gba|gbc|gb|iso|gcm|rvz|bin|rom|wad|pak)$"),
        QRegularExpression::CaseInsensitiveOption);
    if (!relative.startsWith("rom-cache/files/")
        && !relative.startsWith("retronas-download-cache/")
        && !portRom.match(relative).hasMatch()) return {};
    QString current = m_root;
    for (const QString &part : relative.split('/')) {
        current += '/' + part;
        if (QFileInfo(current).isSymLink()) return {};
    }
    return relative;
}

QVariantMap RomCache::summary(QString *error) const
{
    QLockFile lock(indexPath(m_root) + ".lock");
    if (!lock.tryLock(2000)) {
        if (error) *error = QStringLiteral("ROM CACHE IS BUSY. TRY AGAIN AFTER THE DOWNLOAD FINISHES");
        return {};
    }
    QJsonObject index;
    if (!readIndex(m_root, &index, error)) return {};
    const auto files = index.value("files").toObject();
    qint64 bytes = 0;
    int count = 0;
    for (auto it = files.begin(); it != files.end(); ++it) {
        const QString path = QDir(m_root).filePath(it.key());
        if (safeRelative(path) == it.key() && QFileInfo(path).isFile()) {
            bytes += QFileInfo(path).size();
            ++count;
        }
    }
    const QStorageInfo disk(m_root);
    return {{"used", bytes}, {"count", count}, {"limit", limitBytes()},
            {"free", disk.bytesAvailable()}, {"total", disk.bytesTotal()},
            {"reserve", reserveBytes()}};
}

bool RomCache::clear(QString *error)
{
    QLockFile lock(indexPath(m_root) + ".lock");
    if (!lock.tryLock(2000)) {
        if (error) *error = QStringLiteral("ROM CACHE IS BUSY. TRY AGAIN AFTER THE DOWNLOAD FINISHES");
        return false;
    }
    QJsonObject index;
    if (!readIndex(m_root, &index, error)) return false;
    auto files = index.value("files").toObject();
    bool removed = true;
    for (auto it = files.begin(); it != files.end();) {
        const QString path = QDir(m_root).filePath(it.key());
        // Only the same registered disposable files used by automatic eviction.
        // Never walk directories or remove untracked game assets or saves.
        if (safeRelative(path) != it.key()) { it = files.erase(it); continue; }
        if (!QFileInfo::exists(path) || (QFileInfo(path).isFile() && QFile::remove(path)))
            it = files.erase(it);
        else { removed = false; ++it; }
    }
    index["files"] = files;
    if (!writeIndex(m_root, index, error)) return false;
    if (!removed && error) *error = QStringLiteral("SOME DOWNLOADS COULD NOT BE REMOVED. CHECK STORAGE AND TRY AGAIN");
    return removed;
}

bool RomCache::touch(const QString &path, QString *error, bool onlyIfUntracked)
{
    const QString relative = safeRelative(path);
    if (relative.isEmpty() || !QFileInfo(path).isFile()) {
        if (error) *error = QStringLiteral("INVALID MANAGED ROM CACHE PATH");
        return false;
    }
    QLockFile lock(indexPath(m_root) + ".lock");
    if (!lock.tryLock(2000)) {
        if (error) *error = QStringLiteral("ROM CACHE IS BUSY");
        return false;
    }
    QJsonObject index;
    if (!readIndex(m_root, &index, error)) return false;
    if (onlyIfUntracked && index.value("files").toObject().contains(relative)) return true;
    const double serial = index.value("serial").toDouble() + 1;
    index["serial"] = serial; // Monotonic ordering also works before the clock is set.
    QJsonObject files = index.value("files").toObject();
    files[relative] = serial;
    index["files"] = files;
    return writeIndex(m_root, index, error);
}

bool RomCache::makeRoom(qint64 incoming, const QStringList &protectedFiles, QString *error)
{
    QLockFile lock(indexPath(m_root) + ".lock");
    if (!lock.tryLock(2000)) {
        if (error) *error = QStringLiteral("ROM CACHE IS BUSY");
        return false;
    }
    QJsonObject index;
    if (!readIndex(m_root, &index, error)) return false;
    QJsonObject files = index.value("files").toObject();
    QList<QPair<QString, double>> oldest;
    qint64 used = 0;
    QSet<QString> pinned;
    for (const QString &path : protectedFiles) pinned.insert(QDir::cleanPath(QFileInfo(path).absoluteFilePath()));
    for (auto it = files.begin(); it != files.end();) {
        const QString path = QDir(m_root).filePath(it.key());
        if (safeRelative(path) != it.key() || !QFileInfo(path).isFile()) {
            it = files.erase(it);
            continue;
        }
        used += QFileInfo(path).size();
        if (!pinned.contains(path)) oldest.append({it.key(), it.value().toDouble()});
        ++it;
    }
    std::sort(oldest.begin(), oldest.end(), [](const auto &a, const auto &b) { return a.second < b.second; });
    const qint64 limit = limitBytes();
    // Fail before eviction when even the protected game cannot fit.
    qint64 protectedBytes = used;
    for (const auto &entry : oldest) protectedBytes -= QFileInfo(QDir(m_root).filePath(entry.first)).size();
    if (incoming < 0 || incoming > limit || protectedBytes > limit - incoming) {
        if (error) *error = QStringLiteral("THIS GAME EXCEEDS THE ROM CACHE LIMIT. INCREASE IT IN GAME CENTER SETTINGS");
        return false;
    }
    QStorageInfo storage(m_root);
    if (!storage.isValid() || !storage.isReady() || storage.isReadOnly()) {
        if (error) *error = QStringLiteral("ROM CACHE STORAGE IS NOT WRITABLE");
        return false;
    }
    qint64 free = storage.bytesAvailable();
    for (const auto &entry : oldest) {
        if (used + incoming <= limit && free >= incoming + reserveBytes()) break;
        const QString path = QDir(m_root).filePath(entry.first);
        const qint64 size = QFileInfo(path).size();
        if (QFile::remove(path)) {
            used -= size;
            files.remove(entry.first);
            storage.refresh();
            free = storage.bytesAvailable();
        }
    }
    index["files"] = files;
    if (!writeIndex(m_root, index, error)) return false;
    if (used + incoming > limit || free < incoming + reserveBytes()) {
        if (error) *error = QStringLiteral("NOT ENOUGH FREE SPACE FOR THIS GAME. FREE SOME STORAGE AND TRY AGAIN");
        return false;
    }
    return true;
}

bool RomCache::copy(const QString &source, const QString &destination,
                    const QStringList &protectedFiles, QString *error,
                    const Cancelled &cancelled, const Progress &progress)
{
    if (safeRelative(destination).isEmpty()) {
        if (error) *error = QStringLiteral("INVALID ROM CACHE DESTINATION");
        return false;
    }
    const qint64 size = QFileInfo(source).size();
    if (QFileInfo(destination).isFile() && QFileInfo(destination).size() == size) {
        if (progress) progress(size, size);
        return touch(destination, error) && makeRoom(0, protectedFiles + QStringList{destination}, error);
    }
    if (!makeRoom(size, protectedFiles + QStringList{destination}, error)) return false;
    QDir().mkpath(QFileInfo(destination).absolutePath());
    QFile input(source);
    QSaveFile output(destination);
    if (!input.open(QIODevice::ReadOnly) || !output.open(QIODevice::WriteOnly)) {
        if (error) *error = QStringLiteral("COULD NOT OPEN ROM DOWNLOAD");
        return false;
    }
    qint64 done = 0;
    qint64 checked = 0;
    if (progress) progress(0, size);
    while (!input.atEnd()) {
        if (cancelled && cancelled()) { output.cancelWriting(); return false; }
        const QByteArray block = input.read(1024 * 1024);
        if ((block.isEmpty() && input.error() != QFile::NoError)
            || output.write(block) != block.size()) {
            output.cancelWriting();
            if (error) *error = QStringLiteral("ROM DOWNLOAD FAILED. CHECK CONNECTION AND FREE SPACE");
            return false;
        }
        done += block.size();
        if (done - checked >= 16 * 1024 * 1024) {
            checked = done;
            if (QStorageInfo(m_root).bytesAvailable() < reserveBytes()) {
                output.cancelWriting();
                if (error) *error = QStringLiteral("DOWNLOAD STOPPED TO PROTECT FREE STORAGE");
                return false;
            }
        }
        if (progress) progress(done, size);
    }
    if ((cancelled && cancelled()) || done != size) { output.cancelWriting(); return false; }
    if (!output.commit()) {
        if (error) *error = QStringLiteral("COULD NOT SAVE ROM DOWNLOAD");
        return false;
    }
    if (!touch(destination, error)) { QFile::remove(destination); return false; }
    return true;
}

bool RomCache::discCompanions(const QString &path, QStringList *companions, QString *error)
{
    const QFileInfo info(path);
    const QString suffix = info.suffix().toLower();
    if (suffix != "cue" && suffix != "m3u" && suffix != "gdi") return true;
    QFile descriptor(path);
    if (info.size() > 1024 * 1024 || !descriptor.open(QIODevice::ReadOnly)) {
        if (error) *error = QStringLiteral("COULD NOT READ DISC PLAYLIST");
        return false;
    }
    static const QRegularExpression cue(QStringLiteral("^\\s*FILE\\s+(?:\"([^\"]+)\"|(\\S+))"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression gdi(QStringLiteral("^\\d+\\s+\\d+\\s+\\d+\\s+\\d+\\s+(?:\"([^\"]+)\"|(\\S+))\\s+\\d+$"));
    auto invalidGdi = [error] {
        if (error) *error = QStringLiteral("INVALID DREAMCAST TRACK LIST");
        return false;
    };
    int remaining = -1;
    for (QString line : QString::fromUtf8(descriptor.readAll()).split('\n')) {
        line = line.trimmed();
        if (line.isEmpty() || line.startsWith('#')) continue;
        if (suffix == "gdi" && remaining == -1) {
            remaining = line.toInt();
            if (remaining < 1 || remaining > 99) return invalidGdi();
            continue;
        }
        if (suffix != "m3u") {
            const auto match = (suffix == "cue" ? cue : gdi).match(line);
            if (!match.hasMatch() && suffix == "cue") continue;
            line = match.captured(1).isEmpty() ? match.captured(2) : match.captured(1);
            if (suffix == "gdi") {
                const auto ext = QFileInfo(line).suffix().toLower();
                if (remaining-- <= 0 || (ext != "raw" && ext != "bin")) return invalidGdi();
            }
        }
        line.replace('\\', '/');
        if (QDir::isAbsolutePath(line) || QRegularExpression(QStringLiteral("^[A-Za-z]:")).match(line).hasMatch()
            || (suffix == "gdi" && line.split('/').contains(".."))) {
            if (error) *error = QStringLiteral("DISC PLAYLISTS MUST USE RELATIVE FILENAMES");
            return false;
        }
        companions->append(QDir::cleanPath(info.dir().filePath(line)));
        if (companions->size() > 512) {
            if (error) *error = QStringLiteral("TOO MANY DISC TRACKS");
            return false;
        }
    }
    return suffix != "gdi" || remaining == 0 || invalidGdi();
}

namespace {
// Snes9x expects Game.msu (which may be empty) and Game-N.pcm next to
// Game.sfc. Use the ROM's capitalization even on a case-sensitive cache.
QMap<QString, QString> msuFiles(const QFileInfo &rom)
{
    const auto stem = rom.completeBaseName();
    const auto marker = stem + ".msu";
    QMap<QString, QString> files;
    const auto siblings = rom.dir().entryInfoList({"*.msu", "*.pcm"}, QDir::Files | QDir::NoSymLinks);
    for (const auto &sibling : siblings) {
        const auto name = sibling.fileName();
        QString target;
        if (name.compare(marker, Qt::CaseInsensitive) == 0) {
            target = marker;
        } else if (name.startsWith(stem + "-", Qt::CaseInsensitive)
                   && name.endsWith(".pcm", Qt::CaseInsensitive) && sibling.size() > 0) {
            const auto number = sibling.completeBaseName().mid(stem.size() + 1);
            static const QRegularExpression digits(QStringLiteral("^[0-9]+$"));
            bool valid = false;
            const auto track = number.toUShort(&valid);
            if (!valid || !digits.match(number).hasMatch()) continue;
            target = stem + "-" + QString::number(track) + ".pcm";
        } else continue;
        if (!files.contains(target) || name == target) files.insert(target, sibling.absoluteFilePath());
    }
    if (!files.contains(marker)) files.clear();
    return files;
}
}

bool RomCache::stageLibraryGame(const QString &sourceRoot, const QString &source,
                                QString *destination, QString *error,
                                const Cancelled &cancelled, const Progress &progress, const QString &sourceIdentity)
{
    const QString root = QFileInfo(sourceRoot).canonicalFilePath();
    QStringList sources{QDir::cleanPath(QFileInfo(source).absoluteFilePath())}, targets;
    QByteArray identity = (root + sourceIdentity).toUtf8();
    QHash<QString, QString> msuTargets;
    const QFileInfo main(sources.front());
    const auto ext = main.suffix().toLower();
    if ((ext == "sfc" || ext == "smc" || ext == "fig") && !root.isEmpty()
        && !main.isSymLink() && main.canonicalFilePath().startsWith(root + '/')) {
        const auto files = msuFiles(main);
        if (files.size() >= 512) {
            if (error) *error = QStringLiteral("TOO MANY MSU-1 FILES");
            return false;
        }
        // Isolate different track sets so removed tracks never reappear from cache.
        for (auto it = files.cbegin(); it != files.cend(); ++it) {
            identity += '\0' + it.key().toUtf8();
            sources.append(it.value());
            msuTargets.insert(it.value(), it.key());
        }
    }
    const QString key = QString::fromLatin1(QCryptographicHash::hash(identity, QCryptographicHash::Sha256).toHex().left(16));
    const QString cacheRoot = m_root + "/rom-cache/files/" + key;
    qint64 total = 0, remaining = 0;
    for (int i = 0; i < sources.size(); ++i) {
        if (cancelled && cancelled()) return false;
        const QFileInfo info(sources[i]);
        if (root.isEmpty() || !info.isFile() || !info.canonicalFilePath().startsWith(root + '/') || sources.size() > 512) {
            if (error) *error = QStringLiteral("ROM OR DISC COMPANION IS MISSING OR OUTSIDE THE LIBRARY");
            return false;
        }
        const QString target = msuTargets.contains(sources[i])
            ? QFileInfo(targets.first()).dir().filePath(msuTargets.value(sources[i]))
            : QDir(cacheRoot).filePath(QDir(root).relativeFilePath(info.canonicalFilePath()));
        targets.append(target);
        total += info.size();
        if (!QFileInfo(target).isFile() || QFileInfo(target).size() != info.size()) remaining += info.size();
        QStringList companions;
        if (!discCompanions(info.absoluteFilePath(), &companions, error)) return false;
        for (const auto &companion : companions) {
            if (!sources.contains(companion)) sources.append(companion);
        }
    }
    // Register old copies before calculating the budget; pin every disc in the set.
    for (const QString &target : targets)
        if (QFileInfo(target).isFile() && !touch(target, error)) return false;
    if (!makeRoom(remaining, targets, error)) return false;
    qint64 done = 0;
    for (int i = 0; i < sources.size(); ++i) {
        const qint64 offset = done;
        if (!copy(sources[i], targets[i], targets, error, cancelled,
                  [=](qint64 bytes, qint64) { if (progress) progress(offset + bytes, total); })) return false;
        done += QFileInfo(sources[i]).size();
        if (progress) progress(done, total);
    }
    *destination = targets.first();
    return true;
}
