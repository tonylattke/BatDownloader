#pragma once

#include "DownloadTask.h"

#include <QElapsedTimer>
#include <QPointer>
#include <QProcess>
#include <QStringList>

// Descarga hecha por un programa externo (yt-dlp). El progreso se lee de las
// líneas "BDPROG <descargado> <total> <total estimado> <velocidad>" y la ruta
// final de "BDFILE <ruta>" (ver MediaPlugin::ytDlpArguments).
class ProcessDownloadTask : public DownloadTask
{
    Q_OBJECT
public:
    ProcessDownloadTask(QString program, QStringList arguments, QString workingDir, QObject *parent = nullptr);
    ~ProcessDownloadTask() override;

    void start() override;
    void stop() override;

private:
    void onOutput();
    void parseLine(const QString &line);

    QString m_program;
    QStringList m_arguments;
    QString m_workingDir;
    QPointer<QProcess> m_process;
    QByteArray m_buffer;
    QString m_filePath;
    QStringList m_lastLines;
    bool m_stopped = false;
    qint64 m_lastProgressMs = 0;
    QElapsedTimer m_clock;
};
