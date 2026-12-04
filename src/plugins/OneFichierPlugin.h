#pragma once

#include "Plugin.h"

// 1fichier.com (y sus dominios alternativos) en modo gratuito, sin navegador:
// se envía el formulario de descarga de la página (dl_no_ssl=on) y la respuesta
// trae el enlace "Start your download". Sin cuenta: una descarga a la vez, una
// sola conexión, y a veces hay que esperar unos minutos entre archivos.
class OneFichierPlugin : public Plugin
{
    Q_OBJECT
public:
    using Plugin::Plugin;
    QString id() const override { return QStringLiteral("1fichier"); }
    QString displayName() const override { return QStringLiteral("1fichier"); }
    bool canHandle(const QUrl &url) const override;
    int maxParallel() const override { return 1; }
    void check(const LinkRequest &request, CheckFn done) override;
    void resolve(const LinkRequest &request, StatusFn status, ResolveFn done) override;

    static QStringList hosts();
    // https://1fichier.com/?<id>
    static QUrl normalize(const QUrl &url);

    struct PageState {
        bool offline = false;
        bool premiumOnly = false;
        int waitSeconds = 0;     // hay que esperar antes de la siguiente descarga
        QString name;
        qint64 size = -1;
    };
    static PageState parseState(const QString &html);
};
