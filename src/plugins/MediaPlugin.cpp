#include "MediaPlugin.h"

#include "app/Settings.h"
#include "core/LinkUtils.h"
#include "extract/ToolManager.h"
#include "social/MediaExtractor.h"

#include <QFileInfo>

namespace {
const QStringList &mediaHosts()
{
    static const QStringList hosts = {
        QStringLiteral("twitter.com"),     QStringLiteral("x.com"),         QStringLiteral("instagram.com"),
        QStringLiteral("youtube.com"),     QStringLiteral("youtu.be"),      QStringLiteral("tiktok.com"),
        QStringLiteral("facebook.com"),    QStringLiteral("fb.watch"),      QStringLiteral("vimeo.com"),
        QStringLiteral("dailymotion.com"), QStringLiteral("twitch.tv"),     QStringLiteral("reddit.com"),
        QStringLiteral("v.redd.it"),       QStringLiteral("soundcloud.com"), QStringLiteral("bilibili.com"),
        QStringLiteral("threads.net"),     QStringLiteral("pinterest.com"), QStringLiteral("streamable.com"),
        QStringLiteral("kick.com"),        QStringLiteral("bsky.app"),      QStringLiteral("tumblr.com"),
    };
    return hosts;
}
} // namespace

bool MediaPlugin::canHandle(const QUrl &url) const
{
    const QString host = LinkUtils::hostOf(url);
    for (const QString &h : mediaHosts())
        if (host == h || host.endsWith(QLatin1Char('.') + h))
            return true;
    return false;
}

QString MediaPlugin::formatFor(int quality)
{
    switch (quality) {
    case 1: return QStringLiteral("bv*[height<=1080]+ba/b[height<=1080]/bv*+ba/b");
    case 2: return QStringLiteral("bv*[height<=720]+ba/b[height<=720]/bv*+ba/b");
    case 3: return QStringLiteral("bv*[height<=480]+ba/b[height<=480]/bv*+ba/b");
    case 4: return QStringLiteral("ba/b");
    default: return QStringLiteral("bv*+ba/b");
    }
}

QStringList MediaPlugin::ytDlpArguments(const QString &url, const QString &folder, int quality, int playlistIndex)
{
    QStringList args{
        QStringLiteral("--newline"),
        QStringLiteral("--progress"),
        QStringLiteral("--no-color"),
        QStringLiteral("--no-mtime"),
        QStringLiteral("--progress-template"),
        QStringLiteral("download:BDPROG %(progress.downloaded_bytes)s %(progress.total_bytes)s "
                       "%(progress.total_bytes_estimate)s %(progress.speed)s"),
        QStringLiteral("--print"),
        QStringLiteral("after_move:BDFILE %(filepath)s"),
        QStringLiteral("-P"),
        folder,
        QStringLiteral("-o"),
        Settings::instance()->socialTemplate(),
        QStringLiteral("-f"),
        formatFor(quality),
    };
    if (quality == 4)
        args << QStringLiteral("-x") << QStringLiteral("--audio-format") << QStringLiteral("mp3");
    else
        args << QStringLiteral("--merge-output-format") << QStringLiteral("mp4");
    if (playlistIndex > 0)
        args << QStringLiteral("--playlist-items") << QString::number(playlistIndex);
    else
        args << QStringLiteral("--no-playlist");
    const QString ffmpeg = ToolManager::instance()->path(ToolManager::Ffmpeg);
    if (!ffmpeg.isEmpty())
        args << QStringLiteral("--ffmpeg-location") << QFileInfo(ffmpeg).absolutePath();
    args << MediaExtractor::cookieArgs(url);
    args << QStringLiteral("--") << url;
    return args;
}

CrawledLink MediaPlugin::linkFor(const MediaItem &item, int quality, const QString &packageName)
{
    CrawledLink link;
    link.packageName = packageName;
    link.size = item.size;
    link.availability = Availability::Online;
    if (item.source == MediaItem::GalleryDl && !item.directUrl.isEmpty()) {
        link.url = item.directUrl;
        link.name = item.fileName;
        link.pluginId = QStringLiteral("direct");
        // Los CDN de Instagram y Facebook a veces piden el Referer del sitio
        // (los de Instagram llevan "instagram" en el nombre aunque sean de fbcdn.net)
        const QString host = LinkUtils::hostOf(QUrl(item.directUrl));
        if (host.contains(QStringLiteral("instagram")))
            link.extra.insert(QStringLiteral("headers"), QVariantMap{{QStringLiteral("Referer"), QStringLiteral("https://www.instagram.com/")}});
        else if (host.contains(QStringLiteral("fbcdn")))
            link.extra.insert(QStringLiteral("headers"), QVariantMap{{QStringLiteral("Referer"), QStringLiteral("https://www.facebook.com/")}});
        link.extra.insert(QStringLiteral("maxChunks"), 1);
        return link;
    }
    link.url = item.pageUrl;
    link.pluginId = QStringLiteral("media");
    QString name = item.fileName;
    if (quality == 4)
        name = QFileInfo(name).completeBaseName() + QStringLiteral(".mp3");
    link.name = name;
    link.extra.insert(QStringLiteral("quality"), quality);
    if (item.playlistIndex > 0)
        link.extra.insert(QStringLiteral("playlistIndex"), item.playlistIndex);
    return link;
}

void MediaPlugin::crawl(const LinkRequest &request, CrawlFn done)
{
    auto *extractor = new MediaExtractor(this);
    const int quality = request.extra.contains(QStringLiteral("quality")) ? request.extra.value(QStringLiteral("quality")).toInt()
                                                                          : Settings::instance()->socialQuality();
    const QString packageName = request.packageName;
    const QString url = request.url.toString();
    extractor->extract(url, [extractor, done, quality, packageName, url](const QList<MediaItem> &items, const QString &error) {
        extractor->deleteLater();
        if (items.isEmpty()) {
            done({}, error.isEmpty() ? tr("No se encontraron medios en %1").arg(url) : error);
            return;
        }
        QString package = packageName;
        if (package.isEmpty()) {
            const MediaItem &first = items.first();
            package = first.uploader.isEmpty() ? first.title : first.uploader + QStringLiteral(" - ") + first.title;
            if (package.isEmpty())
                package = LinkUtils::hostOf(QUrl(url));
            package = LinkUtils::sanitizeFileName(package.left(80));
        }
        QList<CrawledLink> links;
        for (const MediaItem &item : items)
            links << linkFor(item, quality, package);
        done(links, {});
    });
}

void MediaPlugin::check(const LinkRequest &request, CheckFn done)
{
    // Ya se comprobó al rastrear
    CheckResult r;
    r.availability = Availability::Online;
    r.name = request.name;
    done(r);
}

void MediaPlugin::resolve(const LinkRequest &request, StatusFn status, ResolveFn done)
{
    Q_UNUSED(status)
    const QString exe = ToolManager::instance()->path(ToolManager::YtDlp);
    if (exe.isEmpty()) {
        done(ResolveResult::failure(tr("yt-dlp no está instalado (Opciones › Herramientas externas)"), false));
        return;
    }
    ResolveResult r;
    r.kind = ResolveResult::Process;
    r.program = exe;
    const int quality = request.extra.value(QStringLiteral("quality"), Settings::instance()->socialQuality()).toInt();
    const int index = request.extra.value(QStringLiteral("playlistIndex")).toInt();
    r.arguments = ytDlpArguments(request.url.toString(), request.folder, quality, index);
    done(r);
}
