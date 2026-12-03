#include "GofilePlugin.h"

#include "core/Net.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSharedPointer>

bool GofilePlugin::canHandle(const QUrl &url) const
{
    const QString host = url.host().toLower();
    return (host == QStringLiteral("gofile.io") || host.endsWith(QStringLiteral(".gofile.io")))
           && url.path().startsWith(QStringLiteral("/d/"));
}

void GofilePlugin::ensureToken(std::function<void(bool)> next)
{
    if (!m_token.isEmpty() && !m_websiteToken.isEmpty()) {
        next(true);
        return;
    }
    auto afterWt = [this, next] {
        if (!m_token.isEmpty()) {
            next(true);
            return;
        }
        Net::post(QUrl(QStringLiteral("https://api.gofile.io/accounts")), "{}", "application/json", this,
                  [this, next](const Net::Response &r) {
                      const QJsonObject o = QJsonDocument::fromJson(r.body).object();
                      m_token = o.value(QStringLiteral("data")).toObject().value(QStringLiteral("token")).toString();
                      next(!m_token.isEmpty());
                  });
    };
    if (m_websiteToken.isEmpty())
        fetchWebsiteToken(0, afterWt);
    else
        afterWt();
}

void GofilePlugin::fetchWebsiteToken(int attempt, std::function<void()> next)
{
    // El "website token" está en el JavaScript de la web y cambia de archivo de vez en cuando
    static const QStringList scripts = {QStringLiteral("https://gofile.io/dist/js/global.js"),
                                        QStringLiteral("https://gofile.io/dist/js/config.js"),
                                        QStringLiteral("https://gofile.io/dist/js/alljs.js")};
    if (attempt >= scripts.size()) {
        m_websiteToken = QStringLiteral("4fd6sg89d7s6");
        next();
        return;
    }
    Net::get(QUrl(scripts[attempt]), this, [this, attempt, next](const Net::Response &r) {
        static const QRegularExpression re(QStringLiteral(R"(\bwt\b\s*[:=]\s*["']([A-Za-z0-9]{6,})["'])"));
        const auto m = re.match(r.text());
        if (m.hasMatch()) {
            m_websiteToken = m.captured(1);
            next();
            return;
        }
        fetchWebsiteToken(attempt + 1, next);
    });
}

void GofilePlugin::crawl(const LinkRequest &request, CrawlFn done)
{
    const QString contentId = request.url.path().section(QLatin1Char('/'), 2, 2);
    auto fallback = [request, done](const QString &why) {
        // Sin API: se descarga desde la página en el navegador integrado
        CrawledLink link;
        link.url = request.url.toString();
        link.pluginId = QStringLiteral("browser");
        link.availability = Availability::NeedsBrowser;
        link.name = request.name.isEmpty() ? QStringLiteral("gofile %1").arg(request.url.path().section(QLatin1Char('/'), 2, 2)) : request.name;
        link.comment = why;
        done({link}, {});
    };
    if (contentId.isEmpty()) {
        done({}, tr("Enlace de gofile no válido"));
        return;
    }
    ensureToken([this, contentId, request, done, fallback](bool ok) {
        if (!ok) {
            fallback(tr("La API de gofile no respondió"));
            return;
        }
        listFolder(contentId, request.packageName, 0, [fallback, done](const QList<CrawledLink> &links, const QString &error) {
            if (links.isEmpty())
                fallback(error);
            else
                done(links, {});
        });
    });
}

void GofilePlugin::listFolder(const QString &contentId, const QString &packageName, int depth, CrawlFn done)
{
    QUrl url(QStringLiteral("https://api.gofile.io/contents/%1").arg(contentId));
    url.setQuery(QStringLiteral("wt=%1&cache=true&sortField=name&sortDirection=1").arg(m_websiteToken));
    const QVariantMap headers{{QStringLiteral("Authorization"), QStringLiteral("Bearer ") + m_token},
                              {QStringLiteral("X-Website-Token"), m_websiteToken},
                              {QStringLiteral("Origin"), QStringLiteral("https://gofile.io")},
                              {QStringLiteral("Referer"), QStringLiteral("https://gofile.io/")}};
    Net::get(url, this, [this, packageName, depth, done](const Net::Response &r) {
        const QJsonObject o = QJsonDocument::fromJson(r.body).object();
        if (o.value(QStringLiteral("status")).toString() != QStringLiteral("ok")) {
            const QString status = o.value(QStringLiteral("status")).toString();
            if (status == QStringLiteral("error-notFound")) {
                done({}, tr("La carpeta de gofile no existe"));
                return;
            }
            // Token caducado: se pide otro la próxima vez
            m_websiteToken.clear();
            done({}, status.isEmpty() ? tr("Respuesta inesperada de gofile") : status);
            return;
        }
        const QJsonObject data = o.value(QStringLiteral("data")).toObject();
        const QString folderName = packageName.isEmpty() ? data.value(QStringLiteral("name")).toString() : packageName;
        const QJsonObject children = data.value(QStringLiteral("children")).toObject();
        QList<CrawledLink> links;
        QStringList subfolders;
        for (auto it = children.begin(); it != children.end(); ++it) {
            const QJsonObject c = it.value().toObject();
            if (c.value(QStringLiteral("type")).toString() == QStringLiteral("folder")) {
                subfolders << c.value(QStringLiteral("id")).toString();
                continue;
            }
            CrawledLink link;
            link.url = c.value(QStringLiteral("link")).toString();
            link.name = c.value(QStringLiteral("name")).toString();
            link.size = qint64(c.value(QStringLiteral("size")).toDouble(-1));
            link.availability = Availability::Online;
            link.pluginId = QStringLiteral("direct");
            link.packageName = folderName;
            // Los servidores de gofile piden la cookie de la cuenta
            link.extra.insert(QStringLiteral("headers"),
                              QVariantMap{{QStringLiteral("Cookie"), QStringLiteral("accountToken=") + m_token},
                                          {QStringLiteral("Referer"), QStringLiteral("https://gofile.io/")}});
            if (!link.url.isEmpty())
                links << link;
        }
        if (subfolders.isEmpty() || depth >= 3) {
            done(links, {});
            return;
        }
        // Subcarpetas, una detrás de otra
        auto collected = QSharedPointer<QList<CrawledLink>>::create(links);
        auto remaining = QSharedPointer<QStringList>::create(subfolders);
        auto next = QSharedPointer<std::function<void()>>::create();
        *next = [this, collected, remaining, next, folderName, depth, done] {
            if (remaining->isEmpty()) {
                // Copias locales: al vaciar *next se destruye esta misma lambda
                const CrawlFn finish = done;
                const QList<CrawledLink> list = *collected;
                auto self = next;
                *self = nullptr; // rompe el ciclo de referencias
                finish(list, {});
                return;
            }
            const QString id = remaining->takeFirst();
            listFolder(id, folderName, depth + 1, [collected, next](const QList<CrawledLink> &sub, const QString &) {
                *collected += sub;
                if (*next)
                    (*next)();
            });
        };
        (*next)();
    }, headers);
}
