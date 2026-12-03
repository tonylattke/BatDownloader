#include "ProcessDownloadTask.h"

#include <QDir>
#include <QFileInfo>

ProcessDownloadTask::ProcessDownloadTask(QString program, QStringList arguments, QString workingDir, QObject *parent)
    : DownloadTask(parent)
    , m_program(std::move(program))
    , m_arguments(std::move(arguments))
    , m_workingDir(std::move(workingDir))
{
}

ProcessDownloadTask::~ProcessDownloadTask()
{
    if (m_process && m_process->state() != QProcess::NotRunning) {
        m_stopped = true;
        m_process->kill();
        m_process->waitForFinished(2000);
    }
}

void ProcessDownloadTask::start()
{
    m_stopped = false;
    QDir().mkpath(m_workingDir);
    m_process = new QProcess(this);
    m_process->setWorkingDirectory(m_workingDir);
    m_process->setProcessChannelMode(QProcess::MergedChannels);
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("PYTHONIOENCODING"), QStringLiteral("utf-8"));
    env.insert(QStringLiteral("PYTHONUTF8"), QStringLiteral("1"));
    m_process->setProcessEnvironment(env);
    connect(m_process, &QProcess::readyRead, this, &ProcessDownloadTask::onOutput);
    connect(m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart && !m_stopped)
            Q_EMIT failed(tr("No se pudo ejecutar %1").arg(QFileInfo(m_program).fileName()), false);
    });
    connect(m_process, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        onOutput();
        if (!m_buffer.isEmpty())
            parseLine(QString::fromUtf8(m_buffer));
        m_buffer.clear();
        if (m_stopped)
            return;
        if (status == QProcess::NormalExit && code == 0) {
            Q_EMIT finished(m_filePath);
            return;
        }
        QString error;
        for (auto it = m_lastLines.crbegin(); it != m_lastLines.crend(); ++it) {
            if (it->contains(QStringLiteral("ERROR"))) {
                error = *it;
                break;
            }
        }
        if (error.isEmpty() && !m_lastLines.isEmpty())
            error = m_lastLines.last();
        if (error.isEmpty())
            error = tr("El proceso terminó con el código %1").arg(code);
        Q_EMIT failed(error.trimmed(), true);
    });
    m_clock.start();
    Q_EMIT statusText(tr("Iniciando %1...").arg(QFileInfo(m_program).baseName()));
    m_process->start(m_program, m_arguments);
    m_process->closeWriteChannel();
}

void ProcessDownloadTask::stop()
{
    m_stopped = true;
    if (m_process && m_process->state() != QProcess::NotRunning) {
        m_process->kill();
    }
}

void ProcessDownloadTask::onOutput()
{
    if (!m_process)
        return;
    m_buffer += m_process->readAll();
    int idx;
    while ((idx = m_buffer.indexOf('\n')) >= 0) {
        QByteArray line = m_buffer.left(idx);
        m_buffer.remove(0, idx + 1);
        if (line.endsWith('\r'))
            line.chop(1);
        // Algunas líneas de progreso usan \r sin \n
        for (const QByteArray &part : line.split('\r'))
            if (!part.trimmed().isEmpty())
                parseLine(QString::fromUtf8(part));
    }
}

void ProcessDownloadTask::parseLine(const QString &line)
{
    if (line.startsWith(QStringLiteral("BDPROG "))) {
        const QStringList f = line.mid(7).split(QLatin1Char(' '));
        auto num = [&f](int i) -> double {
            if (i >= f.size())
                return -1;
            bool ok = false;
            const double v = f[i].toDouble(&ok);
            return ok ? v : -1;
        };
        const double done = num(0);
        double total = num(1);
        if (total <= 0)
            total = num(2);
        const double speed = num(3);
        const qint64 now = m_clock.elapsed();
        if (now - m_lastProgressMs >= 400) {
            m_lastProgressMs = now;
            Q_EMIT progress(qint64(qMax(0.0, done)), total > 0 ? qint64(total) : -1, qMax(0.0, speed), 1);
        }
        return;
    }
    if (line.startsWith(QStringLiteral("BDFILE "))) {
        m_filePath = line.mid(7).trimmed();
        Q_EMIT nameResolved(QFileInfo(m_filePath).fileName());
        return;
    }
    if (line.contains(QStringLiteral("[Merger]")) || line.contains(QStringLiteral("[ExtractAudio]")))
        Q_EMIT statusText(tr("Procesando con ffmpeg..."));
    m_lastLines << line;
    if (m_lastLines.size() > 20)
        m_lastLines.removeFirst();
}
