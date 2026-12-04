#include "HttpDownloadTask.h"

#include <QThread>

#include "LinkUtils.h"
#include "Net.h"
#include "SpeedLimiter.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QSaveFile>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <winioctl.h>
#endif

namespace {
constexpr qint64 kMinChunk = 2 * 1024 * 1024;  // fragmentos de al menos 2 MiB
constexpr int kTickMs = 100;

// Un archivo reservado de 20 GiB no debe escribir 20 GiB de ceros al empezar por el final
void makeSparse(const QString &path)
{
#ifdef Q_OS_WIN
    HANDLE h = CreateFileW(reinterpret_cast<LPCWSTR>(QDir::toNativeSeparators(path).utf16()), GENERIC_READ | GENERIC_WRITE,
                           FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE)
        return;
    DWORD returned = 0;
    DeviceIoControl(h, FSCTL_SET_SPARSE, nullptr, 0, nullptr, 0, &returned, nullptr);
    CloseHandle(h);
#else
    Q_UNUSED(path) // en Linux ftruncate ya crea archivos dispersos
#endif
}

qint64 totalFromContentRange(const QByteArray &header)
{
    // "bytes 0-1023/123456"
    static const QRegularExpression re(QStringLiteral(R"(/\s*(\d+))"));
    const auto m = re.match(QString::fromLatin1(header));
    return m.hasMatch() ? m.captured(1).toLongLong() : -1;
}

int statusOf(QNetworkReply *reply)
{
    return reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
}
} // namespace

HttpDownloadTask::HttpDownloadTask(HttpJob job, QObject *parent)
    : DownloadTask(parent)
    , m_job(std::move(job))
{
    m_tick.setInterval(kTickMs);
    connect(&m_tick, &QTimer::timeout, this, &HttpDownloadTask::tick);
}

HttpDownloadTask::~HttpDownloadTask()
{
    if (!m_ended && !m_stopped)
        stop();
}

void HttpDownloadTask::start()
{
    m_stopped = false;
    m_ended = false;
    QDir().mkpath(m_job.folder);
    if (!m_job.fileName.isEmpty()) {
        m_finalPath = QDir(m_job.folder).filePath(m_job.fileName);
        m_partPath = m_finalPath + QStringLiteral(".part");
        m_statePath = m_finalPath + QStringLiteral(".bdpart");
        if (loadState())
            return;
    }
    startProbe();
}

void HttpDownloadTask::stop()
{
    if (m_ended)
        return;
    m_stopped = true;
    if (m_postCancel)
        m_postCancel->store(true);
    m_postTimer.stop();
    m_tick.stop();
    abortAll();
    if (m_file.isOpen()) {
        saveState();
        m_file.close();
    }
}

QNetworkReply *HttpDownloadTask::makeRequest(qint64 from, qint64 to)
{
    QNetworkRequest req = Net::request(m_job.url, m_job.headers);
    if (to >= 0)
        req.setRawHeader("Range", QStringLiteral("bytes=%1-%2").arg(from).arg(to).toLatin1());
    else
        req.setRawHeader("Range", QStringLiteral("bytes=%1-").arg(from).toLatin1());
    // HTTP/1.1: cada fragmento con su propia conexión, como espera el servidor
    req.setAttribute(QNetworkRequest::Http2AllowedAttribute, false);
    QNetworkReply *reply = Net::nam()->get(req);
    reply->setReadBufferSize(1024 * 1024);
    return reply;
}

void HttpDownloadTask::startProbe()
{
    m_headersHandled = false;
    m_probeFinishedEarly = false;
    m_total = -1;
    m_ranges = false;
    m_chunks = {Chunk{}};
    QNetworkReply *reply = makeRequest(0, -1);
    m_chunks[0].reply = reply;
    connect(reply, &QNetworkReply::metaDataChanged, this, [this, reply] { onProbeHeaders(reply); });
    connect(reply, &QNetworkReply::readyRead, this, [this, reply] {
        if (!m_chunks.isEmpty() && m_chunks[0].reply == reply)
            drain(0, false);
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply] { onReplyFinished(0, reply); });
    Q_EMIT statusText(tr("Conectando..."));
}

void HttpDownloadTask::onProbeHeaders(QNetworkReply *reply)
{
    if (m_headersHandled || m_chunks.isEmpty() || m_chunks[0].reply != reply)
        return;
    const int status = statusOf(reply);
    if (status >= 300 && status < 400)
        return; // redirección: llegarán las cabeceras del destino
    m_headersHandled = true;
    if (status >= 400 || status == 0) {
        const bool permanent = status == 404 || status == 410;
        fail(status ? tr("Error del servidor (HTTP %1)").arg(status) : reply->errorString(), !permanent);
        return;
    }
    const QString contentType = reply->header(QNetworkRequest::ContentTypeHeader).toString().toLower();
    const QString disposition = LinkUtils::parseContentDisposition(reply->rawHeader("Content-Disposition"));
    if (m_job.rejectHtml && contentType.startsWith(QStringLiteral("text/html")) && disposition.isEmpty()) {
        fail(tr("El servidor devolvió una página web en lugar del archivo"), true);
        return;
    }
    if (status == 206) {
        m_total = totalFromContentRange(reply->rawHeader("Content-Range"));
        m_ranges = m_total > 0;
    } else {
        bool ok = false;
        const qint64 length = reply->header(QNetworkRequest::ContentLengthHeader).toLongLong(&ok);
        m_total = ok ? length : -1;
        m_ranges = false;
    }

    QString name = disposition;
    if (name.isEmpty())
        name = m_job.fileName;
    if (name.isEmpty())
        name = LinkUtils::fileNameFromUrl(reply->url());
    name = LinkUtils::sanitizeFileName(name);
    if (name.isEmpty())
        name = QStringLiteral("descarga");

    QDir dir(m_job.folder);
    if (dir.exists(name)) {
        FileExistsAction action = m_job.existsPolicy;
        if (action == FileExistsAction::Ask)
            action = m_job.askExists ? m_job.askExists(dir.filePath(name)) : FileExistsAction::Rename;
        if (m_stopped)
            return; // se detuvo mientras se preguntaba
        if (action == FileExistsAction::Skip) {
            abortAll();
            m_ended = true;
            Q_EMIT skipped(dir.filePath(name));
            return;
        }
        if (action == FileExistsAction::Rename)
            name = LinkUtils::uniqueFileName(m_job.folder, name);
    }
    Q_EMIT nameResolved(name);
    m_finalPath = dir.filePath(name);
    m_partPath = m_finalPath + QStringLiteral(".part");
    m_statePath = m_finalPath + QStringLiteral(".bdpart");
    if (!openPartFile(true)) {
        fail(tr("No se puede escribir en %1").arg(QDir::toNativeSeparators(m_partPath)), false);
        return;
    }

    Chunk &first = m_chunks[0];
    first.start = 0;
    first.pos = 0;
    const int wanted = qBound(1, m_job.maxChunks, 16);
    if (m_ranges && wanted > 1 && m_total > 2 * kMinChunk) {
        const int n = int(qMin<qint64>(wanted, m_total / kMinChunk));
        const qint64 part = m_total / n;
        first.end = part - 1;
        for (int i = 1; i < n; ++i) {
            Chunk c;
            c.start = qint64(i) * part;
            c.end = i == n - 1 ? m_total - 1 : qint64(i + 1) * part - 1;
            c.pos = c.start;
            m_chunks << c;
        }
        for (int i = 1; i < n; ++i)
            startChunk(i);
    } else {
        first.end = m_total > 0 ? m_total - 1 : -1;
    }
    saveState();
    m_speedClock.start();
    m_lastDone = 0;
    m_tick.start();
    Q_EMIT statusText(QString());
    Q_EMIT progress(0, m_total, 0, activeConnections());

    // Lo que llegó mientras se decidía el nombre
    drain(0, false);
    if (m_probeFinishedEarly)
        onReplyFinished(0, reply);
}

bool HttpDownloadTask::openPartFile(bool truncate)
{
    if (m_file.isOpen())
        m_file.close();
    if (truncate) {
        QFile::remove(m_partPath);
        makeSparse(m_partPath);
    }
    m_file.setFileName(m_partPath);
    if (!m_file.open(QIODevice::ReadWrite))
        return false;
    if (truncate && m_total > 0 && !m_file.resize(m_total))
        return false;
    return true;
}

void HttpDownloadTask::startChunk(int i)
{
    if (m_stopped || m_ended || i >= m_chunks.size())
        return;
    Chunk &c = m_chunks[i];
    c.pending = false;
    QNetworkReply *reply = makeRequest(c.pos, c.end);
    c.reply = reply;
    connect(reply, &QNetworkReply::metaDataChanged, this, [this, i, reply] {
        if (i >= m_chunks.size() || m_chunks[i].reply != reply)
            return;
        const int status = statusOf(reply);
        if (status >= 300 && status < 400)
            return;
        if (status == 206) {
            const qint64 total = totalFromContentRange(reply->rawHeader("Content-Range"));
            if (total > 0 && m_total > 0 && total != m_total) {
                // El archivo del servidor ya no es el mismo: se empieza de cero
                QTimer::singleShot(0, this, &HttpDownloadTask::restartFresh);
            }
            return;
        }
        if (status == 200) {
            Chunk &chunk = m_chunks[i];
            if (chunk.pos == 0 && chunk.start == 0) {
                if (m_chunks.size() == 1)
                    chunk.end = m_total > 0 ? m_total - 1 : -1;
                return;
            }
            // El servidor no admite Range: si es la única conexión se empieza de cero
            if (m_chunks.size() == 1) {
                chunk.start = 0;
                chunk.pos = 0;
                chunk.end = m_total > 0 ? m_total - 1 : -1;
                return;
            }
            chunk.reply = nullptr;
            reply->abort();
            reply->deleteLater();
            chunk.pending = true;
            if (activeConnections() == 0)
                QTimer::singleShot(0, this, &HttpDownloadTask::restartFresh);
        }
    });
    connect(reply, &QNetworkReply::readyRead, this, [this, i, reply] {
        if (i < m_chunks.size() && m_chunks[i].reply == reply)
            drain(i, false);
    });
    connect(reply, &QNetworkReply::finished, this, [this, i, reply] { onReplyFinished(i, reply); });
}

void HttpDownloadTask::drain(int i, bool ignoreLimit)
{
    if (!m_file.isOpen() || i >= m_chunks.size())
        return;
    Chunk &c = m_chunks[i];
    QNetworkReply *reply = c.reply;
    if (!reply || c.done)
        return;
    while (reply->bytesAvailable() > 0) {
        qint64 want = reply->bytesAvailable();
        if (c.end >= 0)
            want = qMin(want, c.end - c.pos + 1);
        if (!ignoreLimit)
            want = SpeedLimiter::take(want);
        if (want <= 0)
            break;
        const QByteArray data = reply->read(want);
        if (data.isEmpty())
            break;
        if (!m_file.seek(c.pos) || m_file.write(data) != data.size()) {
            fail(tr("Error al escribir en disco: %1").arg(m_file.errorString()), false);
            return;
        }
        c.pos += data.size();
        if (c.end >= 0 && c.pos > c.end) {
            // Fragmento completo: el resto de la respuesta pertenece al siguiente
            c.done = true;
            c.reply = nullptr;
            reply->abort();
            reply->deleteLater();
            onChunkComplete();
            return;
        }
    }
}

void HttpDownloadTask::onReplyFinished(int i, QNetworkReply *reply)
{
    if (i >= m_chunks.size() || m_chunks[i].reply != reply) {
        reply->deleteLater();
        return;
    }
    if (!m_headersHandled) {
        // La respuesta acabó antes de decidir el nombre: se procesa después
        if (reply->error() == QNetworkReply::NoError && statusOf(reply) < 400) {
            m_probeFinishedEarly = true;
            return;
        }
        m_chunks[i].reply = nullptr;
        reply->deleteLater();
        if (!m_stopped && !m_ended) {
            const int status = statusOf(reply);
            fail(status ? tr("Error del servidor (HTTP %1)").arg(status) : reply->errorString(),
                 status != 404 && status != 410);
        }
        return;
    }
    drain(i, true);
    Chunk &c = m_chunks[i];
    if (c.reply != reply)
        return; // drain completó el fragmento
    c.reply = nullptr;
    reply->deleteLater();
    if (m_stopped || m_ended)
        return;
    const int status = statusOf(reply);
    if (reply->error() == QNetworkReply::NoError && status < 400) {
        if (c.end < 0) {
            c.done = true;
            m_total = c.pos;
            onChunkComplete();
            return;
        }
        chunkError(i, tr("La conexión se cerró antes de terminar"), status);
        return;
    }
    if (reply->error() == QNetworkReply::OperationCanceledError)
        return;
    chunkError(i, status >= 400 ? tr("Error del servidor (HTTP %1)").arg(status) : reply->errorString(), status);
}

void HttpDownloadTask::chunkError(int i, const QString &message, int status)
{
    Chunk &c = m_chunks[i];
    ++c.fails;
    const bool permanent = status == 404 || status == 410;
    if (!permanent && c.fails <= 3) {
        Q_EMIT statusText(tr("Reintentando fragmento %1: %2").arg(i + 1).arg(message));
        QTimer::singleShot(2000 * c.fails, this, [this, i] {
            if (!m_stopped && !m_ended && i < m_chunks.size() && !m_chunks[i].done && !m_chunks[i].reply
                && !m_chunks[i].pending)
                startChunk(i);
        });
        return;
    }
    if (!permanent && activeConnections() > 0) {
        // Otro fragmento sigue: este se retoma cuando aquel termine
        c.pending = true;
        return;
    }
    saveState();
    fail(message, !permanent);
}

void HttpDownloadTask::onChunkComplete()
{
    for (int i = 0; i < m_chunks.size(); ++i) {
        if (m_chunks[i].pending && !m_chunks[i].reply) {
            m_chunks[i].fails = 0;
            startChunk(i);
            break;
        }
    }
    finishIfDone();
}

void HttpDownloadTask::finishIfDone()
{
    if (m_ended || m_stopped || m_postProcessing)
        return;
    for (const Chunk &c : std::as_const(m_chunks))
        if (!c.done)
            return;
    m_tick.stop();
    m_file.flush();
    if (m_total >= 0 && m_file.size() != m_total)
        m_file.resize(m_total);
    m_file.close();
    if (m_job.postProcess) {
        runPostProcess();
        return;
    }
    completeFile();
}

void HttpDownloadTask::runPostProcess()
{
    // El .bdpart se conserva hasta el final: si se detiene ahora, al reanudar
    // todo está descargado y el post-proceso se repite desde el .part intacto
    saveState();
    m_postProcessing = true;
    m_postDone = std::make_shared<std::atomic<qint64>>(0);
    m_postCancel = std::make_shared<std::atomic<bool>>(false);
    const QString input = m_partPath;
    const QString output = m_partPath + QStringLiteral(".tmp");
    const PostProcessFn fn = m_job.postProcess;
    auto done = m_postDone;
    auto cancel = m_postCancel;
    auto result = std::make_shared<QString>();
    QThread *thread = QThread::create([fn, input, output, done, cancel, result] {
        *result = fn(input, output, done.get(), cancel.get());
        if (!result->isEmpty())
            QFile::remove(output);
    });
    const QString label = m_job.postProcessLabel.isEmpty() ? tr("Procesando...") : m_job.postProcessLabel;
    const qint64 total = m_total;
    m_postTimer.setInterval(500);
    connect(&m_postTimer, &QTimer::timeout, this, [this, label, total] {
        const qint64 d = m_postDone ? m_postDone->load() : 0;
        Q_EMIT statusText(total > 0 ? QStringLiteral("%1 %2%").arg(label).arg(int(d * 100 / total)) : label);
    }, Qt::UniqueConnection);
    m_postTimer.start();
    Q_EMIT statusText(label);
    connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    connect(thread, &QThread::finished, this, [this, input, output, result, cancel] {
        m_postTimer.stop();
        m_postProcessing = false;
        if (cancel->load() || m_stopped)
            return; // detenida: se repetirá al reanudar
        if (!result->isEmpty()) {
            fail(*result, false);
            return;
        }
        QFile::remove(input);
        if (!QFile::rename(output, input)) {
            fail(tr("No se pudo renombrar %1").arg(QDir::toNativeSeparators(output)), false);
            return;
        }
        completeFile();
    });
    thread->start(QThread::LowPriority);
}

void HttpDownloadTask::completeFile()
{
    QFile::remove(m_statePath);
    if (QFile::exists(m_finalPath))
        QFile::remove(m_finalPath);
    if (!QFile::rename(m_partPath, m_finalPath)) {
        fail(tr("No se pudo renombrar %1").arg(QDir::toNativeSeparators(m_partPath)), false);
        return;
    }
    m_ended = true;
    Q_EMIT progress(m_total, m_total, 0, 0);
    Q_EMIT finished(m_finalPath);
}

void HttpDownloadTask::restartFresh()
{
    if (m_stopped || m_ended)
        return;
    abortAll();
    m_tick.stop();
    if (m_file.isOpen())
        m_file.close();
    QFile::remove(m_partPath);
    QFile::remove(m_statePath);
    startProbe();
}

void HttpDownloadTask::tick()
{
    // Con límite de velocidad, lo que quedó en los búferes se lee poco a poco
    if (SpeedLimiter::active())
        for (int i = 0; i < m_chunks.size(); ++i)
            drain(i, false);
    if (m_ended || m_stopped)
        return;
    ++m_tickCount;
    if (m_tickCount % 5 == 0) {
        const qint64 done = doneBytes();
        const qint64 ms = qMax<qint64>(1, m_speedClock.restart());
        const double instant = double(done - m_lastDone) * 1000.0 / double(ms);
        m_lastDone = done;
        m_speed = m_speed <= 0 ? instant : 0.7 * m_speed + 0.3 * instant;
        Q_EMIT progress(done, m_total, m_speed, activeConnections());
    }
    if (m_tickCount % 30 == 0)
        saveState();
}

bool HttpDownloadTask::loadState()
{
    QFile f(m_statePath);
    if (!f.exists() || !QFile::exists(m_partPath) || !f.open(QIODevice::ReadOnly))
        return false;
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    f.close();
    const qint64 total = qint64(o.value(QStringLiteral("total")).toDouble(-1));
    const QJsonArray arr = o.value(QStringLiteral("chunks")).toArray();
    if (total <= 0 || arr.isEmpty() || QFileInfo(m_partPath).size() != total)
        return false;
    QList<Chunk> chunks;
    for (const QJsonValue &v : arr) {
        const QJsonArray a = v.toArray();
        if (a.size() != 3)
            return false;
        Chunk c;
        c.start = qint64(a[0].toDouble());
        c.end = qint64(a[1].toDouble());
        c.pos = qint64(a[2].toDouble());
        if (c.end < 0 || c.pos < c.start || c.pos > c.end + 1)
            return false;
        c.done = c.pos > c.end;
        chunks << c;
    }
    m_total = total;
    m_ranges = o.value(QStringLiteral("ranges")).toBool();
    m_chunks = chunks;
    m_headersHandled = true;
    if (!openPartFile(false))
        return false;
    Q_EMIT nameResolved(QFileInfo(m_finalPath).fileName());
    m_speedClock.start();
    m_lastDone = doneBytes();
    m_tick.start();
    Q_EMIT statusText(tr("Reanudando..."));
    Q_EMIT progress(m_lastDone, m_total, 0, 0);
    bool any = false;
    for (int i = 0; i < m_chunks.size(); ++i) {
        if (!m_chunks[i].done) {
            any = true;
            startChunk(i);
        }
    }
    if (!any)
        finishIfDone();
    return true;
}

void HttpDownloadTask::saveState()
{
    if (m_statePath.isEmpty() || m_total <= 0)
        return;
    QJsonArray arr;
    for (const Chunk &c : std::as_const(m_chunks)) {
        if (c.end < 0)
            return; // sin tamaño conocido no se puede reanudar
        arr.append(QJsonArray{double(c.start), double(c.end), double(c.pos)});
    }
    QJsonObject o;
    o[QStringLiteral("url")] = m_job.url.toString();
    o[QStringLiteral("total")] = double(m_total);
    o[QStringLiteral("ranges")] = m_ranges;
    o[QStringLiteral("chunks")] = arr;
    QSaveFile f(m_statePath);
    if (f.open(QIODevice::WriteOnly)) {
        f.write(QJsonDocument(o).toJson(QJsonDocument::Compact));
        f.commit();
    }
}

void HttpDownloadTask::abortAll()
{
    for (Chunk &c : m_chunks) {
        if (QNetworkReply *reply = c.reply) {
            c.reply = nullptr;
            reply->disconnect(this);
            reply->abort();
            reply->deleteLater();
        }
    }
}

void HttpDownloadTask::fail(const QString &message, bool retryable)
{
    if (m_ended)
        return;
    m_ended = true;
    m_tick.stop();
    abortAll();
    if (m_file.isOpen()) {
        saveState();
        m_file.close();
    }
    Q_EMIT failed(message, retryable);
}

qint64 HttpDownloadTask::doneBytes() const
{
    qint64 done = 0;
    for (const Chunk &c : m_chunks)
        done += c.pos - c.start;
    return done;
}

int HttpDownloadTask::activeConnections() const
{
    int n = 0;
    for (const Chunk &c : m_chunks)
        if (c.reply)
            ++n;
    return n;
}
