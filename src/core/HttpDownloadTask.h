#pragma once

#include "DownloadTask.h"
#include "plugins/Plugin.h"

#include <atomic>
#include <memory>

#include <QElapsedTimer>
#include <QFile>
#include <QList>
#include <QPointer>
#include <QTimer>
#include <QUrl>
#include <QVariantMap>

#include <functional>

class QNetworkReply;

enum class FileExistsAction { Ask, Overwrite, Skip, Rename };

struct HttpJob {
    QUrl url;
    QVariantMap headers;      // cabeceras extra (Referer, Cookie de un API...)
    QString folder;
    QString fileName;         // nombre sugerido; el servidor puede dar otro
    int maxChunks = 1;
    bool rejectHtml = false;  // una página web en lugar del archivo es un error
    FileExistsAction existsPolicy = FileExistsAction::Ask;
    std::function<FileExistsAction(const QString &path)> askExists;
    PostProcessFn postProcess;    // ver ResolveResult::postProcess
    QString postProcessLabel;
};

// Descarga HTTP propia:
//  - N fragmentos en paralelo con Range si el servidor lo admite
//  - archivo .part reservado de antemano (disperso en Windows) y estado en .bdpart
//    para reanudar aunque se cierre la aplicación
//  - si un fragmento falla y quedan otros, se reparte después (el hoster gratis
//    que solo deja una conexión acaba descargando de una en una)
class HttpDownloadTask : public DownloadTask
{
    Q_OBJECT
public:
    explicit HttpDownloadTask(HttpJob job, QObject *parent = nullptr);
    ~HttpDownloadTask() override;

    void start() override;
    void stop() override;

private:
    struct Chunk {
        qint64 start = 0;
        qint64 end = -1;   // incluido; -1 = hasta el final (tamaño desconocido)
        qint64 pos = 0;    // siguiente byte a escribir
        QNetworkReply *reply = nullptr;
        int fails = 0;
        bool done = false;
        bool pending = false;
    };

    void startProbe();
    void onProbeHeaders(QNetworkReply *reply);
    bool openPartFile(bool truncate);
    void startChunk(int i);
    QNetworkReply *makeRequest(qint64 from, qint64 to);
    void drain(int i, bool ignoreLimit);
    void onReplyFinished(int i, QNetworkReply *reply);
    void chunkError(int i, const QString &message, int status);
    void onChunkComplete();
    void finishIfDone();
    void runPostProcess();
    void completeFile();
    void restartFresh();
    void tick();
    bool loadState();
    void saveState();
    void abortAll();
    void fail(const QString &message, bool retryable);
    qint64 doneBytes() const;
    int activeConnections() const;

    HttpJob m_job;
    QString m_finalPath;
    QString m_partPath;
    QString m_statePath;
    QFile m_file;
    qint64 m_total = -1;
    bool m_ranges = false;
    QList<Chunk> m_chunks;
    QTimer m_tick;
    int m_tickCount = 0;
    double m_speed = 0;
    qint64 m_lastDone = 0;
    QElapsedTimer m_speedClock;
    bool m_headersHandled = false;
    bool m_probeFinishedEarly = false;
    bool m_stopped = false;
    bool m_ended = false;
    // Post-proceso en marcha (otro hilo)
    bool m_postProcessing = false;
    std::shared_ptr<std::atomic<qint64>> m_postDone;
    std::shared_ptr<std::atomic<bool>> m_postCancel;
    QTimer m_postTimer;
};
