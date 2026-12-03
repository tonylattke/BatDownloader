#pragma once

#include "Plugin.h"

// Cualquier URL http(s) que sea directamente un archivo. Es el último recurso:
// si la URL resulta ser una página web, el enlace pasa al navegador integrado.
class DirectHttpPlugin : public Plugin
{
    Q_OBJECT
public:
    using Plugin::Plugin;
    QString id() const override { return QStringLiteral("direct"); }
    QString displayName() const override { return tr("Descarga directa"); }
    bool canHandle(const QUrl &url) const override;
    void check(const LinkRequest &request, CheckFn done) override;
    void resolve(const LinkRequest &request, StatusFn status, ResolveFn done) override;

    static QVariantMap headersOf(const LinkRequest &request);
};
