#pragma once

#include "Plugin.h"

// pixeldrain.com/u/<id> (archivo) y /l/<id> (lista), con su API pública
class PixeldrainPlugin : public Plugin
{
    Q_OBJECT
public:
    using Plugin::Plugin;
    QString id() const override { return QStringLiteral("pixeldrain"); }
    QString displayName() const override { return QStringLiteral("Pixeldrain"); }
    bool canHandle(const QUrl &url) const override;
    bool isCrawler() const override { return true; }
    void crawl(const LinkRequest &request, CrawlFn done) override;
};
