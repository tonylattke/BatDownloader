#pragma once

#include "Plugin.h"

// jcorebox.com sin navegador:
//  - carpetas (/c/<código>): se listan sus archivos (y subcarpetas) desde la página;
//  - archivos (/f/<código>): la página trae un token; un POST a /f/<código>/download
//    con ese token devuelve el enlace temporal directo (dl.jcorebox.com). La cuenta
//    atrás de la página es solo visual: el servidor no la exige.
class JCoreBoxPlugin : public Plugin
{
    Q_OBJECT
public:
    using Plugin::Plugin;
    QString id() const override { return QStringLiteral("jcorebox"); }
    QString displayName() const override { return QStringLiteral("JCoreBox"); }
    bool canHandle(const QUrl &url) const override;
    bool isCrawler() const override { return true; }
    void crawl(const LinkRequest &request, CrawlFn done) override;
    void check(const LinkRequest &request, CheckFn done) override;
    void resolve(const LinkRequest &request, StatusFn status, ResolveFn done) override;

    struct Entry {
        QString url;
        QString name;
        qint64 size = -1;
        bool folder = false;
    };
    struct FolderPage {
        QString title;
        QList<Entry> entries;
        QStringList pages;   // otras páginas de la misma carpeta
    };
    static FolderPage parseFolder(const QString &html, const QUrl &base);

    struct FilePage {
        bool offline = false;
        QString name;
        qint64 size = -1;
        QUrl action;          // /f/<código>/download
        QList<QPair<QString, QString>> fields;  // token y demás campos ocultos
    };
    static FilePage parseFile(const QString &html);

private:
    void crawlFolder(const QUrl &url, const QString &packageName, CrawlFn done);
};
