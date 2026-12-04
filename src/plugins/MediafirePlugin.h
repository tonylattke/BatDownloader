#pragma once

#include "Plugin.h"
#include "core/Net.h"

// MediaFire, sin navegador:
//  - mediafire.com/file/<clave>/...: el nombre y el tamaño salen de la API pública
//    (file/get_info) y el enlace directo, del botón de descarga de la página;
//  - mediafire.com/folder/<clave>/...: la API (folder/get_content) lista todos los
//    archivos, también los de las subcarpetas.
class MediafirePlugin : public Plugin
{
    Q_OBJECT
public:
    using Plugin::Plugin;
    QString id() const override { return QStringLiteral("mediafire"); }
    QString displayName() const override { return QStringLiteral("MediaFire"); }
    bool canHandle(const QUrl &url) const override;
    bool isCrawler() const override { return true; }
    void crawl(const LinkRequest &request, CrawlFn done) override;
    void check(const LinkRequest &request, CheckFn done) override;
    void resolve(const LinkRequest &request, StatusFn status, ResolveFn done) override;

    // "Download (12.5MB)" -> bytes
    static qint64 parseSize(const QString &text);
    // Enlace directo (downloadNNN.mediafire.com) de la página de un archivo
    static QUrl findDirectLink(const QString &html);
    static QString fileKey(const QUrl &url);
    static QString folderKey(const QUrl &url);

private:
    struct PageInfo {
        bool offline = false;
        bool password = false;
        QString name;
        qint64 size = -1;
        QUrl direct;
    };
    static PageInfo parsePage(const Net::Response &r, const QUrl &source);
    void crawlFolder(const QString &key, const QString &packageName, CrawlFn done);
};
