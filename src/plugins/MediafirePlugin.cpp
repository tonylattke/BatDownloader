#include "MediafirePlugin.h"

#include "core/LinkUtils.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QRegularExpression>
#include <QTextDocumentFragment>
#include <QUrlQuery>

#include <memory>

namespace {
const QString kApi = QStringLiteral("https://www.mediafire.com/api/1.5/");

QUrl apiUrl(const QString &call, const QList<QPair<QString, QString>> &params)
{
    QUrl url(kApi + call);
    QUrlQuery q;
    for (const auto &p : params)
        q.addQueryItem(p.first, p.second);
    q.addQueryItem(QStringLiteral("response_format"), QStringLiteral("json"));
    url.setQuery(q);
    return url;
}

// {"response": {..., "result": "Success"}} -> el objeto response ("" si error)
QJsonObject apiResponse(const Net::Response &r, int *errorCode = nullptr)
{
    const QJsonObject resp = QJsonDocument::fromJson(r.body).object().value(QStringLiteral("response")).toObject();
    if (errorCode)
        *errorCode = resp.value(QStringLiteral("error")).toInt();
    if (resp.value(QStringLiteral("result")).toString() != QStringLiteral("Success"))
        return {};
    return resp;
}

qint64 jsonSize(const QJsonValue &v)
{
    if (v.isString())
        return v.toString().toLongLong();
    return v.isDouble() ? qint64(v.toDouble()) : -1;
}

QString htmlText(const QString &html)
{
    return QTextDocumentFragment::fromHtml(html).toPlainText().trimmed();
}

CrawledLink linkFromFileInfo(const QJsonObject &f, const QString &packageName)
{
    CrawledLink link;
    const QString key = f.value(QStringLiteral("quickkey")).toString();
    const QString name = f.value(QStringLiteral("filename")).toString();
    QString page = f.value(QStringLiteral("links")).toObject().value(QStringLiteral("normal_download")).toString();
    if (page.isEmpty())
        page = QStringLiteral("https://www.mediafire.com/file/%1/%2/file")
                   .arg(key, QString::fromLatin1(QUrl::toPercentEncoding(name)));
    link.url = page;
    link.name = LinkUtils::sanitizeFileName(name);
    link.size = jsonSize(f.value(QStringLiteral("size")));
    link.availability = Availability::Online;
    link.pluginId = QStringLiteral("mediafire");
    link.packageName = packageName;
    link.extra.insert(QStringLiteral("nameFromCrawler"), true);
    return link;
}
} // namespace

bool MediafirePlugin::canHandle(const QUrl &url) const
{
    const QString host = LinkUtils::hostOf(url);
    if (host != QStringLiteral("mediafire.com") && host != QStringLiteral("app.mediafire.com"))
        return false;
    return !fileKey(url).isEmpty() || !folderKey(url).isEmpty();
}

QString MediafirePlugin::fileKey(const QUrl &url)
{
    static const QRegularExpression re(QStringLiteral(R"(^/(?:file|file_premium|view|download)/([A-Za-z0-9]+))"));
    const auto m = re.match(url.path());
    if (m.hasMatch())
        return m.captured(1);
    // Formato antiguo: mediafire.com/?clave o /download.php?clave
    const QString q = url.query();
    if ((url.path() == QStringLiteral("/") || url.path() == QStringLiteral("/download.php") || url.path().isEmpty())
        && QRegularExpression(QStringLiteral("^[A-Za-z0-9]{8,20}$")).match(q).hasMatch())
        return q;
    return {};
}

QString MediafirePlugin::folderKey(const QUrl &url)
{
    static const QRegularExpression re(QStringLiteral(R"(^/folder/([A-Za-z0-9]+))"));
    const auto m = re.match(url.path());
    if (m.hasMatch())
        return m.captured(1);
    // app.mediafire.com/<clave> o mediafire.com/#<clave>
    if (LinkUtils::hostOf(url) == QStringLiteral("app.mediafire.com")) {
        const QString k = url.path().section(QLatin1Char('/'), 1, 1);
        if (!k.isEmpty())
            return k;
    }
    if (url.path() == QStringLiteral("/") && !url.fragment().isEmpty())
        return url.fragment();
    return {};
}

qint64 MediafirePlugin::parseSize(const QString &text)
{
    static const QRegularExpression re(QStringLiteral(R"((\d+(?:[.,]\d+)?)\s*([KMGT]?)i?B)"),
                                       QRegularExpression::CaseInsensitiveOption);
    const auto m = re.match(text);
    if (!m.hasMatch())
        return -1;
    double value = m.captured(1).replace(QLatin1Char(','), QLatin1Char('.')).toDouble();
    const QString unit = m.captured(2).toUpper();
    const int power = unit == QStringLiteral("K") ? 1 : unit == QStringLiteral("M") ? 2 : unit == QStringLiteral("G") ? 3
                                                     : unit == QStringLiteral("T") ? 4 : 0;
    for (int i = 0; i < power; ++i)
        value *= 1024.0;
    return qint64(value);
}

QUrl MediafirePlugin::findDirectLink(const QString &html)
{
    auto valid = [](const QString &u) {
        const QUrl url(u);
        return url.isValid() && url.scheme().startsWith(QStringLiteral("http"))
               && LinkUtils::hostOf(url).endsWith(QStringLiteral("mediafire.com"))
               && !url.path().startsWith(QStringLiteral("/file/")) && !url.path().startsWith(QStringLiteral("/folder/"));
    };
    // 1. El botón de descarga: <a ... id="downloadButton" href="..." data-scrambled-url="...">
    static const QRegularExpression button(QStringLiteral(R"(<a\b[^>]*\bid=["']downloadButton["'][^>]*>)"),
                                           QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression href(QStringLiteral(R"(\bhref=["']([^"']+)["'])"));
    static const QRegularExpression scrambled(QStringLiteral(R"(\bdata-scrambled-url=["']([^"']+)["'])"));
    QRegularExpressionMatch m = button.match(html);
    if (m.hasMatch()) {
        const QString tag = m.captured(0);
        QRegularExpressionMatch h = href.match(tag);
        if (h.hasMatch()) {
            const QString u = htmlText(h.captured(1));
            if (valid(u))
                return QUrl(u);
        }
        QRegularExpressionMatch s = scrambled.match(tag);
        if (s.hasMatch()) {
            const QString u = QString::fromUtf8(QByteArray::fromBase64(s.captured(1).toLatin1()));
            if (valid(u))
                return QUrl(u);
        }
    }
    // 2. data-scrambled-url en cualquier sitio
    auto it = scrambled.globalMatch(html);
    while (it.hasNext()) {
        const QString u = QString::fromUtf8(QByteArray::fromBase64(it.next().captured(1).toLatin1()));
        if (valid(u))
            return QUrl(u);
    }
    // 3. Cualquier enlace a downloadNNN.mediafire.com
    static const QRegularExpression any(QStringLiteral(R"((https?://download\d*\.mediafire\.com/[^"'\s<>\\]+))"),
                                        QRegularExpression::CaseInsensitiveOption);
    m = any.match(html);
    if (m.hasMatch())
        return QUrl(htmlText(m.captured(1)));
    return {};
}

MediafirePlugin::PageInfo MediafirePlugin::parsePage(const Net::Response &r, const QUrl &source)
{
    PageInfo info;
    const QString html = r.text();
    if (r.status == 404 || r.finalUrl.path().contains(QStringLiteral("error.php"))
        || html.contains(QStringLiteral("File Removed for Violation")) || html.contains(QStringLiteral("has been removed"))
        || html.contains(QStringLiteral("Invalid or Deleted File"))) {
        info.offline = true;
        return info;
    }
    if (html.contains(QStringLiteral("password_protected")) || html.contains(QStringLiteral("name=\"downloadp\"")))
        info.password = true;
    info.direct = findDirectLink(html);
    static const QRegularExpression name(QStringLiteral(R"(<div class="filename">\s*([^<]+?)\s*</div>)"));
    static const QRegularExpression ogTitle(QStringLiteral(R"re(<meta property="og:title" content="([^"]+)")re"));
    QRegularExpressionMatch m;
    if ((m = name.match(html)).hasMatch() || (m = ogTitle.match(html)).hasMatch())
        info.name = LinkUtils::sanitizeFileName(htmlText(m.captured(1)));
    if (info.name.isEmpty()) {
        // /file/<clave>/<nombre>/file
        const QStringList parts = source.path().split(QLatin1Char('/'), Qt::SkipEmptyParts);
        if (parts.size() >= 3)
            info.name = LinkUtils::sanitizeFileName(QUrl::fromPercentEncoding(parts[2].toUtf8()));
    }
    static const QRegularExpression size(QStringLiteral(R"(Download\s*\(([^)]+)\))"));
    if ((m = size.match(html)).hasMatch())
        info.size = parseSize(m.captured(1));
    return info;
}

void MediafirePlugin::crawl(const LinkRequest &request, CrawlFn done)
{
    const QUrl source = request.url;
    const QString folder = folderKey(source);
    if (!folder.isEmpty()) {
        // Nombre de la carpeta para el paquete y después su contenido
        Net::get(apiUrl(QStringLiteral("folder/get_info.php"), {{QStringLiteral("folder_key"), folder}}), this,
                 [this, folder, request, done](const Net::Response &r) {
                     QString name = request.packageName;
                     if (name.isEmpty())
                         name = apiResponse(r).value(QStringLiteral("folder_info")).toObject().value(QStringLiteral("name")).toString();
                     if (name.isEmpty())
                         name = QStringLiteral("MediaFire %1").arg(folder);
                     crawlFolder(folder, name, done);
                 });
        return;
    }
    const QString key = fileKey(source);
    Net::get(apiUrl(QStringLiteral("file/get_info.php"), {{QStringLiteral("quick_key"), key}}), this,
             [source, request, done](const Net::Response &r) {
                 int error = 0;
                 const QJsonObject resp = apiResponse(r, &error);
                 const QJsonObject info = resp.value(QStringLiteral("file_info")).toObject();
                 if (!info.isEmpty()) {
                     CrawledLink link = linkFromFileInfo(info, request.packageName);
                     link.url = source.toString(); // se conserva el enlace original
                     done({link}, {});
                     return;
                 }
                 CrawledLink link;
                 link.url = source.toString();
                 link.name = request.name;
                 link.pluginId = QStringLiteral("mediafire");
                 link.packageName = request.packageName;
                 // 110: clave no válida o archivo borrado
                 link.availability = r.ok() && (error == 110 || error == 111) ? Availability::Offline : Availability::Unknown;
                 done({link}, {});
             });
}

void MediafirePlugin::crawlFolder(const QString &rootKey, const QString &packageName, CrawlFn done)
{
    // Recorre la carpeta y sus subcarpetas (en paralelo), por trozos de 1000
    struct State {
        QList<CrawledLink> links;
        int pending = 0;
        QString error;
    };
    auto state = std::make_shared<State>();
    auto self = QPointer<MediafirePlugin>(this);
    auto finishOne = [state, done] {
        if (--state->pending > 0)
            return;
        done(state->links, state->links.isEmpty() ? state->error : QString());
    };
    // std::function para poder llamarse a sí misma
    auto fetch = std::make_shared<std::function<void(QString, QString, int, int)>>();
    // Referencia débil a sí misma (sin ciclo); las peticiones en curso la mantienen viva
    std::weak_ptr<std::function<void(QString, QString, int, int)>> weak = fetch;
    *fetch = [self, state, finishOne, weak, packageName](QString key, QString type, int chunk, int depth) {
        auto fetch = weak.lock();
        if (!self || !fetch)
            return;
        ++state->pending;
        const QUrl url = apiUrl(QStringLiteral("folder/get_content.php"),
                                {{QStringLiteral("folder_key"), key}, {QStringLiteral("content_type"), type},
                                 {QStringLiteral("chunk"), QString::number(chunk)}, {QStringLiteral("chunk_size"), QStringLiteral("1000")}});
        Net::get(url, self, [state, finishOne, fetch, key, type, chunk, depth, packageName](const Net::Response &r) {
            int error = 0;
            const QJsonObject content = apiResponse(r, &error).value(QStringLiteral("folder_content")).toObject();
            if (content.isEmpty()) {
                state->error = r.ok() ? tr("La carpeta de MediaFire no existe o es privada")
                                      : tr("La API de MediaFire no respondió (%1)").arg(r.status);
                finishOne();
                return;
            }
            if (type == QStringLiteral("files")) {
                for (const QJsonValue &v : content.value(QStringLiteral("files")).toArray())
                    state->links << linkFromFileInfo(v.toObject(), packageName);
            } else if (depth < 8) {
                for (const QJsonValue &v : content.value(QStringLiteral("folders")).toArray()) {
                    const QString sub = v.toObject().value(QStringLiteral("folderkey")).toString();
                    if (!sub.isEmpty()) {
                        (*fetch)(sub, QStringLiteral("files"), 1, depth + 1);
                        (*fetch)(sub, QStringLiteral("folders"), 1, depth + 1);
                    }
                }
            }
            if (content.value(QStringLiteral("more_chunks")).toString() == QStringLiteral("yes"))
                (*fetch)(key, type, chunk + 1, depth);
            finishOne();
        });
    };
    ++state->pending; // se suelta al final: así no termina antes de lanzar las dos primeras
    (*fetch)(rootKey, QStringLiteral("files"), 1, 0);
    (*fetch)(rootKey, QStringLiteral("folders"), 1, 0);
    finishOne();
}

void MediafirePlugin::check(const LinkRequest &request, CheckFn done)
{
    const QUrl source = request.url;
    const QString key = fileKey(source);
    Net::get(apiUrl(QStringLiteral("file/get_info.php"), {{QStringLiteral("quick_key"), key}}), this,
             [this, done, source](const Net::Response &r) {
                 int error = 0;
                 const QJsonObject info = apiResponse(r, &error).value(QStringLiteral("file_info")).toObject();
                 if (!info.isEmpty()) {
                     CheckResult result;
                     result.name = info.value(QStringLiteral("filename")).toString();
                     result.size = jsonSize(info.value(QStringLiteral("size")));
                     result.availability = Availability::Online;
                     done(result);
                     return;
                 }
                 if (r.ok() && (error == 110 || error == 111)) {
                     CheckResult result;
                     result.availability = Availability::Offline;
                     done(result);
                     return;
                 }
                 // Sin API: se mira la página
                 Net::get(source, this, [done, source](const Net::Response &page) {
                     const PageInfo info = parsePage(page, source);
                     CheckResult result;
                     result.name = info.name;
                     result.size = info.size;
                     result.availability = info.offline ? Availability::Offline
                                           : page.ok()  ? Availability::Online
                                                        : Availability::Unknown;
                     done(result);
                 });
             });
}

void MediafirePlugin::resolve(const LinkRequest &request, StatusFn status, ResolveFn done)
{
    Q_UNUSED(status)
    const QUrl source = request.url;
    const QString name = request.name;
    Net::get(source, this, [done, source, name](const Net::Response &r) {
        const PageInfo info = parsePage(r, source);
        if (info.offline) {
            done(ResolveResult::offline());
            return;
        }
        if (!info.direct.isValid()) {
            if (info.password) {
                done(ResolveResult::failure(tr("El archivo de MediaFire está protegido con contraseña"), false));
                return;
            }
            // Puede ser un fallo puntual de la página: se reintenta (nunca al navegador)
            done(ResolveResult::failure(r.ok() ? tr("No se encontró el botón de descarga de MediaFire")
                                               : tr("MediaFire no respondió (%1)").arg(r.status)));
            return;
        }
        ResolveResult result = ResolveResult::http(info.direct, name.isEmpty() ? info.name : name,
                                                   {{QStringLiteral("Referer"), source.toString()}});
        result.rejectHtml = true;
        done(result);
    });
}
