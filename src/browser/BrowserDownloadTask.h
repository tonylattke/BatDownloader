#pragma once

#include "core/DownloadTask.h"

#include <QElapsedTimer>
#include <QPointer>
#include <QTimer>

class QWebEngineDownloadRequest;

// Descarga que sigue dentro del navegador integrado (ya aceptada). No se
// puede reanudar; se usa cuando el archivo solo existe en la página (blob de
// Mega) o cuando el motor propio no pudo repetir la petición.
class BrowserDownloadTask : public DownloadTask
{
    Q_OBJECT
public:
    explicit BrowserDownloadTask(QWebEngineDownloadRequest *download, QObject *parent = nullptr);

    void start() override;
    void stop() override;
    bool resumable() const override { return false; }

private:
    void update();
    QPointer<QWebEngineDownloadRequest> m_download;
    QTimer m_timer;
    QElapsedTimer m_clock;
    qint64 m_lastBytes = 0;
    double m_speed = 0;
    bool m_ended = false;
};
