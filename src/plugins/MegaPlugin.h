#pragma once

#include "Plugin.h"

#include <QJsonArray>
#include <QJsonValue>

// mega.nz sin navegador, con la API pública:
//  - archivos: mega.nz/file/<id>#<clave> (y el formato antiguo #!id!clave)
//  - carpetas: mega.nz/folder/<id>#<clave> (y #F!id!clave), con sus subcarpetas;
//    también .../folder/<id>#<clave>/file/<id> y /folder/<subcarpeta>
// Mega envía los archivos cifrados (AES-128-CTR): se descargan con el motor propio
// (varias conexiones, reanudable) y se descifran al terminar.
class MegaPlugin : public Plugin
{
    Q_OBJECT
public:
    using Plugin::Plugin;
    QString id() const override { return QStringLiteral("mega"); }
    QString displayName() const override { return QStringLiteral("MEGA"); }
    bool canHandle(const QUrl &url) const override;
    bool isCrawler() const override { return true; }
    void crawl(const LinkRequest &request, CrawlFn done) override;
    void check(const LinkRequest &request, CheckFn done) override;
    void resolve(const LinkRequest &request, StatusFn status, ResolveFn done) override;

    struct Link {
        bool valid = false;
        bool folder = false;
        QString id;          // archivo o carpeta pública
        QByteArray key;      // 32 bytes (archivo) o 16 (carpeta)
        QString node;        // archivo dentro de la carpeta (/file/<id>)
        QString subfolder;   // subcarpeta (/folder/<id>)
    };
    static Link parse(const QUrl &url);


private:
    struct Node {
        QString handle;
        QString parent;
        int type = 0;        // 0 archivo, 1 carpeta
        QString name;
        qint64 size = -1;
        QByteArray key;      // clave descifrada (32 bytes archivo, 16 carpeta)
    };
    using ApiFn = std::function<void(const QJsonValue &result, int error)>;
    void api(const QJsonObject &command, const QString &folderId, ApiFn done, int attempt = 0);
    void listFolder(const Link &link, std::function<void(const QList<Node> &nodes, const QString &error)> done);
    static QString errorText(int error);
    static bool isOfflineError(int error);
};
