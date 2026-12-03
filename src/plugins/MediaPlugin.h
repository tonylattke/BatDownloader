#pragma once

#include "Plugin.h"

struct MediaItem;

// X/Twitter, Instagram, YouTube, TikTok y demás sitios de vídeo.
//  - Rastreo: gallery-dl/yt-dlp listan los medios del post. Las fotos y vídeos
//    con URL directa los baja el motor propio ("direct"); el resto, yt-dlp.
//  - Descarga ("media"): yt-dlp con la calidad elegida.
class MediaPlugin : public Plugin
{
    Q_OBJECT
public:
    using Plugin::Plugin;
    QString id() const override { return QStringLiteral("media"); }
    QString displayName() const override { return tr("Redes sociales y vídeo"); }
    bool canHandle(const QUrl &url) const override;
    bool isCrawler() const override { return true; }
    void crawl(const LinkRequest &request, CrawlFn done) override;
    void check(const LinkRequest &request, CheckFn done) override;
    void resolve(const LinkRequest &request, StatusFn status, ResolveFn done) override;

    // Enlace de la lista de descargas para un medio (con la calidad indicada)
    static CrawledLink linkFor(const MediaItem &item, int quality, const QString &packageName);
    static QString formatFor(int quality);
    static QStringList ytDlpArguments(const QString &url, const QString &folder, int quality, int playlistIndex);
};
