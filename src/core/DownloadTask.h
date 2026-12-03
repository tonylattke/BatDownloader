#pragma once

#include <QObject>
#include <QString>

// Una descarga en marcha. Hay tres tipos: HTTP propio (reanudable, por
// fragmentos), proceso externo (yt-dlp) y descarga dentro del navegador
// integrado (p. ej. Mega, que descifra en la página).
class DownloadTask : public QObject
{
    Q_OBJECT
public:
    using QObject::QObject;
    ~DownloadTask() override = default;

    virtual void start() = 0;
    // Detiene la descarga; si es reanudable, lo descargado se conserva
    virtual void stop() = 0;
    virtual bool resumable() const { return true; }

Q_SIGNALS:
    void progress(qint64 done, qint64 total, double speed, int connections);
    void nameResolved(const QString &fileName);
    void statusText(const QString &text);
    void finished(const QString &filePath);
    void skipped(const QString &filePath);
    void failed(const QString &error, bool retryable);
};
