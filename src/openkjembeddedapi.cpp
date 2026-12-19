#include "openkjembeddedapi.h"

#include <algorithm>
#include <iterator>
#include <QCryptographicHash>
#include <QPair>
#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QRandomGenerator>
#include <QSet>
#include <QSqlError>
#include <QSqlQuery>
#include <QStringList>
#include <QUrl>
#include <QUrlQuery>
#include <QUuid>
#include <QPasswordDigestor>
#include <QBuffer>
#include <QFile>
#include <QFileInfo>

#include "okjutil.h"
#include "searchfold.h"
#include "src/miniz/miniz.h"

namespace {

// Every request this API serves is a short JSON envelope or a bare GET, so these
// caps are orders of magnitude above anything legitimate. They exist so a client
// that never finishes sending can't grow a buffer without bound on the UI thread.
constexpr int kMaxHeaderBytes = 16 * 1024;
constexpr int kMaxBodyBytes = 256 * 1024;

// A request that hasn't completed in this long is abandoned, not slow. SSE clients
// are exempt - being idle is the entire point of that connection.
constexpr qint64 kIdleTimeoutMs = 20000;
constexpr int kIdleSweepIntervalMs = 5000;

// Ceiling on simultaneous sockets. A room full of phones is a few dozen; anything
// past this is something misbehaving, and refusing is better than running the app
// out of descriptors mid-show.
constexpr int kMaxConnections = 256;

constexpr int kLoginFailureLimit = 10;
constexpr qint64 kLoginFailureWindowMs = 5 * 60 * 1000;
constexpr qint64 kLoginLockoutMs = 5 * 60 * 1000;

// A singer's session slides: every validation pushes expires_at back out to the
// full window, so someone who turns up even a few times a year never signs in twice,
// while a token nobody has touched since ages out on its own. A year is the window
// rather than something enormous because the sliding is what makes it durable -
// the length only has to outlast the gap between two visits.
constexpr qint64 kUserSessionTtlSecs = 60 * 60 * 24 * 365;
// isValidUserSession() runs on essentially every authenticated request, and this is
// the Qt main thread, so the slide is throttled: only write once the stored expiry
// has drifted at least this far from full. That is one UPDATE per singer per night
// rather than one per tap, and the only cost of the slack is that a token can lapse
// up to this long before it strictly had to.
constexpr qint64 kUserSessionRefreshAfterSecs = 60 * 60 * 24;
// The KJ's own session, unchanged and deliberately not sliding - it authorizes the
// show-control routes, so it should expire on a schedule the KJ can reason about.
constexpr qint64 kAdminSessionTtlSecs = 60 * 60 * 24 * 7;

// PBKDF2 work factor. Deliberately below the usual web-app recommendation: this
// runs on the Qt main thread, so the cost is paid as UI latency during a show.
// 50k puts a login at roughly 50ms while making an offline crack of a leaked
// openkj.sqlite ~50,000x more expensive than the SHA-256 this replaced. The value
// is stored per row, so it can be raised later without invalidating anything.
constexpr int kPbkdf2Iterations = 50000;
constexpr int kPbkdf2KeyBytes = 32;
constexpr int kSaltBytes = 16;

// The reactions a client may send. Closed vocabulary rather than free text: the
// value picks a glyph on the singer screen, and nothing arriving off the network
// should be able to choose what gets drawn there. A list rather than a set so the
// order is stable - clients are handed this to lay out their buttons.
const QStringList &cheerReactions()
{
    static const QStringList reactions{"clap", "fire", "heart", "star", "party"};
    return reactions;
}

// Cheer rate limit, per peer address. Six banked taps lets someone hammer the
// button through a big moment; the refill then holds them near two per second,
// which is about as fast as a person claps and far below what it takes to swamp
// the screen. A phone that runs dry just gets its extra taps dropped.
constexpr int kCheerBucketCapacityMilli = 6000;
constexpr int kCheerRefillPerSecMilli = 2000;

// Cheers arrive as a scatter of individual taps; this is how long they pool before
// the screen and the event stream see them. Matches the SSE coalescing interval.
constexpr int kCheerFlushMs = 250;

// A snapshot is rebuilt from scratch on every broadcast, and these fields are
// recomputed from the clock or from the remaining time on the current song each
// time - so consecutive snapshots of an unchanged show never match byte for byte.
// Stripping them is what lets a broadcast recognise that nothing happened.
void stripVolatileFields(QJsonObject &entry)
{
    entry.remove("request_time");
    entry.remove("played_at");
    entry.remove("wait_seconds");
}

QJsonArray strippedEntries(const QJsonArray &entries)
{
    QJsonArray out;
    for (const auto &value : entries) {
        QJsonObject entry = value.toObject();
        stripVolatileFields(entry);
        out.append(entry);
    }
    return out;
}

// Song downloads are read a chunk at a time and only while the socket has less than
// the high-water mark still queued, so a video is never pulled into memory whole -
// a fast LAN would otherwise drain the file into the socket buffer in one go.
constexpr qint64 kDownloadChunkBytes = 64 * 1024;
constexpr qint64 kDownloadHighWaterBytes = 512 * 1024;

QByteArray contentTypeForSuffix(const QString &suffix)
{
    static const QHash<QString, QByteArray> types{
        {"zip", "application/zip"},
        {"mp4", "video/mp4"},
        {"m4v", "video/x-m4v"},
        {"mov", "video/quicktime"},
        {"mkv", "video/x-matroska"},
        {"webm", "video/webm"},
        {"avi", "video/x-msvideo"},
        {"mp3", "audio/mpeg"},
    };
    return types.value(suffix, "application/octet-stream");
}

// "Artist - Title.ext", with the characters no filesystem will take swapped out.
QString downloadFileName(const QString &artist, const QString &title, const QString &suffix)
{
    QString base = artist.trimmed().isEmpty() ? title.trimmed() : artist.trimmed() + " - " + title.trimmed();
    static const QRegularExpression unsafe(R"([\\/:*?"<>|\x00-\x1f])");
    base.replace(unsafe, "_");
    if (base.isEmpty()) {
        base = "song";
    }
    return base + '.' + suffix;
}

// filename= carries an ASCII stand-in for clients that ignore filename*, which is
// the one with the real name in it.
QByteArray contentDisposition(const QString &fileName)
{
    QByteArray ascii;
    for (const QChar ch : fileName) {
        ascii.append(ch.unicode() >= 0x20 && ch.unicode() < 0x7f && ch != '"' ? static_cast<char>(ch.unicode()) : '_');
    }
    return "attachment; filename=\"" + ascii + "\"; filename*=UTF-8''" + QUrl::toPercentEncoding(fileName);
}

// Packs an MP3+CDG pair into one zip, which is how a player on the other end can
// take the song as a single file. Stored rather than compressed: the MP3 will not
// shrink, and a CDG is only a couple of megabytes, so deflating it would cost the UI
// thread time to save a few seconds on the LAN.
bool zipCdgPair(const QString &cdgPath, const QString &audioPath, QByteArray *out)
{
    mz_zip_archive zip{};
    if (!mz_zip_writer_init_heap(&zip, 0, 0)) {
        return false;
    }
    bool ok = true;
    for (const QString &path : {cdgPath, audioPath}) {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) {
            ok = false;
            break;
        }
        const QByteArray data = file.readAll();
        if (!mz_zip_writer_add_mem(&zip, QFileInfo(path).fileName().toUtf8().constData(), data.constData(),
                                   static_cast<size_t>(data.size()), MZ_NO_COMPRESSION)) {
            ok = false;
            break;
        }
    }
    void *buffer = nullptr;
    size_t size = 0;
    if (ok && mz_zip_writer_finalize_heap_archive(&zip, &buffer, &size)) {
        *out = QByteArray(static_cast<const char *>(buffer), static_cast<qsizetype>(size));
        // Finalizing hands the buffer over to the caller; ending the writer won't free it.
        mz_free(buffer);
    } else {
        ok = false;
    }
    mz_zip_writer_end(&zip);
    return ok;
}

} // namespace

OpenKJEmbeddedApi::OpenKJEmbeddedApi(TableModelRotation &rotationModel,
                                     TableModelQueueSongs &queueModel,
                                     TableModelKaraokeSongs &karaokeSongsModel,
                                     YoutubeFetcher &youtubeFetcher,
                                     Settings &settings,
                                     QObject *parent)
    : QObject(parent),
      m_rotationModel(rotationModel),
      m_queueModel(queueModel),
      m_karaokeSongsModel(karaokeSongsModel),
      m_youtubeFetcher(youtubeFetcher),
      m_settings(settings)
{
    connect(&m_server, &QTcpServer::newConnection, this, &OpenKJEmbeddedApi::onNewConnection);

    // Download progress is the one queue change nothing else signals, so without this
    // a phone watching a fetch would sit on a stale percentage until some unrelated
    // edit happened to push a snapshot. Coalesced like every other trigger.
    connect(&m_youtubeFetcher, &YoutubeFetcher::fetchProgress,
            this, [this](const QString &, int) { scheduleSseBroadcast(); });
    connect(&m_youtubeFetcher, &YoutubeFetcher::fetchFinished,
            this, [this](const QString &, int, bool, const QString &) { scheduleSseBroadcast(); });

    // Rotation edits arrive in bursts (a drag reorder emits per row), so coalesce
    // them into one snapshot instead of pushing a frame per signal.
    m_sseBroadcastTimer.setSingleShot(true);
    m_sseBroadcastTimer.setInterval(250);
    connect(&m_sseBroadcastTimer, &QTimer::timeout, this, &OpenKJEmbeddedApi::broadcastSseSnapshot);

    // Doubles as the keepalive: nothing signals us when a song's remaining time
    // ticks down, so a periodic snapshot is what keeps wait_seconds honest.
    m_sseRefreshTimer.setInterval(20000);
    connect(&m_sseRefreshTimer, &QTimer::timeout, this, &OpenKJEmbeddedApi::broadcastSseSnapshot);

    connect(&m_rotationModel, &TableModelRotation::rotationModified,
            this, &OpenKJEmbeddedApi::scheduleSseBroadcast);
    connect(&m_queueModel, &TableModelQueueSongs::queueModified,
            this, [this](int) { scheduleSseBroadcast(); });

    m_cheerFlushTimer.setSingleShot(true);
    m_cheerFlushTimer.setInterval(kCheerFlushMs);
    connect(&m_cheerFlushTimer, &QTimer::timeout, this, &OpenKJEmbeddedApi::flushCheers);

    m_idleSweepTimer.setInterval(kIdleSweepIntervalMs);
    connect(&m_idleSweepTimer, &QTimer::timeout, this, &OpenKJEmbeddedApi::sweepIdleConnections);
}

bool OpenKJEmbeddedApi::start(const quint16 port, const QHostAddress &address)
{
    if (m_server.isListening()) {
        return true;
    }

    ensureLocalModeSchema();
    if (!m_server.listen(address, port)) {
        return false;
    }
    m_idleSweepTimer.start();
    return true;
}

void OpenKJEmbeddedApi::stop()
{
    if (!m_server.isListening()) {
        return;
    }

    m_sseBroadcastTimer.stop();
    m_sseRefreshTimer.stop();
    m_cheerFlushTimer.stop();
    m_idleSweepTimer.stop();
    m_sseClients.clear();
    m_sseDeltaClients.clear();
    m_upNextNotified.clear();
    m_cheerPending.clear();
    m_cheerBuckets.clear();
    // Nothing to be a delta against once every subscriber is gone, so the next run
    // must start by sending somebody a whole snapshot.
    m_lastSnapshotFingerprint.clear();
    m_lastTick.clear();

    for (QTcpSocket *socket : m_connections.keys()) {
        socket->disconnectFromHost();
    }

    m_server.close();
}

void OpenKJEmbeddedApi::onNewConnection()
{
    while (m_server.hasPendingConnections()) {
        QTcpSocket *socket = m_server.nextPendingConnection();
        if (m_connections.size() >= kMaxConnections) {
            // Drop it outright rather than accept and queue: at this point the
            // useful thing is to stop consuming sockets, not to explain why.
            socket->abort();
            socket->deleteLater();
            continue;
        }
        m_connections.insert(socket, Connection{{}, QDateTime::currentMSecsSinceEpoch()});
        connect(socket, &QTcpSocket::readyRead, this, &OpenKJEmbeddedApi::onSocketReadyRead);
        connect(socket, &QTcpSocket::disconnected, this, &OpenKJEmbeddedApi::onSocketDisconnected);
    }
}

void OpenKJEmbeddedApi::onSocketReadyRead()
{
    auto *socket = qobject_cast<QTcpSocket *>(sender());
    if (!socket) {
        return;
    }
    auto connection = m_connections.find(socket);
    if (connection == m_connections.end()) {
        return;
    }

    connection->lastActivityMs = QDateTime::currentMSecsSinceEpoch();
    connection->buffer.append(socket->readAll());

    // An event-stream or download socket has nothing left to say; drop anything it
    // sends so the buffer can't grow unbounded while we hold the connection open.
    if (m_sseClients.contains(socket) || m_downloads.contains(socket)) {
        connection->buffer.clear();
        return;
    }

    HttpRequest request;
    switch (tryParseHttpRequest(connection->buffer, request)) {
        case ParseResult::Incomplete:
            return;
        case ParseResult::Malformed:
            sendErrorAndClose(socket, 400, "Malformed request");
            return;
        case ParseResult::HeaderTooLarge:
            sendErrorAndClose(socket, 431, "Request header fields too large");
            return;
        case ParseResult::BodyTooLarge:
            sendErrorAndClose(socket, 413, "Request body too large");
            return;
        case ParseResult::Complete:
            break;
    }

    if (request.method == "GET") {
        QString cleanPath;
        QUrlQuery query;
        parseRequestPath(request.path, cleanPath, query);
        if (cleanPath == "/local/events") {
            beginEventStream(socket, query);
            return;
        }
        if (cleanPath == "/local/admin/song-file") {
            beginSongDownload(socket, query);
            return;
        }
    }

    m_currentClientKey = clientKeyForRequest(socket, request);
    const QByteArray response = handleRequest(request);
    m_currentClientKey.clear();
    socket->write(response);
    socket->disconnectFromHost();
}

// Sockets are dropped on inactivity rather than on a per-request deadline, so a
// slow upload still succeeds as long as bytes keep arriving.
void OpenKJEmbeddedApi::sweepIdleConnections()
{
    const qint64 now = QDateTime::currentMSecsSinceEpoch();

    // Collected first because disconnectFromHost() can emit disconnected()
    // synchronously, and that removes the entry we would be iterating over.
    QList<QTcpSocket *> expired;
    for (auto it = m_connections.cbegin(); it != m_connections.cend(); ++it) {
        if (m_sseClients.contains(it.key())) {
            continue;
        }
        if (now - it.value().lastActivityMs >= kIdleTimeoutMs) {
            expired.append(it.key());
        }
    }
    for (QTcpSocket *socket : expired) {
        // A download that stopped draining still has bytes queued, and a graceful
        // close would wait on them forever.
        if (m_downloads.contains(socket)) {
            socket->abort();
        } else {
            socket->disconnectFromHost();
        }
    }

    // Piggyback the throttle cleanup: without it, one entry per peer address that
    // ever failed a login would accumulate for the life of the process.
    for (auto it = m_loginThrottle.begin(); it != m_loginThrottle.end();) {
        const bool locked = now < it.value().lockedUntilMs;
        const bool windowLive = now - it.value().windowStartMs < kLoginFailureWindowMs;
        it = (locked || windowLive) ? std::next(it) : m_loginThrottle.erase(it);
    }

    // Same reasoning for the cheer buckets, which accumulate an entry per phone in
    // the room. One that has sat long enough to have refilled completely is
    // indistinguishable from a peer we have never seen, so it can go.
    const qint64 fullRefillMs = (static_cast<qint64>(kCheerBucketCapacityMilli) * 1000) / kCheerRefillPerSecMilli;
    for (auto it = m_cheerBuckets.begin(); it != m_cheerBuckets.end();) {
        it = (now - it.value().lastRefillMs < fullRefillMs) ? std::next(it) : m_cheerBuckets.erase(it);
    }
}

bool OpenKJEmbeddedApi::isTrustedProxy(const QHostAddress &peer)
{
    // A tunnel or reverse proxy on this machine is the normal deployment, and it
    // connects over the loopback interface. Nothing else can reach that address, so
    // believing it needs no configuration.
    if (peer.isLoopback()) {
        return true;
    }

    const QString configured = m_settings.embeddedApiTrustedProxies().trimmed();
    if (configured.isEmpty()) {
        return false;
    }

    const QStringList entries = configured.split(',', Qt::SkipEmptyParts);
    for (const QString &entry : entries) {
        QHostAddress candidate;
        // ConvertV4MappedToIPv4 so a v4 peer arriving on a dual-stack listener still
        // matches the plain v4 address an operator would have written down.
        if (candidate.setAddress(entry.trimmed())
            && candidate.isEqual(peer, QHostAddress::ConvertV4MappedToIPv4)) {
            return true;
        }
    }
    return false;
}

// Getting this wrong is not a cosmetic problem. Both rate limiters key on the value
// this returns: the cheer bucket, which would otherwise let one enthusiastic phone
// throttle an entire room's applause, and the login lockout, which would otherwise
// let one person's fumbled password lock every singer - and the KJ - out for five
// minutes at a time.
QString OpenKJEmbeddedApi::clientKeyForRequest(QTcpSocket *socket, const HttpRequest &request)
{
    const QHostAddress peer = socket->peerAddress();
    const QString peerKey = peer.toString();
    if (!isTrustedProxy(peer)) {
        return peerKey;
    }

    // Cloudflare's header first: the edge sets it and discards any copy the client
    // sent, so it cannot be spoofed from outside. X-Forwarded-For is the general
    // fallback, where the leftmost entry is the original client and the rest are
    // proxies it passed through.
    QString forwarded = request.headers.value("cf-connecting-ip");
    if (forwarded.isEmpty()) {
        forwarded = request.headers.value("x-forwarded-for").section(',', 0, 0);
    }
    forwarded = forwarded.trimmed();
    if (forwarded.isEmpty()) {
        return peerKey;
    }

    // Parsed rather than used as written. These strings become hash keys held until
    // the idle sweep clears them, and a proxy that ever forwarded something other
    // than an address should not be able to grow that table a row at a time.
    QHostAddress parsed;
    if (!parsed.setAddress(forwarded)) {
        return peerKey;
    }
    return parsed.toString();
}

void OpenKJEmbeddedApi::sendErrorAndClose(QTcpSocket *socket, const int statusCode, const QString &message)
{
    socket->write(jsonResponse(statusCode, QJsonObject{{"ok", false}, {"error", message}}));
    socket->disconnectFromHost();
}

void OpenKJEmbeddedApi::onSocketDisconnected()
{
    auto *socket = qobject_cast<QTcpSocket *>(sender());
    if (!socket) {
        return;
    }

    m_connections.remove(socket);
    m_downloads.remove(socket);
    m_sseClients.remove(socket);
    m_sseDeltaClients.remove(socket);
    if (m_sseClients.isEmpty()) {
        m_sseRefreshTimer.stop();
        // Nothing drives evaluateUpNext() while no one is subscribed, so the set
        // would otherwise thaw out stale and swallow the first alert after someone
        // reconnects. "Already told" only means anything over a live connection.
        m_upNextNotified.clear();
    }
    socket->deleteLater();
}

void OpenKJEmbeddedApi::beginEventStream(QTcpSocket *socket, const QUrlQuery &query)
{
    QByteArray headers;
    headers.append("HTTP/1.1 200 OK\r\n");
    headers.append("Content-Type: text/event-stream; charset=utf-8\r\n");
    headers.append("Cache-Control: no-cache, no-store\r\n");
    headers.append("Connection: keep-alive\r\n");
    // Keeps reverse proxies from buffering the stream into uselessness.
    headers.append("X-Accel-Buffering: no\r\n");
    headers.append("Access-Control-Allow-Origin: *\r\n");
    headers.append("\r\n");
    // How long EventSource should wait before reconnecting after a drop.
    headers.append("retry: 3000\n\n");
    socket->write(headers);

    // Exempt from the idle sweep from here on, so let TCP notice a phone that left
    // the building. Without this a half-open stream lingers until the OS default
    // keepalive fires, which is hours away.
    socket->setSocketOption(QAbstractSocket::KeepAliveOption, 1);

    m_sseClients.insert(socket);
    // Opt-in rather than the default: a client that does not understand tick frames
    // would just watch its wait times freeze between rotation changes, and the
    // frontend is deployed separately from this server.
    if (query.queryItemValue("deltas") == "1") {
        m_sseDeltaClients.insert(socket);
    }
    if (!m_sseRefreshTimer.isActive()) {
        m_sseRefreshTimer.start();
    }

    // Send the current state immediately so a fresh subscriber doesn't have to
    // wait for the next rotation change to render anything. Always the full
    // snapshot, deltas or not - a tick is meaningless without something to apply
    // it to.
    writeSseFrame(socket, "queue", QJsonDocument(buildQueueResponse()).toJson(QJsonDocument::Compact));
}

void OpenKJEmbeddedApi::beginSongDownload(QTcpSocket *socket, const QUrlQuery &query)
{
    // Checked here rather than in a dispatcher, since this route never reaches one.
    // 401 rather than the surface's usual 200 + ok:false: a downloader that sees a
    // 200 saves whatever the body is as the song.
    if (!isValidAdminSession(query.queryItemValue("token").trimmed())) {
        sendErrorAndClose(socket, 401, "Admin authentication required");
        return;
    }

    bool idOk = false;
    const int songId = query.queryItemValue("id").toInt(&idOk);
    QSqlQuery song;
    song.prepare("SELECT path, artist, title FROM dbsongs WHERE songid = :songid AND " + catalogFilterSql());
    song.bindValue(":songid", songId);
    if (!idOk || !song.exec() || !song.next()) {
        sendErrorAndClose(socket, 404, "Song not found");
        return;
    }

    const QString path = song.value(0).toString();
    QString suffix = QFileInfo(path).suffix().toLower();
    QIODevice *source = nullptr;
    if (suffix == "cdg") {
        const QString audioPath = findMatchingAudioFile(path);
        QByteArray zip;
        if (audioPath.isEmpty() || !zipCdgPair(path, audioPath, &zip)) {
            sendErrorAndClose(socket, 404, "Song files missing");
            return;
        }
        auto *buffer = new QBuffer(socket);
        buffer->setData(zip);
        source = buffer;
        suffix = "zip";
    } else {
        source = new QFile(path, socket);
    }
    if (!source->open(QIODevice::ReadOnly)) {
        delete source;
        sendErrorAndClose(socket, 404, "Song file missing");
        return;
    }

    const QString fileName = downloadFileName(song.value(1).toString(), song.value(2).toString(), suffix);
    QByteArray headers;
    headers.append("HTTP/1.1 200 OK\r\n");
    headers.append("Content-Type: " + contentTypeForSuffix(suffix) + "\r\n");
    headers.append("Content-Length: " + QByteArray::number(source->size()) + "\r\n");
    headers.append("Content-Disposition: " + contentDisposition(fileName) + "\r\n");
    headers.append("Cache-Control: no-store\r\n");
    headers.append("Connection: close\r\n\r\n");
    socket->write(headers);

    m_downloads.insert(socket, source);
    connect(socket, &QTcpSocket::bytesWritten, this, [this, socket] { pumpDownload(socket); });
    pumpDownload(socket);
}

void OpenKJEmbeddedApi::pumpDownload(QTcpSocket *socket)
{
    QIODevice *source = m_downloads.value(socket);
    if (!source) {
        return;
    }
    // Progress counts as activity, so the idle sweep only drops a transfer that stalls.
    if (auto connection = m_connections.find(socket); connection != m_connections.end()) {
        connection->lastActivityMs = QDateTime::currentMSecsSinceEpoch();
    }

    while (socket->bytesToWrite() < kDownloadHighWaterBytes && !source->atEnd()) {
        const QByteArray chunk = source->read(kDownloadChunkBytes);
        if (chunk.isEmpty()) {
            // A read error mid-file. Content-Length has already promised the rest, so
            // cutting the connection is the only honest way to say it isn't coming.
            socket->abort();
            return;
        }
        socket->write(chunk);
    }
    if (source->atEnd()) {
        m_downloads.remove(socket);
        // Graceful, so whatever is still buffered goes out before the close.
        socket->disconnectFromHost();
    }
}

void OpenKJEmbeddedApi::scheduleSseBroadcast()
{
    if (m_sseClients.isEmpty()) {
        return;
    }
    if (!m_sseBroadcastTimer.isActive()) {
        m_sseBroadcastTimer.start();
    }
}

QByteArray OpenKJEmbeddedApi::snapshotFingerprint(const QJsonObject &snapshot)
{
    QJsonObject stable = snapshot;
    stable.insert("requests", strippedEntries(snapshot.value("requests").toArray()));
    stable.insert("recently_played", strippedEntries(snapshot.value("recently_played").toArray()));

    QJsonObject nowPlaying = snapshot.value("now_playing").toObject();
    stripVolatileFields(nowPlaying);
    // The running tally rides its own "cheer" event, which every subscriber already
    // gets within 250ms of a tap. Counting it as structural would mean a full
    // snapshot to every phone in the room for each batch of applause - the exact
    // moment the stream can least afford it.
    nowPlaying.remove("cheers");
    stable.insert("now_playing", nowPlaying);

    // QJsonDocument writes object keys in sorted order, so equal objects always
    // serialise to equal bytes.
    return QCryptographicHash::hash(QJsonDocument(stable).toJson(QJsonDocument::Compact),
                                    QCryptographicHash::Sha1);
}

QJsonObject OpenKJEmbeddedApi::snapshotTick(const QJsonObject &snapshot)
{
    // Keyed by request id rather than sent as an array, because a client applying
    // this has to find the entry it belongs to, and position in the array is not a
    // stable way to do that.
    QJsonObject waits;
    const QJsonArray requests = snapshot.value("requests").toArray();
    for (const auto &value : requests) {
        const QJsonObject entry = value.toObject();
        waits.insert(QString::number(entry.value("request_id").toInt()),
                     entry.value("wait_seconds").toInt());
    }

    return QJsonObject{
        {"serial", snapshot.value("serial")},
        {"waits", waits},
        {"cheers", snapshot.value("now_playing").toObject().value("cheers").toInt()}
    };
}

void OpenKJEmbeddedApi::broadcastSseSnapshot()
{
    if (m_sseClients.isEmpty()) {
        m_sseRefreshTimer.stop();
        m_upNextNotified.clear();
        return;
    }

    const QJsonObject snapshot = buildQueueResponse();
    const QByteArray fingerprint = snapshotFingerprint(snapshot);
    // Anything but a countdown moving: a singer added, removed, reordered, the
    // rotation advancing, a key change, the queue being locked. Those need the whole
    // picture, because a delta has no way to describe them.
    const bool structural = fingerprint != m_lastSnapshotFingerprint;
    m_lastSnapshotFingerprint = fingerprint;

    const QByteArray tick = QJsonDocument(snapshotTick(snapshot)).toJson(QJsonDocument::Compact);
    const bool tickChanged = tick != m_lastTick;
    m_lastTick = tick;

    ++m_sseEventId;
    const QByteArray full = QJsonDocument(snapshot).toJson(QJsonDocument::Compact);
    const auto clients = m_sseClients;
    for (QTcpSocket *socket : clients) {
        if (structural || !m_sseDeltaClients.contains(socket)) {
            writeSseFrame(socket, "queue", full);
        } else if (tickChanged) {
            writeSseFrame(socket, "tick", tick);
        } else {
            // Nothing has moved at all - an idle rotation, or a show that has not
            // started. Between shows this is the whole 20 s tick, every tick.
            writeSseKeepalive(socket);
        }
    }

    evaluateUpNext();
}

// The snapshot already carries turns_until, so a phone could in principle work this
// out for itself - but it would have to diff consecutive frames, and the 20 s
// keepalive and every reconnect replay the same numbers. Detecting the edge here
// instead means it is found once, against state the server already holds, and a
// singer gets told exactly once per turn no matter how their phone behaves.
void OpenKJEmbeddedApi::evaluateUpNext()
{
    const int threshold = m_settings.embeddedApiUpNextTurns();
    if (threshold <= 0) {
        m_upNextNotified.clear();
        return;
    }

    QSqlQuery query;
    query.prepare(
        "SELECT rs.name, rs.position, qs.qsongid, d.songid, d.artist, d.title, COALESCE(d.duration, 0) "
        "FROM queuesongs qs "
        "INNER JOIN rotationsingers rs ON rs.singerid = qs.singer "
        "INNER JOIN dbsongs d ON d.songid = qs.song "
        // Someone who marked themselves away gets skipped in the rotation, so paging
        // them to the mic would be wrong.
        "WHERE qs.played = 0 AND qs.singer != :nowSinger AND COALESCE(rs.paused, 0) = 0 "
        "ORDER BY rs.position ASC, qs.position ASC");
    query.bindValue(":nowSinger", currentSingerId());
    if (!query.exec()) {
        return;
    }

    QSet<QString> seen;
    QSet<QString> inWindow;
    QList<QJsonObject> alerts;
    while (query.next()) {
        const QString singer = query.value(0).toString();
        // First row per singer wins: the ORDER BY puts their next song first, and
        // that is the one the alert should name.
        if (seen.contains(singer)) {
            continue;
        }
        seen.insert(singer);

        const int position = query.value(1).toInt();
        const int turns = m_rotationModel.positionTurnDistance(position);
        // 0 means they are the singer at the mic. The query excludes that singer by
        // id, but the model's idea of who is current can lag the setting by a beat.
        if (turns <= 0 || turns > threshold) {
            continue;
        }

        inWindow.insert(singer);
        if (m_upNextNotified.contains(singer)) {
            continue;
        }
        alerts.append(QJsonObject{
            {"singer", singer},
            {"turns_until", turns},
            {"wait_seconds", m_rotationModel.positionWaitTime(position)},
            {"request_id", query.value(2).toInt()},
            {"song_id", query.value(3).toInt()},
            {"artist", query.value(4).toString()},
            {"title", query.value(5).toString()},
            {"duration_seconds", std::max(1, query.value(6).toInt() / 1000)}
        });
    }

    m_upNextNotified = inWindow;
    if (alerts.isEmpty()) {
        return;
    }

    // Fanned out to every subscriber rather than to one singer: the stream carries
    // no identity, and the queue snapshot on the same connection already names
    // everyone in the rotation, so this adds nothing a client could not read there.
    // The client raises a notification only when "singer" is the user it logged in as.
    const auto clients = m_sseClients;
    for (const QJsonObject &alert : alerts) {
        ++m_sseEventId;
        const QByteArray data = QJsonDocument(alert).toJson(QJsonDocument::Compact);
        for (QTcpSocket *socket : clients) {
            writeSseFrame(socket, "upnext", data);
        }
    }
}

bool OpenKJEmbeddedApi::sseSocketWritable(QTcpSocket *socket)
{
    if (socket->state() != QAbstractSocket::ConnectedState) {
        m_sseClients.remove(socket);
        m_sseDeltaClients.remove(socket);
        return false;
    }

    // A client that stopped reading would otherwise let the write buffer grow
    // without bound; cut it loose and let EventSource reconnect.
    if (socket->bytesToWrite() > 1024 * 1024) {
        m_sseClients.remove(socket);
        m_sseDeltaClients.remove(socket);
        socket->abort();
        return false;
    }

    return true;
}

void OpenKJEmbeddedApi::writeSseKeepalive(QTcpSocket *socket)
{
    if (!sseSocketWritable(socket)) {
        return;
    }

    // No id and no event name: a line beginning with a colon is a comment, which
    // EventSource drops without waking the page. It exists purely so the bytes keep
    // flowing.
    socket->write(": keepalive\n\n");
    socket->flush();
}

void OpenKJEmbeddedApi::writeSseFrame(QTcpSocket *socket, const QByteArray &eventName, const QByteArray &data)
{
    if (!sseSocketWritable(socket)) {
        return;
    }

    QByteArray frame;
    frame.append("id: ");
    frame.append(QByteArray::number(m_sseEventId));
    frame.append('\n');
    frame.append("event: ");
    frame.append(eventName);
    frame.append('\n');
    // Compact JSON never contains a raw newline, so a single data: line is safe.
    frame.append("data: ");
    frame.append(data);
    frame.append("\n\n");
    socket->write(frame);
    socket->flush();
}

OpenKJEmbeddedApi::ParseResult OpenKJEmbeddedApi::tryParseHttpRequest(QByteArray &buffer, HttpRequest &request)
{
    const int headerEnd = buffer.indexOf("\r\n\r\n");
    if (headerEnd < 0) {
        // Still no end of headers in sight - either more is coming or the client
        // is never going to send it.
        return buffer.size() > kMaxHeaderBytes ? ParseResult::HeaderTooLarge : ParseResult::Incomplete;
    }
    if (headerEnd > kMaxHeaderBytes) {
        return ParseResult::HeaderTooLarge;
    }

    const QByteArray headerSection = buffer.left(headerEnd);
    const QList<QByteArray> headerLines = headerSection.split('\n');
    if (headerLines.isEmpty()) {
        return ParseResult::Malformed;
    }

    const QList<QByteArray> firstLineParts = headerLines.first().trimmed().split(' ');
    if (firstLineParts.size() < 2) {
        return ParseResult::Malformed;
    }

    request.method = QString::fromUtf8(firstLineParts.at(0)).trimmed().toUpper();
    request.path = QString::fromUtf8(firstLineParts.at(1)).trimmed();
    request.headers = parseHeaders(headerLines.mid(1));

    // Parsed strictly: a garbage Content-Length used to silently read as 0, which
    // left whatever followed it sitting in the buffer to be parsed as a request.
    bool lengthValid = true;
    const qint64 contentLength = request.headers.contains("content-length")
                                         ? request.headers.value("content-length").toLongLong(&lengthValid)
                                         : 0;
    if (!lengthValid || contentLength < 0) {
        return ParseResult::Malformed;
    }
    if (contentLength > kMaxBodyBytes) {
        return ParseResult::BodyTooLarge;
    }

    const qint64 totalNeeded = static_cast<qint64>(headerEnd) + 4 + contentLength;
    if (buffer.size() < totalNeeded) {
        return ParseResult::Incomplete;
    }

    request.body = buffer.mid(headerEnd + 4, static_cast<int>(contentLength));
    buffer.remove(0, static_cast<int>(totalNeeded));
    return ParseResult::Complete;
}

QByteArray OpenKJEmbeddedApi::handleRequest(const HttpRequest &request)
{
    QString cleanPath;
    QUrlQuery query;
    parseRequestPath(request.path, cleanPath, query);

    if (request.method == "GET" && cleanPath == "/health") {
        QJsonObject out;
        out.insert("status", "ok");
        out.insert("mode", m_settings.appModeName());
        return jsonResponse(200, out);
    }

    if (request.method == "GET" && cleanPath == "/stats") {
        QSqlQuery query;
        query.exec("SELECT COUNT(1) FROM dbsongs WHERE " + catalogFilterSql());
        int songCount = 0;
        if (query.next()) {
            songCount = query.value(0).toInt();
        }

        QSqlQuery queueQuery;
        queueQuery.exec("SELECT COUNT(1) FROM queuesongs WHERE played = 0");
        int queueCount = 0;
        if (queueQuery.next()) {
            queueCount = queueQuery.value(0).toInt();
        }

        QJsonObject out;
        out.insert("status", "ok");
        out.insert("song_count", songCount);
        out.insert("request_count", queueCount);
        out.insert("accepting", isAccepting());
        out.insert("serial", m_settings.embeddedApiSerial());
        out.insert("mode", m_settings.appModeName());
        return jsonResponse(200, out);
    }

    if (request.method == "GET" && cleanPath.startsWith("/local/")) {
        return handleLocalApiGet(cleanPath, query);
    }

    if (request.method == "POST" && cleanPath == "/api.php") {
        QJsonParseError parseError;
        const QJsonDocument doc = QJsonDocument::fromJson(request.body, &parseError);
        if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
            QJsonObject out;
            out.insert("error", "true");
            out.insert("errorString", "Invalid JSON");
            return jsonResponse(400, out);
        }

        const QByteArray response = jsonResponse(200, handleApiCommand(doc.object()));
        scheduleSseBroadcast();
        return response;
    }

    if (request.method == "POST" && cleanPath == "/browse") {
        QJsonParseError parseError;
        const QJsonDocument doc = QJsonDocument::fromJson(request.body, &parseError);
        if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
            QJsonObject out;
            out.insert("error", "Invalid JSON");
            return jsonResponse(400, out);
        }

        const QJsonObject payload = doc.object();
        const QString by = payload.value("by").toString("artist").trimmed().toLower();
        const QString letter = payload.value("letter").toString("A").trimmed().toUpper();
        const int limit = std::clamp(payload.value("limit").toInt(200), 1, 1000);

        if ((by != "artist" && by != "title") || letter.size() != 1 || letter.at(0) < QChar('A') ||
            letter.at(0) > QChar('Z')) {
            QJsonObject out;
            out.insert("error", "Invalid browse params");
            return jsonResponse(400, out);
        }

        const QString primary = (by == "title") ? "titlefold" : "artistfold";
        const QString secondary = (by == "title") ? "artistfold" : "titlefold";

        // Matched and sorted on the accent-folded columns (see dbInit() v111), so
        // "Édith Piaf" is under E and sorts with the other E's rather than after Z.
        // They are COLLATE NOCASE, which is what lets SQLite turn the prefix LIKE into
        // a range seek on idx_dbsongs_fold; the source values are trimmed on ingest,
        // so a leading space can't drop a row out of its letter.
        QSqlQuery query;
        query.prepare(QString("SELECT songid, artist, title, COALESCE(duration, 0), discid FROM dbsongs "
                              "WHERE %3"
                              "AND %1 LIKE :prefix "
                              "ORDER BY %1, %2 LIMIT :limit").arg(primary, secondary, catalogFilterSql()));
        query.bindValue(":prefix", letter.toLower() + "%");
        query.bindValue(":limit", limit);

        QJsonArray songs;
        if (query.exec()) {
            while (query.next()) {
                QJsonObject song;
                song.insert("song_id", query.value(0).toInt());
                song.insert("artist", query.value(1).toString());
                song.insert("title", query.value(2).toString());
                song.insert("duration_seconds", std::max(1, query.value(3).toInt() / 1000));
                // Present only on videos, so a client that ignores it behaves exactly
                // as before. Worth badging: these are singers' own uploads, not tracks
                // the KJ vetted, and they sound like it.
                if (query.value(4).toString() == kYoutubeDiscId)
                    song.insert("source", "youtube");
                songs.append(song);
            }
        }

        QJsonObject out;
        out.insert("songs", songs);
        return jsonResponse(200, out);
    }

    if (request.method == "POST" && cleanPath.startsWith("/local/")) {
        QJsonParseError parseError;
        const QJsonDocument doc = QJsonDocument::fromJson(request.body, &parseError);
        const QJsonObject payload = (parseError.error == QJsonParseError::NoError && doc.isObject())
            ? doc.object()
            : QJsonObject();
        if (!request.body.trimmed().isEmpty() && (parseError.error != QJsonParseError::NoError || !doc.isObject())) {
            return jsonResponse(400, QJsonObject{{"ok", false}, {"error", "Invalid JSON"}});
        }
        // Most /local POSTs mutate the queue or rotation, and several of them do it
        // with raw SQL that never trips a model signal - push a snapshot regardless.
        // Cheers are the exception: they touch nothing the snapshot reports, they
        // arrive orders of magnitude more often than anything else here, and they
        // already push their own much smaller frame from flushCheers().
        const QByteArray response = handleLocalApiPost(cleanPath, payload);
        if (cleanPath != "/local/cheer") {
            scheduleSseBroadcast();
        }
        return response;
    }

    QJsonObject out;
    out.insert("error", "true");
    out.insert("errorString", "Not Found");
    return jsonResponse(404, out);
}

QJsonObject OpenKJEmbeddedApi::handleApiCommand(const QJsonObject &payload)
{
    const QString command = payload.value("command").toString();
    if (command.isEmpty()) {
        QJsonObject out;
        out.insert("error", "true");
        out.insert("errorString", "Missing command");
        return out;
    }

    // Commands that mutate show state need the admin session token /local/auth/login
    // issues. Gating here rather than inside each command handler keeps the two
    // dispatchers - this one and handleLocalApiPost() - as the only places auth is
    // decided, so a new privileged command can't be added without passing through it.
    static const QSet<QString> privilegedCommands{
        "adminAction", "setAccepting", "setEventSettings", "deleteRequest", "clearRequests"};
    if (privilegedCommands.contains(command) &&
        !isValidAdminSession(payload.value("token").toString().trimmed())) {
        // Callers of this envelope read either shape depending on the command
        // (getEventSettings answers with "ok", the rest with "error"), so answer both.
        return QJsonObject{{"command", command},
                           {"error", "true"},
                           {"errorString", "Admin authentication required"},
                           {"ok", false}};
    }

    if (command == "connectionTest") {
        QJsonObject out;
        out.insert("command", command);
        out.insert("connection", "ok");
        return out;
    }

    if (command == "getSerial") {
        QJsonObject out;
        out.insert("command", command);
        out.insert("serial", m_settings.embeddedApiSerial());
        out.insert("error", "false");
        return out;
    }

    if (command == "venueAccepting" || command == "getAccepting") {
        QJsonObject out;
        out.insert("command", command);
        out.insert("accepting", isAccepting());
        out.insert("venue_id", 0);
        return out;
    }

    if (command == "setAccepting") {
        return commandSetAccepting(payload);
    }

    if (command == "adminAction") {
        return commandAdminAction(payload);
    }

    if (command == "getVenues") {
        QJsonObject venue;
        venue.insert("venue_id", 0);
        venue.insert("accepting", isAccepting());
        venue.insert("name", "OpenKJ");
        venue.insert("url_name", "none");

        QJsonArray venues;
        venues.append(venue);

        QJsonObject out;
        out.insert("command", command);
        out.insert("error", "false");
        out.insert("venues", venues);
        return out;
    }

    if (command == "search") {
        return commandSearch(payload);
    }

    if (command == "submitRequest") {
        // Unauthenticated by design - a guest types a name and requests a song - but
        // a caller who did present credentials gets to use them, so a singer's own
        // client can queue under their account name and the KJ's can queue for
        // anyone. Everyone else is a guest, whatever name they typed.
        const QString token = payload.value("token").toString().trimmed();
        if (isValidAdminSession(token)) {
            return commandSubmitRequest(payload, {}, true);
        }
        QString normalized;
        isValidUserSession(token, &normalized);
        return commandSubmitRequest(payload, normalized);
    }

    if (command == "getRequests") {
        return commandGetRequests();
    }

    if (command == "getCapabilities") {
        return buildCapabilities();
    }

    if (command == "getEventSettings") {
        return buildEventSettings();
    }

    if (command == "setEventSettings") {
        const QString appName = payload.value("appName").toString().trimmed();
        const QString tagline = payload.value("tagline").toString().trimmed();
        QSqlQuery query;
        query.prepare("INSERT INTO local_event_settings (settings_id, app_name, tagline) VALUES (1, :app_name, :tagline) "
                      "ON CONFLICT(settings_id) DO UPDATE SET app_name = excluded.app_name, tagline = excluded.tagline");
        query.bindValue(":app_name", appName.isEmpty() ? "OpenKJ" : appName);
        query.bindValue(":tagline", tagline);
        if (!query.exec()) {
            return QJsonObject{{"ok", false}, {"error", query.lastError().text()}};
        }
        return buildEventSettings();
    }

    if (command == "deleteRequest") {
        return commandDeleteRequest(payload);
    }

    if (command == "clearRequests") {
        QSqlQuery query;
        query.exec("DELETE FROM local_request_owners WHERE request_id IN "
                   "(SELECT qsongid FROM queuesongs WHERE played = 0)");
        query.exec("DELETE FROM queuesongs WHERE played = 0");
        syncQueueModel(-1);
        nextSerial();

        QJsonObject out;
        out.insert("command", command);
        out.insert("error", "false");
        out.insert("serial", m_settings.embeddedApiSerial());
        return out;
    }

    if (command == "addSongs" || command == "clearDatabase") {
        // Not needed when OpenKJ serves its own catalog. Keep compatibility with success response.
        QJsonObject out;
        out.insert("command", command);
        out.insert("error", "false");
        out.insert("serial", m_settings.embeddedApiSerial());
        return out;
    }

    QJsonObject out;
    out.insert("command", command);
    out.insert("error", "true");
    out.insert("errorString", QString("Unsupported command: %1").arg(command));
    return out;
}

QJsonObject OpenKJEmbeddedApi::commandSearch(const QJsonObject &payload)
{
    const QString searchString = payload.value("searchString").toString().trimmed();
    const int limit = std::clamp(payload.value("limit").toInt(100), 1, 500);

    QStringList terms = searchString.split(' ', Qt::SkipEmptyParts);
    QSqlQuery query;

    QString sql = "SELECT songid, artist, title, COALESCE(duration, 0), discid FROM dbsongs "
                  "WHERE " + catalogFilterSql();
    if (!terms.isEmpty()) {
        // Against the accent-folded columns with folded terms, so "beyonce" finds
        // "Beyoncé" - SQLite's LIKE only folds ASCII case, and not accents at all. A
        // row renamed a moment ago has its folds cleared until the next refresh, so it
        // falls back to the raw names rather than dropping out of results meanwhile.
        for (int i = 0; i < terms.size(); ++i) {
            sql += QString("AND (COALESCE(artistfold, artist) || ' ' || COALESCE(titlefold, title)) "
                           "LIKE :term%1 ").arg(i);
        }
    }
    // The folded columns carry idx_dbsongs_fold, so the index supplies the order and
    // SQLite can stop at LIMIT instead of sorting every match into a temp B-tree first.
    sql += QString("ORDER BY artistfold, titlefold LIMIT %1").arg(limit);

    query.prepare(sql);
    for (int i = 0; i < terms.size(); ++i) {
        query.bindValue(QString(":term%1").arg(i), QString("%%1%").arg(okj::foldForSearch(terms.at(i))));
    }

    QJsonArray songs;
    if (query.exec()) {
        while (query.next()) {
            const QString artist = query.value(1).toString();
            const QString title = query.value(2).toString();
            const QString combined = (artist + " " + title).toLower();
            if (combined.contains("wvocal") || combined.contains("w-vocal") || combined.contains("vocals")) {
                continue;
            }

            QJsonObject song;
            song.insert("song_id", query.value(0).toInt());
            song.insert("artist", artist);
            song.insert("title", title);
            song.insert("duration_seconds", std::max(1, query.value(3).toInt() / 1000));
            if (query.value(4).toString() == kYoutubeDiscId)
                song.insert("source", "youtube");
            songs.append(song);
        }
    }

    QJsonObject out;
    out.insert("command", "search");
    out.insert("songs", songs);
    return out;
}

QJsonObject OpenKJEmbeddedApi::listLibraryForAdmin(const QUrlQuery &query)
{
    if (!isValidAdminSession(query.queryItemValue("token").trimmed())) {
        return QJsonObject{{"ok", false}, {"error", "Admin authentication required"}};
    }

    const QStringList terms = query.queryItemValue("q", QUrl::FullyDecoded).split(' ', Qt::SkipEmptyParts);
    const int limit = limitParam(query, 200, 1000);
    const int offset = std::max(0, query.queryItemValue("offset").toInt());

    // Same matching and order as commandSearch(), so the two agree on what a query finds.
    QString sql = "SELECT songid, artist, title, COALESCE(duration, 0), discid, path FROM dbsongs "
                  "WHERE " + catalogFilterSql();
    for (int i = 0; i < terms.size(); ++i) {
        sql += QString("AND (COALESCE(artistfold, artist) || ' ' || COALESCE(titlefold, title)) "
                       "LIKE :term%1 ").arg(i);
    }
    sql += QString("ORDER BY artistfold, titlefold LIMIT %1 OFFSET %2").arg(limit).arg(offset);

    QSqlQuery songQuery;
    songQuery.prepare(sql);
    for (int i = 0; i < terms.size(); ++i) {
        songQuery.bindValue(QString(":term%1").arg(i), QString("%%1%").arg(okj::foldForSearch(terms.at(i))));
    }
    if (!songQuery.exec()) {
        return QJsonObject{{"ok", false}, {"error", "Library query failed"}};
    }

    QJsonArray songs;
    while (songQuery.next()) {
        const QString discId = songQuery.value(4).toString();
        // "cdg" means an MP3+CDG pair, which the song-file route sends as one zip.
        QJsonObject song{
            {"song_id", songQuery.value(0).toInt()},
            {"artist", songQuery.value(1).toString()},
            {"title", songQuery.value(2).toString()},
            {"duration_seconds", std::max(1, songQuery.value(3).toInt() / 1000)},
            {"format", QFileInfo(songQuery.value(5).toString()).suffix().toLower()},
        };
        if (discId == kYoutubeDiscId) {
            song.insert("source", "youtube");
        } else if (!discId.isEmpty()) {
            song.insert("discid", discId);
        }
        songs.append(song);
    }

    return QJsonObject{{"ok", true}, {"songs", songs}, {"offset", offset}, {"limit", limit}};
}

bool OpenKJEmbeddedApi::nameIsClaimedByAnotherUser(const QString &singerName, const QString &authorizedUser) const
{
    const QString normalized = normalizeUsername(singerName);
    if (!authorizedUser.isEmpty() && authorizedUser == normalized) {
        return false;
    }

    QSqlQuery query;
    query.prepare("SELECT 1 FROM local_users WHERE username_normalized = :username");
    query.bindValue(":username", normalized);
    return query.exec() && query.next();
}

QJsonObject OpenKJEmbeddedApi::commandSubmitRequest(const QJsonObject &payload, const QString &authorizedUser,
                                                   const bool asAdmin)
{
    if (!isAccepting()) {
        QJsonObject out;
        out.insert("command", "submitRequest");
        out.insert("error", "true");
        out.insert("errorString", "Requests not accepted");
        return out;
    }

    bool ok = false;
    int songId = payload.value("songId").toVariant().toInt(&ok);
    if (!ok && payload.value("songId").isString()) {
        songId = payload.value("songId").toString().toInt(&ok);
    }
    const QString singerName = payload.value("singerName").toString().trimmed();

    if (!ok || songId < 1 || singerName.isEmpty()) {
        QJsonObject out;
        out.insert("command", "submitRequest");
        out.insert("error", "true");
        out.insert("errorString", "Missing songId or singerName");
        return out;
    }

    // That the id parses is not that the song exists. submitRequest is unauthenticated -
    // it is not in privilegedCommands - and the id goes on to the library model, so an id
    // for a song that isn't there has to be turned away here, before a singer gets added
    // to the rotation for a request that cannot be filled. Same check addUserFavorite()
    // makes below, in the same terms the singers' own clients would get.
    QSqlQuery songExists;
    songExists.prepare("SELECT songid FROM dbsongs WHERE songid = :song_id "
                       "AND discid != '!!DROPPED!!' AND bad = 0");
    songExists.bindValue(":song_id", songId);
    if (!songExists.exec() || !songExists.next()) {
        QJsonObject out;
        out.insert("command", "submitRequest");
        out.insert("error", "true");
        out.insert("errorString", "Unknown songId");
        return out;
    }

    // Checked before the singer is looked up or created, so a guest can neither add
    // to a registered singer's queue nor take their name in the rotation. Deliberately
    // not phrased as "wrong password": the name is not secret, and the singer standing
    // at the machine needs to be told to sign in, not that they got something wrong.
    if (!asAdmin && nameIsClaimedByAnotherUser(singerName, authorizedUser)) {
        QJsonObject out;
        out.insert("command", "submitRequest");
        out.insert("error", "true");
        out.insert("errorString", QString("%1 is a registered singer - sign in as %1 to add songs to that queue")
                                          .arg(singerName));
        out.insert("requiresLogin", true);
        return out;
    }

    int singerId = -1;
    if (m_rotationModel.singerExists(singerName)) {
        singerId = m_rotationModel.getSingerByName(singerName).id;
    } else {
        singerId = m_rotationModel.singerAdd(singerName, m_settings.lastSingerAddPositionType());
    }

    if (TableModelQueueSongs::singerHasUnplayedSong(singerId, songId)) {
        QJsonObject out;
        out.insert("command", "submitRequest");
        out.insert("error", "true");
        out.insert("errorString", "This song is already in your queue");
        return out;
    }

    m_queueModel.songAddSlot(songId, singerId, 0);
    nextSerial();
    emit songSubmitted();

    QJsonObject out;
    out.insert("command", "submitRequest");
    out.insert("error", "false");
    out.insert("success", true);
    return out;
}

QJsonObject OpenKJEmbeddedApi::commandGetRequests()
{
    const int nowSingerId = currentSingerId();

    QJsonObject nowPlaying;
    int nowPlayingId = -1;
    if (nowSingerId >= 0) {
        QSqlQuery nowQuery;
        nowQuery.prepare(
            "SELECT qs.qsongid, rs.name, d.songid, d.artist, d.title, COALESCE(d.duration, 0) "
            "FROM queuesongs qs "
            "INNER JOIN rotationsingers rs ON rs.singerid = qs.singer "
            "INNER JOIN dbsongs d ON d.songid = qs.song "
            "WHERE qs.singer = :singerId AND qs.played = 1 "
            "ORDER BY qs.position DESC LIMIT 1");
        nowQuery.bindValue(":singerId", nowSingerId);
        if (nowQuery.exec() && nowQuery.next()) {
            nowPlayingId = nowQuery.value(0).toInt();
            nowPlaying.insert("request_id", nowPlayingId);
            nowPlaying.insert("singer", nowQuery.value(1).toString());
            nowPlaying.insert("song_id", nowQuery.value(2).toInt());
            nowPlaying.insert("artist", nowQuery.value(3).toString());
            nowPlaying.insert("title", nowQuery.value(4).toString());
            nowPlaying.insert("duration_seconds", std::max(1, nowQuery.value(5).toInt() / 1000));
            // The live pipeline value, not queuesongs.keychg - the KJ's spinbox can
            // have moved the key without writing to the database. The client needs
            // this to display where the key actually sits.
            nowPlaying.insert("key_change", m_livePitch);
            // False in the gap between songs, when this row is really the song that
            // just finished. Clients gate the self-skip control on it.
            nowPlaying.insert("is_playing", m_karaokePlaying);
            // Carried here as well as on the "cheer" event so a phone that connects
            // mid-song shows the tally so far rather than starting from zero.
            nowPlaying.insert("cheers", m_cheerSongTotal);
            nowPlaying.insert("request_time", QDateTime::currentSecsSinceEpoch());
        }
    }

    QSqlQuery query;
    query.prepare(
        "SELECT qs.qsongid, rs.name, d.songid, d.artist, d.title, COALESCE(d.duration, 0), qs.keychg, "
        "COALESCE(rs.paused, 0), rs.position, yf.state, COALESCE(yf.progress, 0) "
        "FROM queuesongs qs "
        "INNER JOIN rotationsingers rs ON rs.singerid = qs.singer "
        "INNER JOIN dbsongs d ON d.songid = qs.song "
        "LEFT JOIN local_youtube_fetches yf ON yf.songid = d.songid "
        "WHERE qs.played = 0 AND qs.singer != :nowSinger "
        "ORDER BY rs.position ASC, qs.position ASC");
    query.bindValue(":nowSinger", nowSingerId);

    QJsonArray requests;
    if (query.exec()) {
        while (query.next()) {
            const int singerPosition = query.value(8).toInt();
            QJsonObject request;
            request.insert("request_id", query.value(0).toInt());
            request.insert("singer", query.value(1).toString());
            request.insert("song_id", query.value(2).toInt());
            request.insert("artist", query.value(3).toString());
            request.insert("title", query.value(4).toString());
            request.insert("duration_seconds", std::max(1, query.value(5).toInt() / 1000));
            request.insert("key_change", query.value(6).toInt());
            request.insert("singer_paused", query.value(7).toBool());
            request.insert("turns_until", m_rotationModel.positionTurnDistance(singerPosition));
            request.insert("wait_seconds", m_rotationModel.positionWaitTime(singerPosition));
            request.insert("request_time", QDateTime::currentSecsSinceEpoch());
            // Absent for library songs, so a client that knows nothing about this sees
            // exactly what it saw before.
            if (const QString mediaState = query.value(9).toString(); !mediaState.isEmpty()) {
                request.insert("media_state", mediaState);
                request.insert("media_progress", query.value(10).toInt());
            }
            requests.append(request);
        }
    }

    // Include the current singer's remaining queued songs (beyond the one currently playing)
    // so their personal queue is visible in the web UI.
    if (nowSingerId >= 0) {
        QSqlQuery remainingQuery;
        remainingQuery.prepare(
            "SELECT qs.qsongid, rs.name, d.songid, d.artist, d.title, COALESCE(d.duration, 0), qs.keychg, "
            "COALESCE(rs.paused, 0), yf.state, COALESCE(yf.progress, 0) "
            "FROM queuesongs qs "
            "INNER JOIN rotationsingers rs ON rs.singerid = qs.singer "
            "INNER JOIN dbsongs d ON d.songid = qs.song "
            "LEFT JOIN local_youtube_fetches yf ON yf.songid = d.songid "
            "WHERE qs.played = 0 AND qs.singer = :singerId AND qs.qsongid != :nowPlayingId "
            "ORDER BY qs.position ASC");
        remainingQuery.bindValue(":singerId", nowSingerId);
        remainingQuery.bindValue(":nowPlayingId", nowPlayingId);
        if (remainingQuery.exec()) {
            while (remainingQuery.next()) {
                QJsonObject request;
                request.insert("request_id", remainingQuery.value(0).toInt());
                request.insert("singer", remainingQuery.value(1).toString());
                request.insert("song_id", remainingQuery.value(2).toInt());
                request.insert("artist", remainingQuery.value(3).toString());
                request.insert("title", remainingQuery.value(4).toString());
                request.insert("duration_seconds", std::max(1, remainingQuery.value(5).toInt() / 1000));
                request.insert("key_change", remainingQuery.value(6).toInt());
                request.insert("singer_paused", remainingQuery.value(7).toBool());
                // These are the current singer's own leftovers - they're at the mic now,
                // so there is no wait to report.
                request.insert("turns_until", 0);
                request.insert("wait_seconds", 0);
                request.insert("request_time", QDateTime::currentSecsSinceEpoch());
                if (const QString mediaState = remainingQuery.value(8).toString(); !mediaState.isEmpty()) {
                    request.insert("media_state", mediaState);
                    request.insert("media_progress", remainingQuery.value(9).toInt());
                }
                requests.append(request);
            }
        }
    }

    QJsonArray recentlyPlayed;
    if (nowSingerId >= 0) {
        QSqlQuery playedQuery;
        playedQuery.prepare(
            "SELECT qs.qsongid, rs.name, d.songid, d.artist, d.title, COALESCE(d.duration, 0) "
            "FROM queuesongs qs "
            "INNER JOIN rotationsingers rs ON rs.singerid = qs.singer "
            "INNER JOIN dbsongs d ON d.songid = qs.song "
            "WHERE qs.played = 1 "
            "ORDER BY qs.qsongid DESC LIMIT 30");
        if (playedQuery.exec()) {
            while (playedQuery.next()) {
                QJsonObject item;
                item.insert("request_id", playedQuery.value(0).toInt());
                item.insert("singer", playedQuery.value(1).toString());
                item.insert("song_id", playedQuery.value(2).toInt());
                item.insert("artist", playedQuery.value(3).toString());
                item.insert("title", playedQuery.value(4).toString());
                item.insert("duration_seconds", std::max(1, playedQuery.value(5).toInt() / 1000));
                item.insert("played_at", QDateTime::currentSecsSinceEpoch());
                recentlyPlayed.append(item);
            }
        }
    }

    QJsonObject out;
    out.insert("command", "getRequests");
    out.insert("error", "false");
    out.insert("serial", m_settings.embeddedApiSerial());
    out.insert("requests", requests);
    out.insert("now_playing", nowPlaying);
    // No "up_next": it was a byte-for-byte copy of "requests", doubling the largest
    // part of every snapshot for nothing. "requests" is already in rotation order,
    // so the head of it is what up next ever meant.
    out.insert("recently_played", recentlyPlayed);
    return out;
}

QJsonObject OpenKJEmbeddedApi::commandDeleteRequest(const QJsonObject &payload)
{
    bool ok = false;
    const int requestId = payload.value("request_id").toVariant().toInt(&ok);
    if (!ok) {
        QJsonObject out;
        out.insert("command", "deleteRequest");
        out.insert("error", "true");
        out.insert("errorString", "Missing request_id");
        return out;
    }

    removeQueueSongById(requestId);
    nextSerial();

    QJsonObject out;
    out.insert("command", "deleteRequest");
    out.insert("error", "false");
    out.insert("serial", m_settings.embeddedApiSerial());
    return out;
}

QJsonObject OpenKJEmbeddedApi::commandSetAccepting(const QJsonObject &payload)
{
    bool accepting = payload.value("accepting").toBool(true);
    if (payload.value("accepting").isDouble()) {
        accepting = payload.value("accepting").toInt() != 0;
    }

    setAccepting(accepting);
    nextSerial();

    QJsonObject out;
    out.insert("command", "setAccepting");
    out.insert("error", "false");
    out.insert("venue_id", 0);
    out.insert("accepting", accepting);
    out.insert("serial", m_settings.embeddedApiSerial());
    return out;
}

QJsonObject OpenKJEmbeddedApi::commandAdminAction(const QJsonObject &payload)
{
    const QString action = payload.value("action").toString().trimmed();
    if (action.isEmpty()) {
        return QJsonObject{{"command", "adminAction"}, {"error", "true"}, {"errorString", "Missing action"}};
    }

    bool success = false;
    if (action == "remove_song") {
        success = removeQueueSongById(payload.value("request_id").toVariant().toInt());
    } else if (action == "move_song_up") {
        success = moveQueueSongByOffset(payload.value("request_id").toVariant().toInt(), -1);
    } else if (action == "move_song_down") {
        success = moveQueueSongByOffset(payload.value("request_id").toVariant().toInt(), 1);
    } else if (action == "set_key_change") {
        int requestId = payload.value("request_id").toVariant().toInt();
        if (requestId <= 0) {
            QSqlQuery query;
            query.prepare("SELECT qsongid FROM queuesongs WHERE singer = :singer AND played = 0 ORDER BY position LIMIT 1");
            query.bindValue(":singer", currentSingerId());
            if (query.exec() && query.next()) {
                requestId = query.value(0).toInt();
            }
        }
        success = requestId > 0 && setQueueSongKey(requestId, payload.value("value").toInt());
    } else if (action == "skip_song") {
        const int singerId = currentSingerId();
        success = false;
        if (singerId >= 0) {
            QSqlQuery query;
            query.prepare("SELECT qsongid FROM queuesongs WHERE singer = :singer AND played = 0 ORDER BY position LIMIT 1");
            query.bindValue(":singer", singerId);
            if (query.exec() && query.next()) {
                // The model's own setter, for the same reason as setQueueSongKey().
                m_queueModel.setPlayed(query.value(0).toInt());
                success = true;
            }
        }
    } else if (action == "rotation_next" || action == "rotation_previous") {
        // Through the model, not the setting: the model only reads the setting at
        // startup, so writing it alone moved the phones' idea of who is up while the
        // desktop and the autoplay advance carried on from the old singer.
        const int id = nextSingerId(action == "rotation_next" ? 1 : -1);
        if (id >= 0) {
            m_rotationModel.setCurrentSinger(id);
            success = true;
        }
    } else if (action == "set_volume") {
        m_settings.setAudioVolume(std::clamp(payload.value("value").toInt(60), 0, 100));
        success = true;
    } else if (action == "lock_queue") {
        setAccepting(false);
        success = true;
    } else if (action == "unlock_queue") {
        setAccepting(true);
        success = true;
    }

    if (!success) {
        return QJsonObject{
            {"command", "adminAction"},
            {"error", "true"},
            {"errorString", QString("Action failed or unsupported: %1").arg(action)}
        };
    }

    nextSerial();
    return QJsonObject{{"command", "adminAction"}, {"error", "false"}, {"serial", m_settings.embeddedApiSerial()}};
}

QByteArray OpenKJEmbeddedApi::handleLocalApiGet(const QString &path, const QUrlQuery &query)
{
    if (path == "/local/queue") {
        return jsonResponse(200, buildQueueResponse());
    }
    if (path == "/local/songs") {
        // FullyDecoded, not the default PrettyDecoded: the latter leaves reserved
        // characters percent-encoded, and the request site sends ' as %27, so "it's"
        // arrived as the literal term "it%27s" and matched nothing.
        const QString q = query.queryItemValue("q", QUrl::FullyDecoded);
        return jsonResponse(200, commandSearch(QJsonObject{{"searchString", q},
                                                           {"limit", limitParam(query, 100, 500)}}));
    }
    if (path == "/local/user/me") {
        return jsonResponse(200, currentLocalUser(query));
    }
    if (path == "/local/user/favorites") {
        return jsonResponse(200, listUserFavorites(query));
    }
    if (path == "/local/user/history") {
        return jsonResponse(200, listUserHistory(query));
    }
    if (path == "/local/auth/me") {
        return jsonResponse(200, currentAdmin(query));
    }
    if (path == "/local/admin/library") {
        return jsonResponse(200, listLibraryForAdmin(query));
    }
    if (path == "/local/capabilities") {
        return jsonResponse(200, buildCapabilities());
    }
    if (path == "/local/event-settings") {
        return jsonResponse(200, buildEventSettings());
    }

    return jsonResponse(404, QJsonObject{{"ok", false}, {"error", "Not Found"}});
}

QByteArray OpenKJEmbeddedApi::handleLocalApiPost(const QString &path, const QJsonObject &payload)
{
    // The admin-only half of this dispatcher, gated the same way and on the same
    // token as the privileged commands in handleApiCommand(). The user routes below
    // are not listed here: they authorize a specific singer against their own queue
    // entry, which only the individual handler can decide.
    static const QSet<QString> adminPaths{"/local/admin/action", "/local/event-settings"};
    if (adminPaths.contains(path) && !isValidAdminSession(payload.value("token").toString().trimmed())) {
        // 200 + ok:false, matching how every other auth failure on this surface answers -
        // a client that throws on non-2xx would swallow the message.
        return jsonResponse(200, QJsonObject{{"ok", false}, {"error", "Admin authentication required"}});
    }

    if (path == "/local/user/register") {
        return jsonResponse(200, registerLocalUser(payload));
    }
    if (path == "/local/user/login") {
        return jsonResponse(200, loginLocalUser(payload));
    }
    if (path == "/local/user/logout") {
        return jsonResponse(200, logoutLocalUser(payload));
    }
    if (path == "/local/user/profile/name") {
        return jsonResponse(200, updateLocalUsername(payload));
    }
    if (path == "/local/user/profile/password") {
        return jsonResponse(200, updateLocalPassword(payload));
    }
    if (path == "/local/user/favorites") {
        return jsonResponse(200, addUserFavorite(payload));
    }
    if (path == "/local/user/favorites/remove") {
        return jsonResponse(200, removeUserFavorite(payload));
    }
    if (path == "/local/request") {
        return jsonResponse(200, requestSongFromLocalUser(payload));
    }
    if (path == "/local/request/youtube") {
        return jsonResponse(200, requestYoutubeVideo(payload));
    }
    if (path == "/local/youtube/cached") {
        return jsonResponse(200, youtubeCachedStatus(payload));
    }
    if (path == "/local/request/remove") {
        return jsonResponse(200, removeOwnRequest(payload));
    }
    if (path == "/local/request/move") {
        return jsonResponse(200, moveOwnRequest(payload));
    }
    if (path == "/local/user/away") {
        return jsonResponse(200, setOwnAway(payload));
    }
    if (path == "/local/request/key") {
        return jsonResponse(200, setOwnSongKey(payload));
    }
    if (path == "/local/request/skip") {
        return jsonResponse(200, skipOwnSong(payload));
    }
    if (path == "/local/cheer") {
        return jsonResponse(200, recordCheer(payload));
    }
    if (path == "/local/auth/login") {
        return jsonResponse(200, loginAdmin(payload));
    }
    if (path == "/local/auth/logout") {
        return jsonResponse(200, logoutAdmin(payload));
    }
    if (path == "/local/admin/action") {
        return jsonResponse(200, runAdminActionRest(payload));
    }
    if (path == "/local/event-settings") {
        const QString appName = payload.value("appName").toString().trimmed();
        const QString tagline = payload.value("tagline").toString().trimmed();
        QSqlQuery query;
        query.prepare("INSERT INTO local_event_settings (settings_id, app_name, tagline) VALUES (1, :app_name, :tagline) "
                      "ON CONFLICT(settings_id) DO UPDATE SET app_name = excluded.app_name, tagline = excluded.tagline");
        query.bindValue(":app_name", appName.isEmpty() ? "OpenKJ" : appName);
        query.bindValue(":tagline", tagline);
        const bool ok = query.exec();
        return jsonResponse(ok ? 200 : 400,
                            ok ? buildEventSettings()
                               : QJsonObject{{"ok", false}, {"error", query.lastError().text()}});
    }

    return jsonResponse(404, QJsonObject{{"ok", false}, {"error", "Not Found"}});
}

void OpenKJEmbeddedApi::parseRequestPath(const QString &path, QString &cleanPath, QUrlQuery &query)
{
    const QUrl url(path);
    cleanPath = url.path();
    // QUrlQuery keeps '+' as a literal plus, but browsers form-encode a space as '+'
    // (URLSearchParams does), which turned every multi-word search into one term. A
    // real plus arrives as %2B, so it is unaffected.
    QString rawQuery = url.query(QUrl::FullyEncoded);
    rawQuery.replace('+', QStringLiteral("%20"));
    query = QUrlQuery(rawQuery);
}

// An absent or unparseable limit gets the default. Reading it with a bare toInt() made
// it 0, which the clamp then turned into a single result.
int OpenKJEmbeddedApi::limitParam(const QUrlQuery &query, const int fallback, const int max)
{
    bool ok = false;
    const int value = query.queryItemValue("limit").toInt(&ok);
    return std::clamp(ok ? value : fallback, 1, max);
}

QByteArray OpenKJEmbeddedApi::jsonResponse(const int statusCode, const QJsonObject &object) const
{
    const QByteArray body = QJsonDocument(object).toJson(QJsonDocument::Compact);
    QByteArray response;
    response.append("HTTP/1.1 ");
    response.append(QByteArray::number(statusCode));
    response.append(" ");
    response.append(statusText(statusCode));
    response.append("\r\n");
    response.append("Content-Type: application/json; charset=utf-8\r\n");
    response.append("Content-Length: ");
    response.append(QByteArray::number(body.size()));
    response.append("\r\n");
    response.append("Connection: close\r\n\r\n");
    response.append(body);
    return response;
}

QByteArray OpenKJEmbeddedApi::statusText(const int code)
{
    switch (code) {
        case 200:
            return "OK";
        case 400:
            return "Bad Request";
        case 401:
            return "Unauthorized";
        case 404:
            return "Not Found";
        case 413:
            return "Payload Too Large";
        case 431:
            return "Request Header Fields Too Large";
        case 500:
            return "Internal Server Error";
        default:
            return "Error";
    }
}

QHash<QString, QString> OpenKJEmbeddedApi::parseHeaders(const QList<QByteArray> &headerLines)
{
    QHash<QString, QString> headers;
    for (const auto &lineRaw : headerLines) {
        const QByteArray line = lineRaw.trimmed();
        const int sep = line.indexOf(':');
        if (sep <= 0) {
            continue;
        }

        const QString key = QString::fromUtf8(line.left(sep)).trimmed().toLower();
        const QString value = QString::fromUtf8(line.mid(sep + 1)).trimmed();
        headers.insert(key, value);
    }

    return headers;
}

int OpenKJEmbeddedApi::nextSerial()
{
    int serial = QRandomGenerator::global()->bounded(100000);
    if (serial == m_settings.embeddedApiSerial()) {
        serial = (serial + 1) % 100000;
    }
    m_settings.setEmbeddedApiSerial(serial);
    return serial;
}

bool OpenKJEmbeddedApi::isAccepting() const
{
    return m_settings.embeddedApiAccepting();
}

void OpenKJEmbeddedApi::setAccepting(const bool accepting)
{
    m_settings.setEmbeddedApiAccepting(accepting);
}

bool OpenKJEmbeddedApi::removeQueueSongById(const int qsongId)
{
    QSqlQuery find;
    find.prepare("SELECT singer FROM queuesongs WHERE qsongid = :id LIMIT 1");
    find.bindValue(":id", qsongId);
    int singerId = -1;
    if (find.exec() && find.next()) {
        singerId = find.value(0).toInt();
    }

    QSqlQuery del;
    del.prepare("DELETE FROM queuesongs WHERE qsongid = :id");
    del.bindValue(":id", qsongId);
    const bool removed = del.exec();

    if (removed) {
        QSqlQuery ownerCleanup;
        ownerCleanup.prepare("DELETE FROM local_request_owners WHERE request_id = :id");
        ownerCleanup.bindValue(":id", qsongId);
        ownerCleanup.exec();
    }

    if (removed && singerId >= 0) {
        normalizeSingerQueuePositions(singerId);
        syncQueueModel(singerId);
    }

    return removed;
}

// Everything here that writes queuesongs directly has to come back through this.
// TableModelQueueSongs::commitChanges() rewrites the loaded singer's rows from memory
// on the KJ's next drag, remove or sort, so a row changed underneath a stale model is
// quietly put back the way it was. The signal is what redraws the rotation's next-song
// column and pushes a snapshot to the phones.
void OpenKJEmbeddedApi::syncQueueModel(const int singerId)
{
    const int loaded = m_queueModel.getSingerId();
    if (loaded >= 0 && (singerId < 0 || singerId == loaded)) {
        m_queueModel.loadSinger(loaded);
    }
    emit m_queueModel.queueModified(singerId < 0 ? loaded : singerId);
}

void OpenKJEmbeddedApi::normalizeSingerQueuePositions(const int singerId)
{
    QSqlQuery query;
    query.prepare("SELECT qsongid FROM queuesongs WHERE singer = :singerId ORDER BY position ASC, qsongid ASC");
    query.bindValue(":singerId", singerId);
    if (!query.exec()) {
        return;
    }

    QList<int> ids;
    while (query.next()) {
        ids.append(query.value(0).toInt());
    }

    QSqlQuery tx;
    tx.exec("BEGIN TRANSACTION");
    QSqlQuery upd;
    upd.prepare("UPDATE queuesongs SET position = :position WHERE qsongid = :id");
    for (int i = 0; i < ids.size(); ++i) {
        upd.bindValue(":position", i);
        upd.bindValue(":id", ids.at(i));
        upd.exec();
    }
    tx.exec("COMMIT");
}

bool OpenKJEmbeddedApi::moveQueueSongByOffset(const int qsongId, const int offset)
{
    QSqlQuery find;
    find.prepare("SELECT singer, position FROM queuesongs WHERE qsongid = :id LIMIT 1");
    find.bindValue(":id", qsongId);
    if (!find.exec() || !find.next()) {
        return false;
    }

    const int singerId = find.value(0).toInt();
    const int oldPos = find.value(1).toInt();

    // Swapped with the nearest unplayed song rather than the row next door. Played
    // songs stay in the queue at their old positions, and nobody's phone shows them,
    // so stepping past one looked like the button did nothing.
    QSqlQuery neighbour;
    neighbour.prepare(offset < 0
            ? "SELECT qsongid, position FROM queuesongs WHERE singer = :singer AND played = 0 "
              "AND position < :pos ORDER BY position DESC LIMIT 1"
            : "SELECT qsongid, position FROM queuesongs WHERE singer = :singer AND played = 0 "
              "AND position > :pos ORDER BY position ASC LIMIT 1");
    neighbour.bindValue(":singer", singerId);
    neighbour.bindValue(":pos", oldPos);
    if (!neighbour.exec() || !neighbour.next()) {
        return false;
    }
    const int otherId = neighbour.value(0).toInt();
    const int newPos = neighbour.value(1).toInt();

    QSqlQuery tx;
    tx.exec("BEGIN TRANSACTION");
    QSqlQuery upd;
    upd.prepare("UPDATE queuesongs SET position = :pos WHERE qsongid = :id");
    upd.bindValue(":pos", newPos);
    upd.bindValue(":id", qsongId);
    bool ok = upd.exec();
    upd.bindValue(":pos", oldPos);
    upd.bindValue(":id", otherId);
    ok = ok && upd.exec();
    tx.exec(ok ? "COMMIT" : "ROLLBACK");

    if (ok) {
        syncQueueModel(singerId);
    }
    return ok;
}

bool OpenKJEmbeddedApi::setQueueSongKey(const int qsongId, const int keyChange)
{
    // Through the model rather than raw SQL: it writes the row and, when that singer
    // is loaded, the in-memory copy that commitChanges() would otherwise write back
    // over it. No reload - this runs on every mid-song key nudge, and a reload would
    // drop the KJ's selection in the queue view each time.
    m_queueModel.setKey(qsongId, std::clamp(keyChange, -12, 12));
    return true;
}

int OpenKJEmbeddedApi::currentSingerId() const
{
    return m_settings.currentRotationPosition();
}

int OpenKJEmbeddedApi::nextSingerId(const int direction) const
{
    const int count = static_cast<int>(m_rotationModel.singerCount());
    if (count == 0) {
        return -1;
    }

    // With nobody current, "next" is the top of the rotation and "previous" the bottom.
    const auto &current = m_rotationModel.getSinger(m_rotationModel.currentSinger());
    const int from = current.isValid() ? current.position : (direction > 0 ? -1 : 0);
    const int to = ((from + direction) % count + count) % count;
    return m_rotationModel.getSingerAtPosition(to).id;
}

QJsonObject OpenKJEmbeddedApi::buildQueueResponse()
{
    QJsonObject queue = commandGetRequests();
    queue.insert("ok", true);
    queue.insert("queueLocked", !isAccepting());
    return queue;
}

QJsonObject OpenKJEmbeddedApi::buildCapabilities() const
{
    return QJsonObject{
        {"ok", true},
        {"mode", m_settings.appModeName()},
        {"supportsRemoveOwnSong", true},
        {"supportsLocalUsers", true},
        {"supportsAdminAuth", true},
        {"supportsLocalMode", true},
        {"supportsFavorites", true},
        {"supportsUserHistory", true},
        {"supportsAwayToggle", true},
        // A guest submitRequest naming a registered singer is refused with
        // "requiresLogin": true rather than dropped into that singer's queue.
        // Clients should turn that into a sign-in prompt for the name they typed.
        {"claimedNamesRequireLogin", true},
        {"supportsReorderOwnQueue", true},
        // The singer at the mic can end their own song early via
        // POST /local/request/skip. Only offer the control while
        // now_playing.is_playing is true and now_playing is theirs.
        {"supportsSelfSkip", true},
        {"supportsEventStream", true},
        {"eventStreamPath", "/local/events"},
        // Append ?deltas=1 to the stream path to get "tick" frames - {serial, waits,
        // cheers}, waits keyed by request_id - in place of a full snapshot on the
        // ticks where only the countdowns moved. Apply them over the last "queue"
        // frame. Without the parameter every tick carries the whole snapshot, which
        // is what a client that ignores this keeps getting.
        {"supportsQueueDeltas", true},
        {"queueDeltaQueryParam", "deltas"},
        {"queueDeltaEventName", "tick"},
        {"supportsUpNextEvents", true},
        {"upNextEventName", "upnext"},
        // 0 when the KJ has turned the alerts off, so a client can hide the
        // notification opt-in rather than offer one that will never fire.
        {"upNextTurns", m_settings.embeddedApiUpNextTurns()},
        // Anyone in the room can POST /local/cheer - no account needed - and the
        // running tally comes back on the "cheer" event and in now_playing.cheers.
        {"supportsCheers", m_settings.cheersEnabled()},
        {"cheerEventName", "cheer"},
        // Gated on the fetcher actually working, not just on the setting, so a broken
        // or missing yt-dlp takes the feature off the phones instead of leaving a
        // search box whose every result fails to queue. Clients search YouTube
        // themselves and POST the result to /local/request/youtube; batch-check
        // youtubeCachedCheckPath to badge results that are already downloaded.
        {"supportsYoutubeRequests", m_settings.youtubeRequestsEnabled() && m_youtubeFetcher.isAvailable()},
        {"youtubeRequestPath", "/local/request/youtube"},
        {"youtubeCachedCheckPath", "/local/youtube/cached"},
        {"youtubeMaxDurationSecs", m_settings.youtubeMaxDurationSecs()},
        // When true, previously downloaded videos appear in the ordinary song search
        // and browse results carrying "source": "youtube". Badge them - they are
        // singers' own uploads rather than tracks the KJ vetted. Songs without the
        // key are library songs, exactly as before.
        {"youtubeCachedSongsSearchable", m_settings.youtubeCachedSearchable()},
        // Queue entries backed by a video carry media_state (ready|pending|fetching|
        // failed) and media_progress. The keys are absent on library songs.
        {"supportsQueueMediaState", true},
        {"cheerReactions", QJsonArray::fromStringList(cheerReactions())}
    };
}

QJsonObject OpenKJEmbeddedApi::buildEventSettings() const
{
    QSqlQuery query;
    query.exec("SELECT app_name, tagline FROM local_event_settings WHERE settings_id = 1");
    QString appName{"OpenKJ"};
    QString tagline;
    if (query.next()) {
        appName = query.value(0).toString().trimmed();
        tagline = query.value(1).toString().trimmed();
        if (appName.isEmpty()) {
            appName = "OpenKJ";
        }
    }

    return QJsonObject{{"ok", true}, {"appName", appName}, {"tagline", tagline}};
}

bool OpenKJEmbeddedApi::userOwnsRequest(const int requestId, const QString &normalizedUsername, QString *error) const
{
    const QString owner = requestOwner(requestId);
    if (!owner.isEmpty()) {
        if (owner != normalizedUsername) {
            *error = "You can only change your own songs";
            return false;
        }
        return true;
    }

    // No ownership record - song was likely added via the desktop app.
    // Fall back to verifying the queue entry belongs to this singer.
    QSqlQuery singerCheck;
    singerCheck.prepare(
        "SELECT rs.name FROM queuesongs qs "
        "INNER JOIN rotationsingers rs ON rs.singerid = qs.singer "
        "WHERE qs.qsongid = :id AND qs.played = 0");
    singerCheck.bindValue(":id", requestId);
    if (!singerCheck.exec() || !singerCheck.next()) {
        *error = "Song not found in queue";
        return false;
    }
    if (normalizeUsername(singerCheck.value(0).toString()) != normalizedUsername) {
        *error = "You can only change your own songs";
        return false;
    }
    return true;
}

QJsonObject OpenKJEmbeddedApi::moveOwnRequest(const QJsonObject &payload)
{
    QString normalized;
    if (!isValidUserSession(payload.value("token").toString().trimmed(), &normalized)) {
        return QJsonObject{{"ok", false}, {"error", "Authentication required"}};
    }

    // toVariant() so a JSON number is accepted as well as a string - toString() answers
    // an empty QString for {"entryId": 42}, which becomes 0 and is reported back as a
    // missing entryId. Every other numeric field on this surface reads the same way.
    const int requestId = payload.value("entryId").toVariant().toInt();
    if (requestId <= 0) {
        return QJsonObject{{"ok", false}, {"error", "Missing entryId"}};
    }

    const QString direction = payload.value("direction").toString().trimmed().toLower();
    if (direction != "up" && direction != "down") {
        return QJsonObject{{"ok", false}, {"error", "direction must be 'up' or 'down'"}};
    }

    QString ownershipError;
    if (!userOwnsRequest(requestId, normalized, &ownershipError)) {
        return QJsonObject{{"ok", false}, {"error", ownershipError}};
    }

    // Positions are per-singer, so this only ever reorders the user's own
    // queue - it can't change their place in the rotation.
    if (!moveQueueSongByOffset(requestId, direction == "up" ? -1 : 1)) {
        return QJsonObject{{"ok", false}, {"error", "Could not move that song"}};
    }

    nextSerial();
    return QJsonObject{{"ok", true}};
}

QJsonObject OpenKJEmbeddedApi::setOwnAway(const QJsonObject &payload)
{
    QString normalized;
    QString username;
    if (!isValidUserSession(payload.value("token").toString().trimmed(), &normalized, &username)) {
        return QJsonObject{{"ok", false}, {"error", "Authentication required"}};
    }

    if (!m_rotationModel.singerExists(username)) {
        return QJsonObject{{"ok", false}, {"error", "You are not in the rotation"}};
    }

    const bool away = payload.value("away").toBool();
    m_rotationModel.singerSetPaused(m_rotationModel.getSingerByName(username).id, away);
    nextSerial();
    return QJsonObject{{"ok", true}, {"away", away}};
}

void OpenKJEmbeddedApi::setLivePitch(const int semitones)
{
    m_livePitch = std::clamp(semitones, -12, 12);
}

// A key the KJ dials in on the desktop spinbox is as much the singer's key as one
// they set from their phone, but until now only the phone path wrote it down: the
// spinbox retunes the pipeline without going near the database, so the adjustment
// died with the song. MainWindow decides when to call this, because only it can
// tell a deliberate mid-song change from the setPitchShift() that fires on every
// song load - saving that one would overwrite a singer's stored key with whatever
// the track happened to load at.
void OpenKJEmbeddedApi::commitLivePitch(const int semitones)
{
    // Nothing here is meaningful outside a running Local Mode show, and the
    // local_* tables are only guaranteed to exist once start() has run.
    if (!m_server.isListening()) {
        return;
    }

    const int key = std::clamp(semitones, -12, 12);
    m_livePitch = key;

    QString singerName;
    int songId = -1;
    const int qsongId = nowPlayingQueueSongId(&singerName, &songId);
    if (qsongId < 0 || songId <= 0) {
        return;
    }

    setQueueSongKey(qsongId, key);

    // Whoever owns the request, falling back to the rotation name for songs the KJ
    // queued on the singer's behalf - the same resolution the phone path uses.
    const QString owner = requestOwner(qsongId);
    const QString normalized = owner.isEmpty() ? normalizeUsername(singerName) : owner;

    // Walk-ins the KJ typed straight into the rotation have no account to remember
    // anything against, and inventing a row for them would collide with a real
    // singer who later registers that name.
    QSqlQuery isUser;
    isUser.prepare("SELECT 1 FROM local_users WHERE username_normalized = :username");
    isUser.bindValue(":username", normalized);
    if (isUser.exec() && isUser.next()) {
        rememberUserSongKey(normalized, songId, key);
    }

    nextSerial();
    // now_playing.key_change reports the live pipeline value, and nothing else
    // schedules a push when the pipeline retunes - without this the singer's phone
    // lags by up to the 20 s refresh before it shows where the KJ just put them.
    scheduleSseBroadcast();
}

int OpenKJEmbeddedApi::nowPlayingQueueSongId(QString *singerName, int *songId) const
{
    const int singerId = currentSingerId();
    if (singerId < 0) {
        return -1;
    }

    QSqlQuery query;
    query.prepare(
        "SELECT qs.qsongid, rs.name, qs.song "
        "FROM queuesongs qs "
        "INNER JOIN rotationsingers rs ON rs.singerid = qs.singer "
        "WHERE qs.singer = :singerId AND qs.played = 1 "
        "ORDER BY qs.position DESC LIMIT 1");
    query.bindValue(":singerId", singerId);
    if (!query.exec() || !query.next()) {
        return -1;
    }
    if (singerName) {
        *singerName = query.value(1).toString();
    }
    if (songId) {
        *songId = query.value(2).toInt();
    }
    return query.value(0).toInt();
}

int OpenKJEmbeddedApi::callerNowPlayingQueueSongId(const QString &normalizedUsername,
                                                   int *songId,
                                                   QString *error) const
{
    // Between songs the rotation has not moved on yet, so the ownership check below
    // would still name the last singer as the one at the mic. Without this guard a
    // request landing in that gap would act on the track the KJ has just started for
    // somebody else.
    if (!m_karaokePlaying) {
        *error = "Nothing is playing";
        return -1;
    }

    QString singerName;
    const int qsongId = nowPlayingQueueSongId(&singerName, songId);
    if (qsongId <= 0) {
        *error = "Nothing is playing";
        return -1;
    }

    // The now-playing row has played = 1, so userOwnsRequest() cannot vet it. Same
    // two-step check it makes: ownership record first, singer name as the fallback
    // for songs the KJ queued on this singer's behalf.
    const QString owner = requestOwner(qsongId);
    const bool isOwner = owner.isEmpty() ? normalizeUsername(singerName) == normalizedUsername
                                         : owner == normalizedUsername;
    if (!isOwner) {
        *error = "You are not the one singing right now";
        return -1;
    }

    return qsongId;
}

void OpenKJEmbeddedApi::rememberUserSongKey(const QString &normalizedUsername, const int songId, const int keyChange)
{
    if (songId <= 0) {
        return;
    }
    QSqlQuery query;
    query.prepare("INSERT INTO local_user_song_keys (username_normalized, song_id, key_change, updated_at) "
                  "VALUES (:username, :song_id, :key_change, :updated_at) "
                  "ON CONFLICT(username_normalized, song_id) DO UPDATE SET "
                  "key_change = excluded.key_change, updated_at = excluded.updated_at");
    query.bindValue(":username", normalizedUsername);
    query.bindValue(":song_id", songId);
    query.bindValue(":key_change", std::clamp(keyChange, -12, 12));
    query.bindValue(":updated_at", QDateTime::currentSecsSinceEpoch());
    query.exec();
}

int OpenKJEmbeddedApi::preferredUserSongKey(const QString &normalizedUsername, const int songId) const
{
    QSqlQuery query;
    query.prepare("SELECT key_change FROM local_user_song_keys "
                  "WHERE username_normalized = :username AND song_id = :song_id");
    query.bindValue(":username", normalizedUsername);
    query.bindValue(":song_id", songId);
    if (query.exec() && query.next()) {
        return std::clamp(query.value(0).toInt(), -12, 12);
    }
    return 0;
}

QJsonObject OpenKJEmbeddedApi::setOwnSongKey(const QJsonObject &payload)
{
    QString normalized;
    if (!isValidUserSession(payload.value("token").toString().trimmed(), &normalized)) {
        return QJsonObject{{"ok", false}, {"error", "Authentication required"}};
    }

    const QString direction = payload.value("direction").toString().trimmed().toLower();
    if (direction != "up" && direction != "down") {
        return QJsonObject{{"ok", false}, {"error", "direction must be 'up' or 'down'"}};
    }

    QString error;
    int songId = 0;
    const int qsongId = callerNowPlayingQueueSongId(normalized, &songId, &error);
    if (qsongId <= 0) {
        return QJsonObject{{"ok", false}, {"error", error}};
    }

    const int current = m_livePitch;
    const int updated = std::clamp(current + (direction == "up" ? 1 : -1), -12, 12);
    if (updated == current) {
        // Already at the stop. Still a success - the key is where they asked for it.
        return QJsonObject{{"ok", true}, {"key_change", updated}, {"at_limit", true}};
    }

    m_livePitch = updated;
    setQueueSongKey(qsongId, updated);
    rememberUserSongKey(normalized, songId, updated);
    emit pitchChangeRequested(updated);
    nextSerial();
    return QJsonObject{{"ok", true}, {"key_change", updated}, {"at_limit", false}};
}

QJsonObject OpenKJEmbeddedApi::skipOwnSong(const QJsonObject &payload)
{
    QString normalized;
    if (!isValidUserSession(payload.value("token").toString().trimmed(), &normalized)) {
        return QJsonObject{{"ok", false}, {"error", "Authentication required"}};
    }

    QString error;
    if (callerNowPlayingQueueSongId(normalized, nullptr, &error) <= 0) {
        return QJsonObject{{"ok", false}, {"error", error}};
    }

    // The queue entry is already played = 1 and the history row was written when the
    // song started, so there is nothing to record here - a song bailed out of halfway
    // still counts as their turn. All that is left is stopping the pipeline.
    emit songSkipRequested();
    nextSerial();
    return QJsonObject{{"ok", true}};
}

QJsonObject OpenKJEmbeddedApi::recordCheer(const QJsonObject &payload)
{
    if (!m_settings.cheersEnabled()) {
        return QJsonObject{{"ok", false}, {"error", "Cheers are turned off"}};
    }

    const QString reaction = payload.value("reaction").toString().trimmed().toLower();
    if (!cheerReactions().contains(reaction)) {
        return QJsonObject{{"ok", false}, {"error", "Unknown reaction"}};
    }

    // ok:false rather than a silent success, but flagged so a client can tell this
    // apart from a real rejection and swallow it - a dropped tap during an ovation
    // is not something to put an error toast in front of anyone for.
    if (cheerThrottled()) {
        return QJsonObject{{"ok", false}, {"throttled", true}, {"error", "Too many cheers, slow down"}};
    }

    ++m_cheerPending[reaction];
    ++m_cheerSongTotal;
    if (!m_cheerFlushTimer.isActive()) {
        m_cheerFlushTimer.start();
    }

    return QJsonObject{{"ok", true}, {"total", m_cheerSongTotal}};
}

bool OpenKJEmbeddedApi::cheerThrottled()
{
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    CheerBucket &bucket = m_cheerBuckets[m_currentClientKey];
    if (bucket.lastRefillMs == 0) {
        bucket.tokensMilli = kCheerBucketCapacityMilli;
    } else {
        const qint64 elapsed = now - bucket.lastRefillMs;
        bucket.tokensMilli = static_cast<int>(std::min<qint64>(
            kCheerBucketCapacityMilli,
            bucket.tokensMilli + (elapsed * kCheerRefillPerSecMilli) / 1000));
    }
    bucket.lastRefillMs = now;

    if (bucket.tokensMilli < 1000) {
        return true;
    }
    bucket.tokensMilli -= 1000;
    return false;
}

void OpenKJEmbeddedApi::flushCheers()
{
    if (m_cheerPending.isEmpty()) {
        return;
    }

    const QHash<QString, int> batch = m_cheerPending;
    m_cheerPending.clear();

    QJsonObject counts;
    for (auto it = batch.cbegin(); it != batch.cend(); ++it) {
        counts.insert(it.key(), it.value());
        emit cheerReceived(it.key(), it.value(), m_cheerSongTotal);
    }

    // Phones get the tally too, so a singer can see the room reacting even with the
    // screen behind them. Its own frame rather than a queue snapshot: nothing about
    // the rotation changed, and this fires far more often than the rotation does.
    if (m_sseClients.isEmpty()) {
        return;
    }
    ++m_sseEventId;
    const QByteArray data = QJsonDocument(QJsonObject{{"counts", counts}, {"total", m_cheerSongTotal}})
                                .toJson(QJsonDocument::Compact);
    const auto clients = m_sseClients;
    for (QTcpSocket *socket : clients) {
        writeSseFrame(socket, "cheer", data);
    }
}

void OpenKJEmbeddedApi::setKaraokePlaying(const bool playing)
{
    if (m_karaokePlaying == playing) {
        return;
    }
    m_karaokePlaying = playing;
    if (playing) {
        // A new performance starts on zero. Cheers that land in the gap after a song
        // ends still bank against the one that just finished, which is where the
        // applause was aimed.
        m_cheerSongTotal = 0;
    }
    // now_playing.is_playing is what gates the skip button on the phone, and a song
    // starting or ending does not necessarily touch the rotation - push the change
    // rather than let it wait out the 20 s refresh.
    scheduleSseBroadcast();
}

QJsonObject OpenKJEmbeddedApi::listUserFavorites(const QUrlQuery &query)
{
    QString normalized;
    if (!isValidUserSession(query.queryItemValue("token").trimmed(), &normalized)) {
        return QJsonObject{{"ok", false}, {"error", "Authentication required"}};
    }

    QSqlQuery select;
    select.prepare("SELECT ds.songid, ds.artist, ds.title, COALESCE(ds.duration, 0) "
                   "FROM local_user_favorites f "
                   "JOIN dbsongs ds ON ds.songid = f.song_id "
                   "WHERE f.username_normalized = :username "
                   "AND ds.discid != '!!DROPPED!!' AND ds.bad = 0 "
                   "ORDER BY ds.artist, ds.title");
    select.bindValue(":username", normalized);

    QJsonArray songs;
    if (select.exec()) {
        while (select.next()) {
            songs.append(QJsonObject{
                {"song_id", select.value(0).toInt()},
                {"artist", select.value(1).toString()},
                {"title", select.value(2).toString()},
                {"duration_seconds", std::max(1, select.value(3).toInt() / 1000)}
            });
        }
    }

    return QJsonObject{{"ok", true}, {"songs", songs}};
}

QJsonObject OpenKJEmbeddedApi::addUserFavorite(const QJsonObject &payload)
{
    QString normalized;
    if (!isValidUserSession(payload.value("token").toString().trimmed(), &normalized)) {
        return QJsonObject{{"ok", false}, {"error", "Authentication required"}};
    }

    const int songId = payload.value("songId").toInt();
    QSqlQuery exists;
    exists.prepare("SELECT songid FROM dbsongs WHERE songid = :song_id "
                   "AND discid != '!!DROPPED!!' AND bad = 0");
    exists.bindValue(":song_id", songId);
    if (!exists.exec() || !exists.next()) {
        return QJsonObject{{"ok", false}, {"error", "Unknown song"}};
    }

    QSqlQuery insert;
    insert.prepare("INSERT INTO local_user_favorites (username_normalized, song_id, created_at) "
                   "VALUES (:username, :song_id, strftime('%s','now')) "
                   "ON CONFLICT(username_normalized, song_id) DO NOTHING");
    insert.bindValue(":username", normalized);
    insert.bindValue(":song_id", songId);
    if (!insert.exec()) {
        return QJsonObject{{"ok", false}, {"error", insert.lastError().text()}};
    }

    return QJsonObject{{"ok", true}};
}

QJsonObject OpenKJEmbeddedApi::removeUserFavorite(const QJsonObject &payload)
{
    QString normalized;
    if (!isValidUserSession(payload.value("token").toString().trimmed(), &normalized)) {
        return QJsonObject{{"ok", false}, {"error", "Authentication required"}};
    }

    QSqlQuery remove;
    remove.prepare("DELETE FROM local_user_favorites WHERE username_normalized = :username AND song_id = :song_id");
    remove.bindValue(":username", normalized);
    remove.bindValue(":song_id", payload.value("songId").toInt());
    if (!remove.exec()) {
        return QJsonObject{{"ok", false}, {"error", remove.lastError().text()}};
    }

    return QJsonObject{{"ok", true}};
}

QJsonObject OpenKJEmbeddedApi::listUserHistory(const QUrlQuery &query)
{
    QString normalized;
    if (!isValidUserSession(query.queryItemValue("token").trimmed(), &normalized)) {
        return QJsonObject{{"ok", false}, {"error", "Authentication required"}};
    }

    const int limit = limitParam(query, 100, 500);

    // A local user's rotation singer name is their username (see
    // requestSongFromLocalUser), which is how history rows tie back to them.
    // The join to dbsongs is what makes a past song re-requestable; it can miss
    // if the file has since left the library, hence the availability flag.
    QSqlQuery select;
    select.prepare("SELECT COALESCE(ds.songid, 0), hs.artist, hs.title, hs.plays, hs.lastplay, "
                   "COALESCE(ds.duration, 0) "
                   "FROM historySongs hs "
                   "JOIN historySingers hsing ON hsing.id = hs.historySinger "
                   "LEFT JOIN dbsongs ds ON ds.path = hs.filepath "
                   "AND ds.discid != '!!DROPPED!!' AND ds.bad = 0 "
                   "WHERE hsing.id = :singer "
                   "ORDER BY hs.lastplay DESC LIMIT :limit");
    select.bindValue(":singer", historySingerIdFor(normalized));
    select.bindValue(":limit", limit);

    QJsonArray songs;
    if (select.exec()) {
        while (select.next()) {
            const int songId = select.value(0).toInt();
            songs.append(QJsonObject{
                {"song_id", songId},
                {"artist", select.value(1).toString()},
                {"title", select.value(2).toString()},
                {"plays", select.value(3).toInt()},
                {"last_played", select.value(4).toDateTime().toString(Qt::ISODate)},
                {"duration_seconds", std::max(1, select.value(5).toInt() / 1000)},
                {"available", songId > 0}
            });
        }
    }

    return QJsonObject{{"ok", true}, {"songs", songs}};
}

bool OpenKJEmbeddedApi::ensureLocalModeSchema()
{
    QSqlQuery query;
    const QStringList statements{
        "CREATE TABLE IF NOT EXISTS local_users ("
        "username_normalized TEXT PRIMARY KEY,"
        "username TEXT NOT NULL,"
        "password_hash BLOB NOT NULL,"
        "password_salt BLOB,"
        // Defaults describe a pre-PBKDF2 row, which is exactly what an existing
        // table's rows are once the ALTER below backfills them.
        "password_algo TEXT NOT NULL DEFAULT 'sha256',"
        "password_iterations INTEGER NOT NULL DEFAULT 0,"
        "created_at TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP)",
        "CREATE TABLE IF NOT EXISTS local_user_sessions ("
        "token TEXT PRIMARY KEY,"
        "username_normalized TEXT NOT NULL,"
        "expires_at INTEGER NOT NULL,"
        "FOREIGN KEY(username_normalized) REFERENCES local_users(username_normalized) ON DELETE CASCADE)",
        "CREATE TABLE IF NOT EXISTS local_admin_sessions ("
        "token TEXT PRIMARY KEY,"
        "expires_at INTEGER NOT NULL)",
        "CREATE TABLE IF NOT EXISTS local_request_owners ("
        "request_id INTEGER PRIMARY KEY,"
        "username_normalized TEXT NOT NULL,"
        "FOREIGN KEY(username_normalized) REFERENCES local_users(username_normalized) ON DELETE CASCADE)",
        "CREATE TABLE IF NOT EXISTS local_event_settings ("
        "settings_id INTEGER PRIMARY KEY CHECK(settings_id = 1),"
        "app_name TEXT NOT NULL DEFAULT 'OpenKJ',"
        "tagline TEXT NOT NULL DEFAULT '')",
        "CREATE TABLE IF NOT EXISTS local_user_favorites ("
        "username_normalized TEXT NOT NULL,"
        "song_id INTEGER NOT NULL,"
        "created_at INTEGER NOT NULL,"
        "PRIMARY KEY (username_normalized, song_id),"
        "FOREIGN KEY(username_normalized) REFERENCES local_users(username_normalized) ON DELETE CASCADE)",
        // The local-user counterpart of regularSongs.keychg: the key a singer last
        // settled on for a song, replayed the next time they request it.
        "CREATE TABLE IF NOT EXISTS local_user_song_keys ("
        "username_normalized TEXT NOT NULL,"
        "song_id INTEGER NOT NULL,"
        "key_change INTEGER NOT NULL,"
        "updated_at INTEGER NOT NULL,"
        "PRIMARY KEY (username_normalized, song_id),"
        "FOREIGN KEY(username_normalized) REFERENCES local_users(username_normalized) ON DELETE CASCADE)"
    };

    for (const auto &statement : statements) {
        if (!query.exec(statement)) {
            return false;
        }
    }

    // Tables created before the PBKDF2 switch are missing the three columns the new
    // scheme needs. This file manages its own schema rather than going through the
    // PRAGMA user_version migrations in dbInit(), so the upgrade is done by hand.
    QSet<QString> localUserColumns;
    QSqlQuery columns;
    if (columns.exec("PRAGMA table_info(local_users)")) {
        while (columns.next()) {
            localUserColumns.insert(columns.value(1).toString());
        }
    }
    const QList<QPair<QString, QString>> passwordColumns{
        {"password_salt", "BLOB"},
        {"password_algo", "TEXT NOT NULL DEFAULT 'sha256'"},
        {"password_iterations", "INTEGER NOT NULL DEFAULT 0"}
    };
    for (const auto &[name, definition] : passwordColumns) {
        if (!localUserColumns.contains(name)) {
            query.exec(QString("ALTER TABLE local_users ADD COLUMN %1 %2").arg(name, definition));
        }
    }

    query.exec("INSERT OR IGNORE INTO local_event_settings (settings_id, app_name, tagline) VALUES (1, 'OpenKJ', '')");
    query.exec("DELETE FROM local_user_sessions WHERE expires_at <= strftime('%s','now')");
    query.exec("DELETE FROM local_admin_sessions WHERE expires_at <= strftime('%s','now')");
    return true;
}

bool OpenKJEmbeddedApi::loginThrottled(int *retryAfterSecs)
{
    const auto entry = m_loginThrottle.constFind(m_currentClientKey);
    if (entry == m_loginThrottle.constEnd()) {
        return false;
    }
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (now >= entry->lockedUntilMs) {
        return false;
    }
    if (retryAfterSecs) {
        *retryAfterSecs = static_cast<int>((entry->lockedUntilMs - now + 999) / 1000);
    }
    return true;
}

void OpenKJEmbeddedApi::noteLoginFailure()
{
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    auto &entry = m_loginThrottle[m_currentClientKey];

    // Failures only count as a run if they land close together, so a singer who
    // fumbles their password once a week never accumulates a lockout.
    if (entry.windowStartMs == 0 || now - entry.windowStartMs >= kLoginFailureWindowMs) {
        entry.windowStartMs = now;
        entry.failures = 0;
    }
    if (++entry.failures >= kLoginFailureLimit) {
        entry.lockedUntilMs = now + kLoginLockoutMs;
        entry.failures = 0;
        entry.windowStartMs = now;
    }
}

void OpenKJEmbeddedApi::clearLoginFailures()
{
    m_loginThrottle.remove(m_currentClientKey);
}

QString OpenKJEmbeddedApi::normalizeUsername(const QString &username)
{
    return username.trimmed().toLower();
}

QByteArray OpenKJEmbeddedApi::legacyHashPassword(const QString &password)
{
    return QCryptographicHash::hash(password.trimmed().toUtf8(), QCryptographicHash::Sha256);
}

QByteArray OpenKJEmbeddedApi::derivePassword(const QString &password, const QByteArray &salt, const int iterations)
{
    // Trimmed to match the legacy scheme, so an upgraded account keeps accepting
    // the password its owner has been typing all along.
    return QPasswordDigestor::deriveKeyPbkdf2(QCryptographicHash::Sha256,
                                              password.trimmed().toUtf8(),
                                              salt,
                                              iterations,
                                              kPbkdf2KeyBytes);
}

QByteArray OpenKJEmbeddedApi::randomSalt()
{
    static_assert(kSaltBytes % sizeof(quint32) == 0, "Salt must be a whole number of 32-bit words");
    // system() rather than global(): this seeds a credential, so it needs the OS
    // CSPRNG and not the shared deterministic-seedable generator.
    quint32 words[kSaltBytes / sizeof(quint32)];
    QRandomGenerator::system()->fillRange(words);
    return QByteArray(reinterpret_cast<const char *>(words), kSaltBytes);
}

// Compares in time independent of where the first difference falls. Overkill for a
// LAN, but the alternative is leaking hash bytes to anything that can time us.
bool OpenKJEmbeddedApi::constantTimeEquals(const QByteArray &a, const QByteArray &b)
{
    if (a.size() != b.size() || a.isEmpty()) {
        return false;
    }
    quint8 diff = 0;
    for (int i = 0; i < a.size(); ++i) {
        diff |= static_cast<quint8>(a.at(i)) ^ static_cast<quint8>(b.at(i));
    }
    return diff == 0;
}

bool OpenKJEmbeddedApi::verifyPassword(const QString &normalizedUsername, const QString &password)
{
    QSqlQuery query;
    query.prepare("SELECT password_hash, password_salt, password_algo, password_iterations "
                  "FROM local_users WHERE username_normalized = :username");
    query.bindValue(":username", normalizedUsername);
    if (!query.exec() || !query.next()) {
        return false;
    }

    const QByteArray stored = query.value(0).toByteArray();
    const QByteArray salt = query.value(1).toByteArray();
    const QString algo = query.value(2).toString();
    const int iterations = query.value(3).toInt();

    if (algo == QLatin1String("pbkdf2-sha256") && !salt.isEmpty() && iterations > 0) {
        return constantTimeEquals(stored, derivePassword(password, salt, iterations));
    }

    // Legacy row. Verify the old way, then immediately re-store under the current
    // scheme; after one login per user no unsalted hash is left in the database.
    if (!constantTimeEquals(stored, legacyHashPassword(password))) {
        return false;
    }
    storePassword(normalizedUsername, password);
    return true;
}

bool OpenKJEmbeddedApi::storePassword(const QString &normalizedUsername, const QString &password)
{
    const QByteArray salt = randomSalt();
    QSqlQuery update;
    update.prepare("UPDATE local_users SET password_hash = :hash, password_salt = :salt, "
                   "password_algo = 'pbkdf2-sha256', password_iterations = :iterations "
                   "WHERE username_normalized = :username");
    update.bindValue(":hash", derivePassword(password, salt, kPbkdf2Iterations));
    update.bindValue(":salt", salt);
    update.bindValue(":iterations", kPbkdf2Iterations);
    update.bindValue(":username", normalizedUsername);
    return update.exec();
}

QString OpenKJEmbeddedApi::createUserSession(const QString &normalizedUsername)
{
    const QString token = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const qint64 expiresAt = QDateTime::currentSecsSinceEpoch() + kUserSessionTtlSecs;
    QSqlQuery query;
    query.prepare("INSERT INTO local_user_sessions (token, username_normalized, expires_at) VALUES (:token, :username, :expires_at)");
    query.bindValue(":token", token);
    query.bindValue(":username", normalizedUsername);
    query.bindValue(":expires_at", expiresAt);
    query.exec();
    return token;
}

QString OpenKJEmbeddedApi::createAdminSession()
{
    const QString token = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const qint64 expiresAt = QDateTime::currentSecsSinceEpoch() + kAdminSessionTtlSecs;
    QSqlQuery query;
    query.prepare("INSERT INTO local_admin_sessions (token, expires_at) VALUES (:token, :expires_at)");
    query.bindValue(":token", token);
    query.bindValue(":expires_at", expiresAt);
    query.exec();
    return token;
}

bool OpenKJEmbeddedApi::isValidUserSession(const QString &token, QString *normalizedUsername, QString *username)
{
    if (token.trimmed().isEmpty()) {
        return false;
    }

    const QString trimmed = token.trimmed();
    const qint64 now = QDateTime::currentSecsSinceEpoch();

    QSqlQuery query;
    query.prepare("SELECT u.username_normalized, u.username, s.expires_at "
                  "FROM local_user_sessions s "
                  "JOIN local_users u ON u.username_normalized = s.username_normalized "
                  "WHERE s.token = :token AND s.expires_at > :now");
    query.bindValue(":token", trimmed);
    query.bindValue(":now", now);
    if (!query.exec() || !query.next()) {
        return false;
    }

    if (normalizedUsername) {
        *normalizedUsername = query.value(0).toString();
    }
    if (username) {
        *username = query.value(1).toString();
    }

    // Slide the expiry forward. Throttled rather than written every time: the read
    // above is what every authenticated request already pays for, and turning it
    // into a read plus a write would put an UPDATE on the main thread behind every
    // key nudge and every poll.
    const qint64 fullExpiry = now + kUserSessionTtlSecs;
    if (fullExpiry - query.value(2).toLongLong() >= kUserSessionRefreshAfterSecs) {
        QSqlQuery slide;
        slide.prepare("UPDATE local_user_sessions SET expires_at = :expires_at WHERE token = :token");
        slide.bindValue(":expires_at", fullExpiry);
        slide.bindValue(":token", trimmed);
        slide.exec();
    }

    return true;
}

bool OpenKJEmbeddedApi::isValidAdminSession(const QString &token)
{
    if (token.trimmed().isEmpty()) {
        return false;
    }

    QSqlQuery query;
    query.prepare("SELECT token FROM local_admin_sessions WHERE token = :token AND expires_at > :now");
    query.bindValue(":token", token.trimmed());
    query.bindValue(":now", QDateTime::currentSecsSinceEpoch());
    return query.exec() && query.next();
}

QJsonObject OpenKJEmbeddedApi::registerLocalUser(const QJsonObject &payload)
{
    ensureLocalModeSchema();
    const QString username = payload.value("username").toString().trimmed();
    const QString password = payload.value("password").toString();
    const QString normalized = normalizeUsername(username);

    if (username.size() < 2 || username.size() > 24 || password.size() < 4) {
        return QJsonObject{{"ok", false}, {"error", "Username or password does not meet requirements"}};
    }

    QSqlQuery exists;
    exists.prepare("SELECT username_normalized FROM local_users WHERE username_normalized = :username");
    exists.bindValue(":username", normalized);
    if (exists.exec() && exists.next()) {
        return QJsonObject{{"ok", false}, {"error", "Username is already registered"}};
    }

    const QByteArray salt = randomSalt();
    QSqlQuery insert;
    insert.prepare("INSERT INTO local_users (username_normalized, username, password_hash, "
                   "password_salt, password_algo, password_iterations) "
                   "VALUES (:username_normalized, :username, :password_hash, "
                   ":password_salt, 'pbkdf2-sha256', :password_iterations)");
    insert.bindValue(":username_normalized", normalized);
    insert.bindValue(":username", username);
    insert.bindValue(":password_hash", derivePassword(password, salt, kPbkdf2Iterations));
    insert.bindValue(":password_salt", salt);
    insert.bindValue(":password_iterations", kPbkdf2Iterations);
    if (!insert.exec()) {
        return QJsonObject{{"ok", false}, {"error", insert.lastError().text()}};
    }

    return QJsonObject{{"ok", true}, {"username", username}, {"token", createUserSession(normalized)}};
}

QJsonObject OpenKJEmbeddedApi::loginLocalUser(const QJsonObject &payload)
{
    ensureLocalModeSchema();
    int retryAfter = 0;
    if (loginThrottled(&retryAfter)) {
        return QJsonObject{{"ok", false},
                           {"error", QString("Too many failed attempts. Try again in %1 seconds.").arg(retryAfter)},
                           {"retryAfter", retryAfter}};
    }

    const QString username = payload.value("username").toString().trimmed();
    const QString password = payload.value("password").toString();
    const QString normalized = normalizeUsername(username);

    QSqlQuery query;
    query.prepare("SELECT username FROM local_users WHERE username_normalized = :username");
    query.bindValue(":username", normalized);
    const bool userExists = query.exec() && query.next();
    if (!userExists || !verifyPassword(normalized, password)) {
        noteLoginFailure();
        return QJsonObject{{"ok", false}, {"error", "Invalid username or password"}};
    }

    clearLoginFailures();
    return QJsonObject{{"ok", true}, {"username", query.value(0).toString()}, {"token", createUserSession(normalized)}};
}

QJsonObject OpenKJEmbeddedApi::logoutLocalUser(const QJsonObject &payload)
{
    return QJsonObject{{"ok", removeUserSessionToken(payload.value("token").toString().trimmed())}};
}

QJsonObject OpenKJEmbeddedApi::currentLocalUser(const QUrlQuery &query)
{
    QString normalized;
    QString username;
    const bool authenticated = isValidUserSession(query.queryItemValue("token"), &normalized, &username);
    Q_UNUSED(normalized)
    const bool inRotation = authenticated && m_rotationModel.singerExists(username);
    return QJsonObject{
        {"ok", true},
        {"authenticated", authenticated},
        {"username", authenticated ? username : QString()},
        {"inRotation", inRotation},
        {"away", inRotation && m_rotationModel.getSingerByName(username).paused}
    };
}

QJsonObject OpenKJEmbeddedApi::updateLocalUsername(const QJsonObject &payload)
{
    QString currentNormalized;
    QString currentUsername;
    if (!isValidUserSession(payload.value("token").toString().trimmed(), &currentNormalized, &currentUsername)) {
        return QJsonObject{{"ok", false}, {"error", "Authentication required"}};
    }

    const QString nextUsername = payload.value("username").toString().trimmed();
    const QString nextNormalized = normalizeUsername(nextUsername);
    if (nextUsername.size() < 2 || nextUsername.size() > 24) {
        return QJsonObject{{"ok", false}, {"error", "Invalid username"}};
    }

    QSqlQuery exists;
    exists.prepare("SELECT username_normalized FROM local_users WHERE username_normalized = :username");
    exists.bindValue(":username", nextNormalized);
    if (exists.exec() && exists.next() && exists.value(0).toString() != currentNormalized) {
        return QJsonObject{{"ok", false}, {"error", "Username is already registered"}};
    }

    // Everything this singer can do from their phone - away, self-skip, key nudges -
    // finds their rotation row by username, so the row has to follow the rename. If
    // somebody else is already sitting in the rotation under the new name it can't,
    // and renaming anyway would leave them holding a name that matches nothing.
    const bool inRotation = m_rotationModel.singerExists(currentUsername);
    if (nextNormalized != currentNormalized && m_rotationModel.singerExists(nextUsername)) {
        return QJsonObject{{"ok", false}, {"error", "A singer by that name is already in the rotation"}};
    }

    if (!migrateLocalUserRows(currentNormalized, nextUsername)) {
        return QJsonObject{{"ok", false}, {"error", "Could not update username"}};
    }

    if (inRotation) {
        const auto &singer = m_rotationModel.getSingerByName(currentUsername);
        if (singer.id != -1)
            m_rotationModel.singerSetName(singer.id, nextUsername);
    }

    return QJsonObject{{"ok", true}, {"username", nextUsername}};
}

bool OpenKJEmbeddedApi::migrateLocalUserRows(const QString &currentNormalized, const QString &nextUsername)
{
    const QString nextNormalized = normalizeUsername(nextUsername);

    QSqlQuery tx;
    tx.exec("BEGIN TRANSACTION");
    QSqlQuery updateUser;
    updateUser.prepare("UPDATE local_users SET username_normalized = :next_normalized, username = :username "
                       "WHERE username_normalized = :current_normalized");
    updateUser.bindValue(":next_normalized", nextNormalized);
    updateUser.bindValue(":username", nextUsername);
    updateUser.bindValue(":current_normalized", currentNormalized);
    const bool userOk = updateUser.exec();

    QSqlQuery updateSessions;
    updateSessions.prepare("UPDATE local_user_sessions SET username_normalized = :next_normalized "
                           "WHERE username_normalized = :current_normalized");
    updateSessions.bindValue(":next_normalized", nextNormalized);
    updateSessions.bindValue(":current_normalized", currentNormalized);
    const bool sessionsOk = updateSessions.exec();

    QSqlQuery updateRequests;
    updateRequests.prepare("UPDATE local_request_owners SET username_normalized = :next_normalized "
                           "WHERE username_normalized = :current_normalized");
    updateRequests.bindValue(":next_normalized", nextNormalized);
    updateRequests.bindValue(":current_normalized", currentNormalized);
    const bool requestsOk = updateRequests.exec();

    // OR REPLACE on both of these: they are keyed on (username_normalized, song_id),
    // and the ON DELETE CASCADE in their schema never fires because nothing turns on
    // PRAGMA foreign_keys - so rows orphaned by an earlier rename can still be
    // sitting under the name being moved into. Without it the primary key collides,
    // allOk goes false, and the singer is told the rename failed for no visible
    // reason. Dropping the orphan is the right resolution: the live user's own
    // preferences win.
    QSqlQuery updateFavorites;
    updateFavorites.prepare("UPDATE OR REPLACE local_user_favorites SET username_normalized = :next_normalized "
                            "WHERE username_normalized = :current_normalized");
    updateFavorites.bindValue(":next_normalized", nextNormalized);
    updateFavorites.bindValue(":current_normalized", currentNormalized);
    const bool favoritesOk = updateFavorites.exec();

    QSqlQuery updateSongKeys;
    updateSongKeys.prepare("UPDATE OR REPLACE local_user_song_keys SET username_normalized = :next_normalized "
                           "WHERE username_normalized = :current_normalized");
    updateSongKeys.bindValue(":next_normalized", nextNormalized);
    updateSongKeys.bindValue(":current_normalized", currentNormalized);
    const bool songKeysOk = updateSongKeys.exec();

    // Sung-song history is keyed by rotation singer name, which for a local
    // user is their username. Carry it across so a rename doesn't orphan it.
    // historySingers.name is UNIQUE, so only do this when the new name isn't
    // already taken - merging two singers' history is not something to do
    // silently behind a profile edit.
    if (historySingerIdFor(nextNormalized) < 0) {
        QSqlQuery renameHistorySinger;
        renameHistorySinger.prepare("UPDATE historySingers SET name = :next WHERE id = :id");
        renameHistorySinger.bindValue(":next", nextUsername);
        renameHistorySinger.bindValue(":id", historySingerIdFor(currentNormalized));
        renameHistorySinger.exec();
    }

    const bool allOk = userOk && sessionsOk && requestsOk && favoritesOk && songKeysOk;
    tx.exec(allOk ? "COMMIT" : "ROLLBACK");
    return allOk;
}

// Matched in C++ rather than with SQLite's lower(), which only folds ASCII: usernames
// are normalized with QString::toLower(), so "Élise" never matched "élise" and her
// history came back empty.
int OpenKJEmbeddedApi::historySingerIdFor(const QString &normalizedUsername)
{
    QSqlQuery query;
    if (!query.exec("SELECT id, name FROM historySingers")) {
        return -1;
    }
    while (query.next()) {
        if (normalizeUsername(query.value(1).toString()) == normalizedUsername) {
            return query.value(0).toInt();
        }
    }
    return -1;
}

bool OpenKJEmbeddedApi::localUserExists(const QString &username) const
{
    QSqlQuery query;
    query.prepare("SELECT 1 FROM local_users WHERE username_normalized = :username");
    query.bindValue(":username", normalizeUsername(username));
    // A failed exec means the Local Mode tables were never created on this install,
    // which is just a longer way of saying there is no such account.
    return query.exec() && query.next();
}

bool OpenKJEmbeddedApi::renameLocalUser(const QString &currentUsername, const QString &nextUsername, QString *error)
{
    const QString currentNormalized = normalizeUsername(currentUsername);
    const QString nextNormalized = normalizeUsername(nextUsername);

    if (!localUserExists(currentUsername))
        return true;

    if (nextNormalized != currentNormalized && localUserExists(nextUsername)) {
        if (error)
            *error = QString("A singer account named %1 is already registered.").arg(nextUsername);
        return false;
    }

    // The account has to end up on the same name as the singer's rotation entry, so
    // moving it onto a name somebody else already occupies in the rotation is exactly
    // the split this is here to prevent.
    if (nextNormalized != currentNormalized && m_rotationModel.singerExists(nextUsername)) {
        if (error)
            *error = QString("Another singer named %1 is already in the rotation.").arg(nextUsername);
        return false;
    }

    if (!migrateLocalUserRows(currentNormalized, nextUsername)) {
        if (error)
            *error = "The singer's account could not be updated.";
        return false;
    }

    return true;
}

bool OpenKJEmbeddedApi::resetLocalUserPassword(const QString &username, const QString &newPassword, QString *error)
{
    if (!localUserExists(username)) {
        if (error)
            *error = QString("%1 doesn't have a singer account.").arg(username);
        return false;
    }

    // The same floor registerLocalUser() applies, so a reset can't land on a password
    // the singer would not have been allowed to choose.
    if (newPassword.size() < 4) {
        if (error)
            *error = "The new password must be at least 4 characters.";
        return false;
    }

    const QString normalized = normalizeUsername(username);
    if (!storePassword(normalized, newPassword)) {
        if (error)
            *error = "The singer's account could not be updated.";
        return false;
    }

    // A reset ends the sessions it replaces. The usual reason for one is that the
    // singer has lost the account - a new phone, a cleared browser - and whatever
    // still holds a token in that situation is not them. It also means the KJ can
    // actually revoke access, which is otherwise impossible now that a session
    // slides forward indefinitely.
    QSqlQuery sessions;
    sessions.prepare("DELETE FROM local_user_sessions WHERE username_normalized = :username");
    sessions.bindValue(":username", normalized);
    sessions.exec();

    return true;
}

QJsonObject OpenKJEmbeddedApi::updateLocalPassword(const QJsonObject &payload)
{
    QString currentNormalized;
    QString currentUsername;
    if (!isValidUserSession(payload.value("token").toString().trimmed(), &currentNormalized, &currentUsername)) {
        return QJsonObject{{"ok", false}, {"error", "Authentication required"}};
    }

    int retryAfter = 0;
    if (loginThrottled(&retryAfter)) {
        return QJsonObject{{"ok", false},
                           {"error", QString("Too many failed attempts. Try again in %1 seconds.").arg(retryAfter)},
                           {"retryAfter", retryAfter}};
    }

    if (!verifyPassword(currentNormalized, payload.value("currentPassword").toString())) {
        noteLoginFailure();
        return QJsonObject{{"ok", false}, {"error", "Current password is incorrect"}};
    }
    clearLoginFailures();

    const QString nextPassword = payload.value("newPassword").toString();
    if (nextPassword.size() < 4) {
        return QJsonObject{{"ok", false}, {"error", "New password is too short"}};
    }

    return QJsonObject{{"ok", storePassword(currentNormalized, nextPassword)}};
}

QJsonObject OpenKJEmbeddedApi::loginAdmin(const QJsonObject &payload)
{
    int retryAfter = 0;
    if (loginThrottled(&retryAfter)) {
        return QJsonObject{{"ok", false},
                           {"error", QString("Too many failed attempts. Try again in %1 seconds.").arg(retryAfter)},
                           {"retryAfter", retryAfter}};
    }

    const QString password = payload.value("password").toString();
    if (!m_settings.chkPassword(password)) {
        noteLoginFailure();
        return QJsonObject{{"ok", false}, {"error", "Invalid admin password"}};
    }

    clearLoginFailures();
    return QJsonObject{{"ok", true}, {"token", createAdminSession()}};
}

QJsonObject OpenKJEmbeddedApi::logoutAdmin(const QJsonObject &payload)
{
    return QJsonObject{{"ok", removeAdminSessionToken(payload.value("token").toString().trimmed())}};
}

QJsonObject OpenKJEmbeddedApi::currentAdmin(const QUrlQuery &query)
{
    const bool authenticated = isValidAdminSession(query.queryItemValue("token"));
    return QJsonObject{{"ok", true}, {"authenticated", authenticated}};
}

QJsonObject OpenKJEmbeddedApi::requestSongFromLocalUser(const QJsonObject &payload)
{
    QString normalized;
    QString username;
    if (!isValidUserSession(payload.value("token").toString().trimmed(), &normalized, &username)) {
        return QJsonObject{{"ok", false}, {"error", "Authentication required"}};
    }

    QJsonObject legacyPayload;
    legacyPayload.insert("songId", payload.value("songId"));
    legacyPayload.insert("singerName", username);
    // The session above is the proof that this caller is that singer, so the name
    // check inside passes them through to their own queue.
    const QJsonObject response = commandSubmitRequest(legacyPayload, normalized);
    if (response.value("error").toString() == "false" || response.value("success").toBool()) {
        QSqlQuery query;
        query.prepare("SELECT MAX(qsongid) FROM queuesongs qs "
                      "INNER JOIN rotationsingers rs ON rs.singerid = qs.singer "
                      "WHERE rs.name = :name AND qs.song = :song AND qs.played = 0");
        query.bindValue(":name", username);
        query.bindValue(":song", payload.value("songId").toInt());
        if (query.exec() && query.next()) {
            const int qsongId = query.value(0).toInt();
            recordRequestOwner(qsongId, normalized);
            // Replay the key this singer last settled on for this song, the way
            // regularSongs.keychg does for the KJ's regulars.
            const int preferredKey = preferredUserSongKey(normalized, payload.value("songId").toInt());
            if (preferredKey != 0) {
                setQueueSongKey(qsongId, preferredKey);
            }
        }
        return QJsonObject{{"ok", true}};
    }

    return QJsonObject{{"ok", false}, {"error", response.value("errorString").toString("Could not queue song")}};
}

QString OpenKJEmbeddedApi::catalogFilterSql() const
{
    static const QString base = QStringLiteral("discid != '!!DROPPED!!' AND bad = 0 ");
    if (!m_settings.youtubeCachedSearchable()) {
        return base + QStringLiteral("AND discid != '!!YOUTUBE!!' ");
    }
    return base + QStringLiteral(
            "AND (discid != '!!YOUTUBE!!' OR EXISTS (SELECT 1 FROM local_youtube_fetches yf "
            "WHERE yf.songid = dbsongs.songid AND yf.state = 'ready')) ");
}

int OpenKJEmbeddedApi::ensureYoutubeSongRow(const QString &videoId, const QString &artist, const QString &title,
                                            const int durationSeconds)
{
    const QString path = m_youtubeFetcher.cachePathFor(videoId);
    if (path.isEmpty()) {
        return -1;
    }

    // addSong() returns the existing songid when the path is already known, which is
    // what makes a second request for the same video a cache hit rather than a
    // duplicate row - dbsongs.path is UNIQUE and doubles as the cache index.
    okj::KaraokeSong song{
            -1,
            artist,
            artist.toLower(),
            title,
            title.toLower(),
            kYoutubeDiscId,
            QString(kYoutubeDiscId).toLower(),
            durationSeconds * 1000,
            videoId + ".mp4",
            path,
            artist + " " + title,
            0,
            QDateTime()
    };
    return m_karaokeSongsModel.addSong(song);
}

QJsonObject OpenKJEmbeddedApi::requestYoutubeVideo(const QJsonObject &payload)
{
    QString normalized;
    QString username;
    if (!isValidUserSession(payload.value("token").toString().trimmed(), &normalized, &username)) {
        return QJsonObject{{"ok", false}, {"error", "Authentication required"}};
    }

    if (!m_settings.youtubeRequestsEnabled()) {
        return QJsonObject{{"ok", false}, {"error", "YouTube requests are not enabled"}};
    }
    if (!m_youtubeFetcher.isAvailable()) {
        return QJsonObject{{"ok", false}, {"error", "YouTube requests are temporarily unavailable"}};
    }
    if (!isAccepting()) {
        return QJsonObject{{"ok", false}, {"error", "Requests not accepted"}};
    }

    const QString videoId = payload.value("videoId").toString().trimmed();
    if (!isValidYoutubeVideoId(videoId)) {
        return QJsonObject{{"ok", false}, {"error", "That doesn't look like a YouTube video"}};
    }

    const QString title = payload.value("title").toString().trimmed();
    if (title.isEmpty()) {
        return QJsonObject{{"ok", false}, {"error", "Missing title"}};
    }
    const QString artist = payload.value("artist").toString().trimmed();

    // Rejected up front rather than after a long download: an hour-long "top 100
    // karaoke hits" upload would eat the cache and the singer's whole turn. The value
    // is the client's, so it is only trusted to refuse - the real duration is read off
    // the file once it lands and overwrites this.
    const int durationSeconds = payload.value("durationSeconds").toInt();
    const int maxDuration = m_settings.youtubeMaxDurationSecs();
    if (durationSeconds > maxDuration) {
        return QJsonObject{{"ok", false},
                           {"error", QString("That video is longer than the %1 minute limit")
                                   .arg(maxDuration / 60)}};
    }

    const int songId = ensureYoutubeSongRow(videoId, artist.isEmpty() ? QStringLiteral("YouTube") : artist,
                                            title, std::max(0, durationSeconds));
    if (songId < 1) {
        return QJsonObject{{"ok", false}, {"error", "Could not add that video"}};
    }

    QJsonObject requestPayload;
    requestPayload.insert("token", payload.value("token"));
    requestPayload.insert("songId", songId);
    const QJsonObject response = requestSongFromLocalUser(requestPayload);
    if (!response.value("ok").toBool()) {
        return response;
    }

    // Started only after the request is safely in the queue, so a duplicate-song
    // rejection doesn't kick off a download nobody asked for.
    m_youtubeFetcher.enqueue(videoId, songId, normalized);

    const auto status = m_youtubeFetcher.status(videoId);
    QJsonObject out{{"ok", true}, {"song_id", songId}};
    out.insert("media_state", m_youtubeFetcher.isReady(videoId) ? "ready" : "pending");
    out.insert("media_progress", status.progress);
    return out;
}

QJsonObject OpenKJEmbeddedApi::youtubeCachedStatus(const QJsonObject &payload)
{
    const QJsonArray videoIds = payload.value("videoIds").toArray();
    QJsonArray ready;
    QJsonArray pending;
    // Bounded so a client cannot turn one request into an unbounded pile of stat()
    // calls on the main thread.
    int checked = 0;
    for (const auto &value: videoIds) {
        if (++checked > 50) {
            break;
        }
        const QString videoId = value.toString().trimmed();
        if (!isValidYoutubeVideoId(videoId)) {
            continue;
        }
        if (m_youtubeFetcher.isReady(videoId)) {
            ready.append(videoId);
            continue;
        }
        // A video nobody has requested is neither - it just isn't listed, and the
        // frontend shows it as a normal result with a wait.
        if (const auto status = m_youtubeFetcher.status(videoId);
                status.known && (status.state == YoutubeFetcher::State::Fetching ||
                                 status.state == YoutubeFetcher::State::Pending)) {
            pending.append(videoId);
        }
    }

    return QJsonObject{{"ok", true}, {"ready", ready}, {"pending", pending}};
}

QJsonObject OpenKJEmbeddedApi::removeOwnRequest(const QJsonObject &payload)
{
    QString normalized;
    QString username;
    Q_UNUSED(username)
    if (!isValidUserSession(payload.value("token").toString().trimmed(), &normalized, &username)) {
        return QJsonObject{{"ok", false}, {"error", "Authentication required"}};
    }

    // toVariant() so a JSON number works as well as a string - see moveOwnRequest().
    const int requestId = payload.value("entryId").toVariant().toInt();
    if (requestId <= 0) {
        return QJsonObject{{"ok", false}, {"error", "Missing entryId"}};
    }

    QString ownershipError;
    if (!userOwnsRequest(requestId, normalized, &ownershipError)) {
        return QJsonObject{{"ok", false}, {"error", ownershipError}};
    }

    if (!removeQueueSongById(requestId)) {
        return QJsonObject{{"ok", false}, {"error", "Song not found in queue"}};
    }

    QSqlQuery cleanup;
    cleanup.prepare("DELETE FROM local_request_owners WHERE request_id = :request_id");
    cleanup.bindValue(":request_id", requestId);
    cleanup.exec();
    nextSerial();
    return QJsonObject{{"ok", true}};
}

QJsonObject OpenKJEmbeddedApi::runAdminActionRest(const QJsonObject &payload)
{
    QJsonObject legacyPayload;
    legacyPayload.insert("action", payload.value("type").toString());
    if (payload.contains("entryId")) {
        legacyPayload.insert("request_id", payload.value("entryId").toVariant().toInt());
    }
    if (payload.contains("value")) {
        legacyPayload.insert("value", payload.value("value"));
    }

    const QJsonObject response = commandAdminAction(legacyPayload);
    if (response.value("error").toString() == "false") {
        return QJsonObject{{"ok", true}};
    }
    return QJsonObject{{"ok", false}, {"error", response.value("errorString").toString("Admin action failed")}};
}

bool OpenKJEmbeddedApi::recordRequestOwner(const int requestId, const QString &normalizedUsername)
{
    if (requestId <= 0 || normalizedUsername.isEmpty()) {
        return false;
    }

    QSqlQuery query;
    query.prepare("INSERT INTO local_request_owners (request_id, username_normalized) VALUES (:request_id, :username) "
                  "ON CONFLICT(request_id) DO UPDATE SET username_normalized = excluded.username_normalized");
    query.bindValue(":request_id", requestId);
    query.bindValue(":username", normalizedUsername);
    return query.exec();
}

QString OpenKJEmbeddedApi::requestOwner(const int requestId) const
{
    QSqlQuery query;
    query.prepare("SELECT username_normalized FROM local_request_owners WHERE request_id = :request_id");
    query.bindValue(":request_id", requestId);
    if (query.exec() && query.next()) {
        return query.value(0).toString();
    }
    return {};
}

bool OpenKJEmbeddedApi::removeUserSessionToken(const QString &token)
{
    QSqlQuery query;
    query.prepare("DELETE FROM local_user_sessions WHERE token = :token");
    query.bindValue(":token", token);
    return query.exec();
}

bool OpenKJEmbeddedApi::removeAdminSessionToken(const QString &token)
{
    QSqlQuery query;
    query.prepare("DELETE FROM local_admin_sessions WHERE token = :token");
    query.bindValue(":token", token);
    return query.exec();
}
