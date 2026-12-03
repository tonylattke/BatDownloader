#pragma once

#include "plugins/Plugin.h"

#include <QHash>
#include <QObject>
#include <QStringList>

class PackageModel;
class PluginRegistry;

struct CrawlOptions {
    QString folder;       // carpeta base ("" = la de las opciones)
    QString packageName;  // fuerza el nombre de paquete
    QString password;
    QString comment;
    bool extract = true;
    bool autoStart = false; // pasar directamente a Descargas y empezar
};

// Convierte texto pegado en paquetes del Capturador de Enlaces:
//  1. separa las URLs;
//  2. los contenedores (filecrypt, carpetas de gofile, posts de Instagram...) se
//     rastrean de forma recursiva;
//  3. los archivos se agrupan en paquetes (part1.rar, part2.rar... juntos);
//  4. se comprueba si cada enlace está en línea (4 a la vez).
class LinkCrawler : public QObject
{
    Q_OBJECT
public:
    LinkCrawler(PluginRegistry *registry, PackageModel *grabber, QObject *parent = nullptr);

    void addText(const QString &text, const CrawlOptions &options = {});
    void addUrls(const QStringList &urls, const CrawlOptions &options = {});
    void addCrawled(const QList<CrawledLink> &links, const CrawlOptions &options = {});
    void recheck(const QList<DownloadLink *> &links);
    int pending() const { return m_pending; }

    // Une los enlaces repetidos de un paquete (mismo archivo en otro hoster) como mirrors
    static void mergeMirrors(PackageModel *model, FilePackage *package);

Q_SIGNALS:
    void busyChanged(int pendingCrawls, int pendingChecks);
    void message(const QString &text);
    void autoStartRequested(const QList<FilePackage *> &packages);

private:
    void crawlUrl(const CrawledLink &link, const CrawlOptions &options, int depth);
    void addLinks(const QList<CrawledLink> &links, const CrawlOptions &options);
    void runChecks();
    void notifyBusy();

    PluginRegistry *m_registry;
    PackageModel *m_grabber;
    int m_pending = 0;
    QStringList m_checkQueue; // ids de enlace
    int m_checking = 0;
};
