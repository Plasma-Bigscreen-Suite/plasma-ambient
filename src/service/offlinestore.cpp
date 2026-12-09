#include "offlinestore.h"

#include "commands.h"
#include "endpoints.h"
#include "scenic.h"
#include "streamrelay.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QLoggingCategory>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSaveFile>
#include <QStorageInfo>

Q_LOGGING_CATEGORY(lcOffline, "ambient.offline")

namespace ambient {

using namespace Qt::StringLiterals;

namespace {

constexpr int kTickMs = 50;
// A download that gets nothing for this long has failed.
constexpr qint64 kOfflineStallMs = 60000;
const auto kIndex = u"index.json"_s;

} // namespace

OfflineStore::OfflineStore(const QString &directory, const Clock &clock, const QStringList &origins,
    double bitsPerSecond, QObject *parent)
    : QObject(parent), m_directory(directory), m_clock(clock), m_origins(origins),
      m_bytesPerTick(qint64(bitsPerSecond / 8 * kTickMs / 1000)),
      m_available([this] { return QStorageInfo(m_directory).bytesAvailable(); })
{
    m_network.setRedirectPolicy(QNetworkRequest::UserVerifiedRedirectPolicy);
    m_timer.setInterval(kTickMs);
    connect(&m_timer, &QTimer::timeout, this, &OfflineStore::tick);
}

OfflineStore::~OfflineStore()
{
    cancel();
}

QString OfflineStore::filePath(const QString &scene) const
{
    return m_directory + u'/' + m_index.entry(scene).file;
}

QString OfflineStore::downloading() const
{
    return m_scene;
}

bool OfflineStore::prepare() const
{
    return QDir().mkpath(m_directory)
        && QFile::setPermissions(
            m_directory, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
}

void OfflineStore::load()
{
    QFile file(m_directory + u'/' + kIndex);
    const OfflineIndex stored = file.open(QIODevice::ReadOnly)
        ? OfflineIndex::fromJson(QJsonDocument::fromJson(file.readAll()).object())
        : OfflineIndex();
    m_index = { };
    QStringList kept { kIndex };
    for (const QString &scene : stored.scenes()) {
        const OfflineEntry entry = stored.entry(scene);
        if (QFileInfo(m_directory + u'/' + entry.file).size() == entry.bytes) {
            m_index.put(entry);
            kept.append(entry.file);
        }
    }
    QDir folder(m_directory);
    for (const QString &name : folder.entryList(QDir::Files | QDir::Hidden)) {
        if (!kept.contains(name)) {
            qCInfo(lcOffline) << "removing a file the index does not list";
            folder.remove(name);
        }
    }
    if (m_index.scenes() != stored.scenes())
        save();
}

bool OfflineStore::save() const
{
    QSaveFile file(m_directory + u'/' + kIndex);
    return prepare() && file.open(QIODevice::WriteOnly)
        && file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)
        && file.write(QJsonDocument(m_index.toJson()).toJson()) >= 0 && file.commit();
}

bool OfflineStore::download(const QString &scene, const Rendition &rendition, QString *problem)
{
    const QString name = offlineFileName(scene, rendition.size.height(), rendition.codec);
    if (!m_scene.isEmpty()) {
        *problem = u"Another download is running"_s;
        return false;
    }
    if (m_index.contains(scene)) {
        *problem = u"This scene is downloaded already"_s;
        return false;
    }
    if (name.isEmpty() || !downloadAllowed(rendition.url, m_origins) || rendition.bytes <= 0) {
        *problem = u"This copy cannot be downloaded"_s;
        return false;
    }
    if (!prepare()) {
        *problem = u"The folder for downloads cannot be made"_s;
        return false;
    }
    switch (roomFor(rendition.bytes, m_index.totalBytes(), m_available())) {
    case Room::TooLarge:
        *problem = u"Downloads may take at most %1 in all"_s.arg(byteSize(kMaxOfflineBytes));
        return false;
    case Room::DiskFull:
        *problem = u"Not enough free disk space"_s;
        return false;
    case Room::Ok:
        break;
    }
    m_file = std::make_unique<QSaveFile>(m_directory + u'/' + name);
    if (!m_file->open(QIODevice::WriteOnly)
        || !m_file->setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)) {
        m_file.reset();
        *problem = u"The download cannot be written"_s;
        return false;
    }
    m_pending = { scene, name, rendition.url, rendition.bytes, rendition.size.height(),
        rendition.codec, 0 };
    m_scene = scene;
    m_received = 0;
    m_expected = rendition.bytes;
    m_lastDataMs = m_clock.monotonicMs();
    QNetworkRequest request(rendition.url);
    request.setHeader(QNetworkRequest::UserAgentHeader, userAgent());
    m_reply = m_network.get(request);
    m_reply->setReadBufferSize(1 << 20);
    connect(m_reply, &QNetworkReply::redirected, m_reply, [this](const QUrl &target) {
        if (downloadAllowed(target, m_origins))
            Q_EMIT m_reply->redirectAllowed();
        else
            m_reply->abort();
    });
    connect(m_reply, &QNetworkReply::finished, this, &OfflineStore::tick);
    m_timer.start();
    qCInfo(lcOffline).noquote() << "downloading" << redactUrl(rendition.url.toString())
                                << rendition.bytes << "bytes";
    Q_EMIT progressChanged();
    return true;
}

void OfflineStore::tick()
{
    if (!m_reply)
        return;
    const int status = m_reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (redirecting(m_reply))
        return;
    if (status != 0 && status != 200) {
        end(false, u"The host answered %1"_s.arg(status));
        return;
    }
    const QByteArray chunk = m_reply->read(m_bytesPerTick);
    if (!chunk.isEmpty()) {
        m_lastDataMs = m_clock.monotonicMs();
        m_received += chunk.size();
        if (m_received > m_expected) {
            end(false, u"The host sent more than announced"_s);
            return;
        }
        if (m_file->write(chunk) != chunk.size()) {
            end(false, u"The download cannot be written"_s);
            return;
        }
        Q_EMIT progressChanged();
    }
    if (m_reply->isFinished() && m_reply->bytesAvailable() == 0) {
        if (m_reply->error() != QNetworkReply::NoError)
            end(false, u"The download failed: the network or the host"_s);
        else if (m_received != m_expected)
            end(false, u"The download is shorter than announced"_s);
        else
            end(true, { });
    } else if (m_clock.monotonicMs() - m_lastDataMs > kOfflineStallMs) {
        end(false, u"The download stalled"_s);
    }
}

void OfflineStore::cancel()
{
    if (m_scene.isEmpty())
        return;
    end(false, u"Cancelled"_s);
}

// The download is over: the copy is kept, or the partial file removed.
void OfflineStore::end(bool ok, const QString &problem)
{
    m_timer.stop();
    QNetworkReply *reply = m_reply;
    m_reply.clear();
    reply->abort();
    reply->deleteLater();
    const QString scene = m_scene;
    m_scene.clear();
    bool kept = false;
    if (ok && m_file->commit()) {
        m_pending.savedAt = m_clock.now().toSecsSinceEpoch();
        m_index.put(m_pending);
        kept = save();
    }
    m_file.reset(); // an uncommitted QSaveFile removes its temporary file
    QString why = problem;
    if (ok && !kept) {
        why = u"The download cannot be written"_s;
        QFile::remove(m_directory + u'/' + m_pending.file);
        m_index.remove(scene);
    }
    qCInfo(lcOffline).noquote() << "download of" << scene
                                << (kept ? u"kept"_s : u"not kept: "_s + why);
    Q_EMIT progressChanged();
    Q_EMIT finished(scene, kept, why);
    if (kept)
        Q_EMIT changed();
}

bool OfflineStore::remove(const QString &scene)
{
    if (!m_index.contains(scene))
        return false;
    const QString path = filePath(scene);
    if (QFile::exists(path) && !QFile::remove(path))
        return false;
    m_index.remove(scene);
    save();
    Q_EMIT changed();
    return true;
}

} // namespace ambient
