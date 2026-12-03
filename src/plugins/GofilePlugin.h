#pragma once

#include "Plugin.h"

#include <functional>

// gofile.io/d/<id>: carpeta con uno o varios archivos. Usa la API con una
// cuenta de invitado; si la API cambia (pasa a menudo), el enlace se abre en
// el navegador integrado para descargarlo desde la página.
class GofilePlugin : public Plugin
{
    Q_OBJECT
public:
    using Plugin::Plugin;
    QString id() const override { return QStringLiteral("gofile"); }
    QString displayName() const override { return QStringLiteral("Gofile"); }
    bool canHandle(const QUrl &url) const override;
    bool isCrawler() const override { return true; }
    void crawl(const LinkRequest &request, CrawlFn done) override;

private:
    void ensureToken(std::function<void(bool ok)> next);
    void fetchWebsiteToken(int attempt, std::function<void()> next);
    void listFolder(const QString &contentId, const QString &packageName, int depth, CrawlFn done);
    QString m_token;
    QString m_websiteToken;
};
