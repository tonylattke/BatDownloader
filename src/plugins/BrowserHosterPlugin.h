#pragma once

#include "Plugin.h"

#include <QHash>

// Hosters gratis (Rapidgator, 1fichier, DDownload, Katfile, Nitroflare, Mega...).
// La página se abre en el navegador integrado; el usuario pulsa "Free download",
// resuelve el captcha y espera. Cuando la página inicia la descarga, se captura:
//  - si es http(s), se cancela en el navegador y se pasa al motor propio
//    (reanudable, con las mismas cookies y User-Agent);
//  - si no (blob de Mega), se deja que el navegador la termine.
class BrowserHosterPlugin : public Plugin
{
    Q_OBJECT
public:
    explicit BrowserHosterPlugin(QObject *parent = nullptr);
    QString id() const override { return QStringLiteral("browser"); }
    QString displayName() const override { return tr("Hoster gratis (navegador)"); }
    bool canHandle(const QUrl &url) const override;
    bool needsUser() const override { return true; }
    void check(const LinkRequest &request, CheckFn done) override;
    void resolve(const LinkRequest &request, StatusFn status, ResolveFn done) override;
    void cancel(const QString &requestId) override;

    static QStringList knownHosts();

private:
    QHash<QString, ResolveFn> m_pending;
};
