#pragma once

#include "Plugin.h"
#include "core/Net.h"

// mediafire.com/file/<clave>/...: la página trae el enlace directo en el botón de descarga
class MediafirePlugin : public Plugin
{
    Q_OBJECT
public:
    using Plugin::Plugin;
    QString id() const override { return QStringLiteral("mediafire"); }
    QString displayName() const override { return QStringLiteral("MediaFire"); }
    bool canHandle(const QUrl &url) const override;
    void check(const LinkRequest &request, CheckFn done) override;
    void resolve(const LinkRequest &request, StatusFn status, ResolveFn done) override;

    // "Download (12.5MB)" -> bytes
    static qint64 parseSize(const QString &text);

private:
    struct PageInfo {
        bool offline = false;
        QString name;
        qint64 size = -1;
        QUrl direct;
    };
    static PageInfo parsePage(const Net::Response &r, const QUrl &source);
};
