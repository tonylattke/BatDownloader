#include "ToolManager.h"

#include "app/Settings.h"
#include "browser/BrowserService.h"
#include "core/Net.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QNetworkCookie>
#include <QPointer>
#include <QProcess>
#include <QSaveFile>
#include <QStandardPaths>

namespace {
QStringList executableNames(ToolManager::Tool tool)
{
    switch (tool) {
    case ToolManager::YtDlp: return {QStringLiteral("yt-dlp"), QStringLiteral("yt-dlp_linux")};
    case ToolManager::GalleryDl: return {QStringLiteral("gallery-dl"), QStringLiteral("gallery-dl.bin")};
    case ToolManager::Ffmpeg: return {QStringLiteral("ffmpeg")};
    case ToolManager::SevenZip: return {QStringLiteral("7z"), QStringLiteral("7zz"), QStringLiteral("7za")};
    }
    return {};
}

QString findIn(const QStringList &names, const QStringList &dirs)
{
    for (const QString &name : names) {
        const QString found = QStandardPaths::findExecutable(name, dirs);
        if (!found.isEmpty())
            return found;
    }
    return {};
}

QUrl downloadUrl(ToolManager::Tool tool)
{
#ifdef Q_OS_WIN
    if (tool == ToolManager::YtDlp)
        return QUrl(QStringLiteral("https://github.com/yt-dlp/yt-dlp/releases/latest/download/yt-dlp.exe"));
    if (tool == ToolManager::GalleryDl)
        return QUrl(QStringLiteral("https://github.com/gdl-org/builds/releases/latest/download/gallery-dl_windows.exe"));
#else
    if (tool == ToolManager::YtDlp)
        return QUrl(QStringLiteral("https://github.com/yt-dlp/yt-dlp/releases/latest/download/yt-dlp_linux"));
    if (tool == ToolManager::GalleryDl)
        return QUrl(QStringLiteral("https://github.com/gdl-org/builds/releases/latest/download/gallery-dl_linux"));
#endif
    return {};
}
} // namespace

ToolManager *ToolManager::instance()
{
    static ToolManager *manager = new ToolManager;
    return manager;
}

ToolManager::ToolManager()
    : QObject(QCoreApplication::instance())
{
}

QString ToolManager::key(Tool tool)
{
    switch (tool) {
    case YtDlp: return QStringLiteral("yt-dlp");
    case GalleryDl: return QStringLiteral("gallery-dl");
    case Ffmpeg: return QStringLiteral("ffmpeg");
    case SevenZip: return QStringLiteral("7zip");
    }
    return {};
}

QString ToolManager::displayName(Tool tool)
{
    switch (tool) {
    case YtDlp: return QStringLiteral("yt-dlp");
    case GalleryDl: return QStringLiteral("gallery-dl");
    case Ffmpeg: return QStringLiteral("FFmpeg");
    case SevenZip: return QStringLiteral("7-Zip");
    }
    return {};
}

bool ToolManager::canDownload(Tool tool)
{
    return tool == YtDlp || tool == GalleryDl;
}

QString ToolManager::toolsDir() const
{
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + QStringLiteral("/tools");
    QDir().mkpath(dir);
    return dir;
}

QString ToolManager::path(Tool tool) const
{
    const QString custom = Settings::instance()->toolPath(key(tool));
    if (!custom.isEmpty() && QFileInfo(custom).isExecutable())
        return custom;
    const QStringList names = executableNames(tool);
    QString found = findIn(names, {toolsDir(), QCoreApplication::applicationDirPath() + QStringLiteral("/tools")});
    if (!found.isEmpty())
        return found;
    for (const QString &name : names) {
        found = QStandardPaths::findExecutable(name);
        if (!found.isEmpty())
            return found;
    }
#ifdef Q_OS_WIN
    if (tool == SevenZip) {
        for (const QString &dir : {qEnvironmentVariable("ProgramFiles"), qEnvironmentVariable("ProgramFiles(x86)")}) {
            const QString exe = dir + QStringLiteral("/7-Zip/7z.exe");
            if (!dir.isEmpty() && QFileInfo::exists(exe))
                return exe;
        }
    }
#endif
    return {};
}

void ToolManager::download(Tool tool, std::function<void(bool, const QString &)> done)
{
    const QUrl url = downloadUrl(tool);
    if (!url.isValid()) {
        done(false, tr("%1 no se puede descargar desde la aplicación: instálalo con build.bat/build.sh o con tu gestor de paquetes")
                        .arg(displayName(tool)));
        return;
    }
#ifdef Q_OS_WIN
    const QString target = toolsDir() + QLatin1Char('/') + executableNames(tool).first() + QStringLiteral(".exe");
#else
    const QString target = toolsDir() + QLatin1Char('/') + executableNames(tool).first();
#endif
    Net::get(url, this, [this, tool, target, done](const Net::Response &r) {
        if (!r.ok() || r.body.size() < 100000) {
            done(false, tr("No se pudo descargar %1 (%2)").arg(displayName(tool), r.errorString));
            return;
        }
        QSaveFile f(target);
        if (!f.open(QIODevice::WriteOnly) || f.write(r.body) != r.body.size() || !f.commit()) {
            done(false, tr("No se pudo guardar %1").arg(QDir::toNativeSeparators(target)));
            return;
        }
        QFile::setPermissions(target, QFile::permissions(target) | QFileDevice::ExeOwner | QFileDevice::ExeUser
                                          | QFileDevice::ExeGroup | QFileDevice::ExeOther);
        Q_EMIT toolsChanged();
        done(true, tr("%1 actualizado en %2").arg(displayName(tool), QDir::toNativeSeparators(target)));
    });
}

void ToolManager::version(Tool tool, QObject *context, std::function<void(const QString &)> done) const
{
    const QString exe = path(tool);
    if (exe.isEmpty()) {
        done(tr("No encontrado"));
        return;
    }
    auto *process = new QProcess;
    QPointer<QObject> guard(context);
    QStringList args;
    switch (tool) {
    case YtDlp:
    case GalleryDl: args = {QStringLiteral("--version")}; break;
    case Ffmpeg: args = {QStringLiteral("-version")}; break;
    case SevenZip: args = {}; break;
    }
    process->setProcessChannelMode(QProcess::MergedChannels);
    QObject::connect(process, &QProcess::finished, process, [process, guard, done, tool, exe] {
        const QString out = QString::fromUtf8(process->readAll());
        process->deleteLater();
        if (!guard)
            return;
        QString line;
        for (const QString &l : out.split(QLatin1Char('\n'))) {
            if (!l.trimmed().isEmpty()) {
                line = l.trimmed();
                if (tool != SevenZip || line.contains(QStringLiteral("7-Zip")))
                    break;
            }
        }
        if (tool == Ffmpeg)
            line = line.section(QLatin1Char(' '), 0, 2);
        if (tool == SevenZip)
            line = line.section(QLatin1Char(':'), 0, 0).trimmed();
        done(QStringLiteral("%1 — %2").arg(line.left(80), QDir::toNativeSeparators(exe)));
    });
    QObject::connect(process, &QProcess::errorOccurred, process, [process, guard, done](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart)
            return;
        process->deleteLater();
        if (guard)
            done(tr("No se pudo ejecutar"));
    });
    process->start(exe, args);
    process->closeWriteChannel();
}

QString ToolManager::exportCookies(const QStringList &domains) const
{
    CookieJar *jar = BrowserService::instance()->cookieJar();
    if (!jar)
        return {};
    bool any = false;
    for (const QNetworkCookie &c : jar->cookies()) {
        QString d = c.domain();
        if (d.startsWith(QLatin1Char('.')))
            d.remove(0, 1);
        for (const QString &want : domains)
            if (d == want || d.endsWith(QLatin1Char('.') + want))
                any = true;
    }
    if (!any)
        return {};
    // Fuera de cualquier carpeta de descargas: contiene la sesión del usuario
    const QString file = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + QStringLiteral("/cookies.txt");
    return jar->exportNetscape(file, domains) ? file : QString();
}
