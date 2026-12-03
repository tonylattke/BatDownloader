#pragma once

#include "plugins/Plugin.h"

#include <QHash>
#include <QPointer>

class ClickNLoadServer;
struct CnlPackage;
class FilecryptSession;

// filecrypt.cc/Container/<id>.html
// El contenedor se abre en el navegador integrado; el usuario pasa Cloudflare y
// el captcha (y escribe la contraseña si la tiene). Después se recogen los
// enlaces por tres vías, la primera que funcione:
//   1. los datos de Click'n'Load que trae la página (se descifran aquí);
//   2. el envío de Click'n'Load si el usuario pulsa el botón (servidor 9666);
//   3. cada botón de enlace (/Link/<id>.html) en una página oculta, capturando
//      la redirección final al hoster.
class FilecryptPlugin : public Plugin
{
    Q_OBJECT
public:
    explicit FilecryptPlugin(ClickNLoadServer *cnl, QObject *parent = nullptr);
    QString id() const override { return QStringLiteral("filecrypt"); }
    QString displayName() const override { return QStringLiteral("filecrypt"); }
    bool canHandle(const QUrl &url) const override;
    bool isCrawler() const override { return true; }
    bool needsUser() const override { return true; }
    void crawl(const LinkRequest &request, CrawlFn done) override;

    // Un envío de Click'n'Load: si lo espera un contenedor abierto, se lo queda
    bool consumeClickNLoad(const CnlPackage &package);

private:
    // Cada sesión se quita del mapa al destruirse (ver crawl)
    QHash<QString, FilecryptSession *> m_sessions;
};
