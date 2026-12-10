// Helpers for the motion scenery tests: a FakeHttp handler that serves a file with Range
// requests, as Wikimedia's upload servers do, and a listing of every file under the folders a
// process may write to, to prove that streaming left nothing behind.
#pragma once

#include "fakehttp.h"

#include <QDirIterator>
#include <QHash>
#include <QRegularExpression>
#include <QStandardPaths>

#include <functional>
#include <optional>

namespace fake {

// Answers GET `path` with `body`: whole (200) or the asked range (206).
inline std::function<std::optional<Response>(const SeenRequest &)> rangedFile(
    const QByteArray &path, const QByteArray &body)
{
    return [path, body](const SeenRequest &request) -> std::optional<Response> {
        if (request.path() != path)
            return std::nullopt;
        static const QRegularExpression range(QStringLiteral("^bytes=(\\d+)-(\\d*)$"));
        const QRegularExpressionMatch match
            = range.match(QString::fromLatin1(request.headers.value("range")));
        if (!match.hasMatch())
            return Response { 200, body, { { "Accept-Ranges", "bytes" } } };
        const qint64 from = match.captured(1).toLongLong();
        const qint64 to = match.captured(2).isEmpty()
            ? body.size() - 1
            : std::min<qint64>(match.captured(2).toLongLong(), body.size() - 1);
        if (from > to)
            return Response { 416, { } };
        return Response { 206, body.mid(from, to - from + 1),
            { { "Accept-Ranges", "bytes" },
                { "Content-Range",
                    "bytes " + QByteArray::number(from) + '-' + QByteArray::number(to) + '/'
                        + QByteArray::number(body.size()) } } };
    };
}

// Points HOME, the XDG folders and TMPDIR into `root`, so that nothing else writes there while a
// test watches them.
inline void usePrivateFolders(const QString &root)
{
    const QList<QPair<const char *, QString>> folders { { "HOME", QStringLiteral("/home") },
        { "XDG_CACHE_HOME", QStringLiteral("/cache") },
        { "XDG_DATA_HOME", QStringLiteral("/data") },
        { "XDG_CONFIG_HOME", QStringLiteral("/config") },
        { "XDG_STATE_HOME", QStringLiteral("/state") },
        { "XDG_RUNTIME_DIR", QStringLiteral("/run") }, { "TMPDIR", QStringLiteral("/tmp") } };
    for (const auto &[name, folder] : folders) {
        QDir().mkpath(root + folder);
        QFile::setPermissions(root + folder,
            QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
        qputenv(name, (root + folder).toLocal8Bit());
    }
}

// Every file (path and size) under the folders where a process keeps things: its cache, data,
// configuration, state, runtime and temporary folders.
inline QHash<QString, qint64> persistentFiles()
{
    QStringList roots { QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation),
        QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation),
        QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation),
        QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation),
        QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation),
        QStandardPaths::writableLocation(QStandardPaths::TempLocation) };
    QHash<QString, qint64> files;
    for (const QString &root : roots) {
        QDirIterator it(
            root, QDir::Files | QDir::Hidden | QDir::System, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            it.next();
            files.insert(it.filePath(), it.fileInfo().size());
        }
    }
    return files;
}

// The files added or grown since `before`.
inline QStringList newFiles(const QHash<QString, qint64> &before)
{
    QStringList added;
    const QHash<QString, qint64> now = persistentFiles();
    for (auto it = now.cbegin(); it != now.cend(); ++it) {
        if (!before.contains(it.key()) || before.value(it.key()) < it.value())
            added.append(it.key());
    }
    return added;
}

} // namespace fake
