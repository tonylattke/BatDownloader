#include "PixeldrainPlugin.h"

#include "core/LinkUtils.h"
#include "core/Net.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace {
QString apiBase(const QUrl &url)
{
    return QStringLiteral("https://%1/api").arg(url.host().toLower());
}

CrawledLink fileLink(const QUrl &source, const QJsonObject &f, const QString &packageName)
{
    CrawledLink link;
    const QString id = f.value(QStringLiteral("id")).toString();
    link.url = QStringLiteral("%1/file/%2?download").arg(apiBase(source), id);
    link.name = f.value(QStringLiteral("name")).toString();
    link.size = qint64(f.value(QStringLiteral("size")).toDouble(-1));
    link.availability = Availability::Online;
    link.pluginId = QStringLiteral("direct");
    link.packageName = packageName;
    return link;
}
} // namespace

bool PixeldrainPlugin::canHandle(const QUrl &url) const
{
    const QString host = LinkUtils::hostOf(url);
    if (host != QStringLiteral("pixeldrain.com") && host != QStringLiteral("pixeldrain.net"))
        return false;
    const QString path = url.path();
    return path.startsWith(QStringLiteral("/u/")) || path.startsWith(QStringLiteral("/l/"));
}

void PixeldrainPlugin::crawl(const LinkRequest &request, CrawlFn done)
{
    const QString kind = request.url.path().section(QLatin1Char('/'), 1, 1);
    const QString id = request.url.path().section(QLatin1Char('/'), 2, 2);
    if (id.isEmpty()) {
        done({}, tr("Enlace de pixeldrain no válido"));
        return;
    }
    const QUrl source = request.url;
    if (kind == QStringLiteral("l")) {
        Net::get(QUrl(QStringLiteral("%1/list/%2").arg(apiBase(source), id)), this,
                 [source, request, done](const Net::Response &r) {
                     const QJsonObject o = QJsonDocument::fromJson(r.body).object();
                     if (!r.ok() || o.value(QStringLiteral("success")).toBool(true) == false) {
                         done({}, r.status == 404 ? tr("La lista no existe") : tr("Pixeldrain no respondió (%1)").arg(r.status));
                         return;
                     }
                     const QString title = request.packageName.isEmpty() ? o.value(QStringLiteral("title")).toString()
                                                                        : request.packageName;
                     QList<CrawledLink> links;
                     for (const QJsonValue &v : o.value(QStringLiteral("files")).toArray())
                         links << fileLink(source, v.toObject(), title);
                     done(links, {});
                 });
        return;
    }
    Net::get(QUrl(QStringLiteral("%1/file/%2/info").arg(apiBase(source), id)), this,
             [source, request, done](const Net::Response &r) {
                 if (r.status == 404) {
                     CrawledLink gone;
                     gone.url = source.toString();
                     gone.name = request.name.isEmpty() ? source.toString() : request.name;
                     gone.availability = Availability::Offline;
                     gone.pluginId = QStringLiteral("direct");
                     done({gone}, {});
                     return;
                 }
                 const QJsonObject o = QJsonDocument::fromJson(r.body).object();
                 if (!r.ok() || o.isEmpty()) {
                     done({}, tr("Pixeldrain no respondió (%1)").arg(r.status));
                     return;
                 }
                 done({fileLink(source, o, request.packageName)}, {});
             });
}
