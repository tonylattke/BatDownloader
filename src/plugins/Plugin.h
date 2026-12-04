#pragma once

#include <atomic>
#include <functional>

#include "core/DownloadLink.h"

#include <QList>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVariantMap>

#include <functional>

// Lo que un plugin necesita saber de un enlace
struct LinkRequest {
    QString id;          // id del enlace (o de la petición de rastreo)
    QUrl url;
    QString name;
    QString folder;
    QString packageName;
    QVariantMap extra;
};

// Resultado de comprobar si un enlace está en línea (Capturador de Enlaces)
struct CheckResult {
    Availability availability = Availability::Unknown;
    QString name;
    qint64 size = -1;
    QString error;
};

// Enlace encontrado al rastrear un contenedor (filecrypt, carpeta de gofile, post de Instagram...)
struct CrawledLink {
    QString url;
    QString name;
    qint64 size = -1;
    Availability availability = Availability::Unknown;
    QString pluginId;     // fuerza el plugin que lo descargará ("direct", "media"...)
    QVariantMap extra;
    QString packageName;
    QString password;
    QString comment;
};

// Trabajo sobre el archivo descargado (en otro hilo): lee input, escribe output y
// devuelve "" si todo fue bien o el error. done = bytes procesados; si cancel se
// activa, debe terminar cuanto antes (devolviendo cualquier error).
using PostProcessFn = std::function<QString(const QString &input, const QString &output, std::atomic<qint64> *done,
                                            const std::atomic<bool> *cancel)>;

// Cómo descargar un enlace
struct ResolveResult {
    enum Kind {
        Http,     // URL directa para el motor HTTP propio
        Process,  // programa externo (yt-dlp)
        Browser,  // la descarga sigue dentro del navegador integrado
        Wait,     // el hoster pide esperar waitSeconds
        Offline,
        Error,
    };
    Kind kind = Error;
    QUrl url;
    QVariantMap headers;
    QString fileName;
    bool rejectHtml = false;
    int maxChunks = -1;                  // -1 = el de las opciones
    QString program;
    QStringList arguments;
    QPointer<QObject> browserDownload;   // QWebEngineDownloadRequest aceptado
    int waitSeconds = 0;
    QString error;
    bool retryable = true;
    // Http: se ejecuta en otro hilo al terminar la descarga, antes de renombrar el
    // archivo (p. ej. descifrar Mega). Ver PostProcessFn.
    PostProcessFn postProcess;
    QString postProcessLabel;   // "Descifrando..."

    static ResolveResult http(const QUrl &url, const QString &fileName = {}, const QVariantMap &headers = {})
    {
        ResolveResult r;
        r.kind = Http;
        r.url = url;
        r.fileName = fileName;
        r.headers = headers;
        return r;
    }
    static ResolveResult failure(const QString &error, bool retryable = true)
    {
        ResolveResult r;
        r.kind = Error;
        r.error = error;
        r.retryable = retryable;
        return r;
    }
    static ResolveResult offline(const QString &error = {})
    {
        ResolveResult r;
        r.kind = Offline;
        r.error = error;
        r.retryable = false;
        return r;
    }
};

using StatusFn = std::function<void(LinkState state, const QString &text)>;
using ResolveFn = std::function<void(const ResolveResult &)>;
using CheckFn = std::function<void(const CheckResult &)>;
using CrawlFn = std::function<void(const QList<CrawledLink> &links, const QString &error)>;

// Un plugin reconoce URLs y sabe:
//  - rastrearlas, si son contenedores (devuelven más enlaces), o
//  - comprobarlas y resolverlas, si son archivos.
class Plugin : public QObject
{
    Q_OBJECT
public:
    using QObject::QObject;

    virtual QString id() const = 0;
    virtual QString displayName() const = 0;
    virtual bool canHandle(const QUrl &url) const = 0;
    virtual bool isCrawler() const { return false; }
    // Necesita que el usuario intervenga en el navegador (se resuelve de uno en uno)
    virtual bool needsUser() const { return false; }
    // Máximo de descargas a la vez con este plugin (0 = sin límite propio)
    virtual int maxParallel() const { return 0; }

    virtual void crawl(const LinkRequest &request, CrawlFn done)
    {
        Q_UNUSED(request)
        done({}, tr("Este plugin no rastrea enlaces"));
    }
    virtual void check(const LinkRequest &request, CheckFn done)
    {
        Q_UNUSED(request)
        done(CheckResult{});
    }
    virtual void resolve(const LinkRequest &request, StatusFn status, ResolveFn done)
    {
        Q_UNUSED(request)
        Q_UNUSED(status)
        done(ResolveResult::failure(tr("Este plugin no descarga archivos"), false));
    }
    // Abandona una resolución en curso (el usuario detuvo el enlace)
    virtual void cancel(const QString &requestId) { Q_UNUSED(requestId) }
};
