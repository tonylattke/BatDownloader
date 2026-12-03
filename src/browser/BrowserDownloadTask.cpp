#include "BrowserDownloadTask.h"

#include <QDir>
#include <QWebEngineDownloadRequest>

BrowserDownloadTask::BrowserDownloadTask(QWebEngineDownloadRequest *download, QObject *parent)
    : DownloadTask(parent)
    , m_download(download)
{
    m_timer.setInterval(500);
    connect(&m_timer, &QTimer::timeout, this, &BrowserDownloadTask::update);
}

void BrowserDownloadTask::start()
{
    if (!m_download) {
        m_ended = true;
        Q_EMIT failed(tr("La descarga del navegador ya no existe"), true);
        return;
    }
    Q_EMIT nameResolved(m_download->downloadFileName());
    Q_EMIT statusText(tr("Descargando en el navegador integrado"));
    connect(m_download, &QWebEngineDownloadRequest::stateChanged, this, &BrowserDownloadTask::update);
    m_clock.start();
    m_timer.start();
    update();
}

void BrowserDownloadTask::stop()
{
    m_ended = true;
    m_timer.stop();
    if (m_download && !m_download->isFinished())
        m_download->cancel();
}

void BrowserDownloadTask::update()
{
    if (m_ended)
        return;
    if (!m_download) {
        m_ended = true;
        m_timer.stop();
        Q_EMIT failed(tr("La descarga del navegador se perdió"), true);
        return;
    }
    switch (m_download->state()) {
    case QWebEngineDownloadRequest::DownloadCompleted:
        m_ended = true;
        m_timer.stop();
        Q_EMIT progress(m_download->receivedBytes(), m_download->totalBytes(), 0, 0);
        Q_EMIT finished(QDir(m_download->downloadDirectory()).filePath(m_download->downloadFileName()));
        return;
    case QWebEngineDownloadRequest::DownloadCancelled:
        m_ended = true;
        m_timer.stop();
        Q_EMIT failed(tr("Descarga cancelada en el navegador"), true);
        return;
    case QWebEngineDownloadRequest::DownloadInterrupted:
        m_ended = true;
        m_timer.stop();
        Q_EMIT failed(m_download->interruptReasonString(), true);
        return;
    default:
        break;
    }
    const qint64 bytes = m_download->receivedBytes();
    const qint64 ms = qMax<qint64>(1, m_clock.restart());
    const double instant = double(bytes - m_lastBytes) * 1000.0 / double(ms);
    m_lastBytes = bytes;
    m_speed = m_speed <= 0 ? instant : 0.7 * m_speed + 0.3 * instant;
    Q_EMIT progress(bytes, m_download->totalBytes(), m_speed, 1);
}
