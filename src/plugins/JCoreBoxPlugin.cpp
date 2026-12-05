#include "JCoreBoxPlugin.h"

#include "core/LinkUtils.h"
#include "core/Net.h"
#include "plugins/MediafirePlugin.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QRegularExpression>
#include <QSet>
#include <QTextDocumentFragment>
#include <QUrlQuery>

#include <memory>

namespace {
QString plain(const QString &html)
{
    return QTextDocumentFragment::fromHtml(html).toPlainText().simplified();
}

bool isJCoreBoxHost(const QString &host)
{
    return host == QStringLiteral("jcorebox.com");
}

QString kind(const QUrl &url)
{
    static const QRegularExpression re(QStringLiteral(R"(^/(f|c)/([A-Za-z0-9_-]+)/?$)"));
    const auto m = re.match(url.path());
    return m.hasMatch() ? m.captured(1) : QString();
}
} // namespace

bool JCoreBoxPlugin::canHandle(const QUrl &url) const
{
    return isJCoreBoxHost(LinkUtils::hostOf(url)) && !kind(url).isEmpty();
}

JCoreBoxPlugin::FolderPage JCoreBoxPlugin::parseFolder(const QString &html, const QUrl &base)
{
    FolderPage page;
    static const QRegularExpression title(QStringLiteral(R"(<title>\s*([^<]*?)\s*(?:-\s*JCoreBox)?\s*</title>)"),
                                          QRegularExpression::CaseInsensitiveOption);
    QRegularExpressionMatch m = title.match(html);
    if (m.hasMatch())
        page.title = LinkUtils::sanitizeFileName(plain(m.captured(1)));
    // Filas: <a class="r2fs-row r2fs-file-row" href=".../f/x"> ... <strong>nombre</strong> ...
    //        <div role="cell">4 GB</div> ...   (y r2fs-subfolder-row para subcarpetas)
    static const QRegularExpression row(QStringLiteral(R"re(<a\b([^>]*class="[^"]*\br2fs-(?:file|subfolder)-row\b[^"]*"[^>]*)>(.*?)</a>)re"),
                                        QRegularExpression::CaseInsensitiveOption | QRegularExpression::DotMatchesEverythingOption);
    static const QRegularExpression href(QStringLiteral(R"re(\bhref="([^"]+)")re"));
    static const QRegularExpression strong(QStringLiteral(R"(<strong[^>]*>(.*?)</strong>)"), QRegularExpression::DotMatchesEverythingOption);
    static const QRegularExpression cell(QStringLiteral(R"(<div[^>]*role="cell"[^>]*>(.*?)</div>)"), QRegularExpression::DotMatchesEverythingOption);
    QSet<QString> seen;
    auto it = row.globalMatch(html);
    while (it.hasNext()) {
        const QRegularExpressionMatch r = it.next();
        const QString attrs = r.captured(1);
        const QUrl url = base.resolved(QUrl(plain(href.match(attrs).captured(1))));
        const QString k = kind(url);
        if (k.isEmpty() || seen.contains(url.toString()))
            continue;
        seen.insert(url.toString());
        Entry e;
        e.url = url.toString();
        e.folder = k == QStringLiteral("c") || attrs.contains(QStringLiteral("subfolder"));
        e.name = LinkUtils::sanitizeFileName(plain(strong.match(r.captured(2)).captured(1)));
        if (!e.folder) {
            // La primera celda después del nombre con aspecto de tamaño
            auto cells = cell.globalMatch(r.captured(2));
            while (cells.hasNext()) {
                const QString text = plain(cells.next().captured(1));
                const qint64 size = MediafirePlugin::parseSize(text);
                if (size > 0 && text.size() < 20) {
                    e.size = size;
                    break;
                }
            }
        }
        page.entries << e;
    }
    // Más páginas de la misma carpeta (?paged=2, ?pg=2, /page/2, rel="next"...)
    static const QRegularExpression pageLink(QStringLiteral(R"re(href="([^"]*(?:[?&](?:paged|pg|page|p)=\d+|/page/\d+)[^"]*)")re"));
    auto pit = pageLink.globalMatch(html);
    while (pit.hasNext()) {
        const QUrl u = base.resolved(QUrl(plain(pit.next().captured(1))));
        if (u.path().startsWith(base.path()) && LinkUtils::hostOf(u) == LinkUtils::hostOf(base) && !page.pages.contains(u.toString()))
            page.pages << u.toString();
    }
    return page;
}

JCoreBoxPlugin::FilePage JCoreBoxPlugin::parseFile(const QString &html)
{
    FilePage page;
    static const QRegularExpression form(QStringLiteral(R"re(<form\b[^>]*id="r2mhRealDownloadForm"[^>]*>(.*?)</form>)re"),
                                         QRegularExpression::CaseInsensitiveOption | QRegularExpression::DotMatchesEverythingOption);
    static const QRegularExpression action(QStringLiteral(R"re(<form\b[^>]*id="r2mhRealDownloadForm"[^>]*\baction="([^"]+)")re"),
                                           QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression input(QStringLiteral(R"(<input\b[^>]*>)"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression name(QStringLiteral(R"re(\bname="([^"]+)")re"));
    static const QRegularExpression value(QStringLiteral(R"re(\bvalue="([^"]*)")re"));
    const QRegularExpressionMatch f = form.match(html);
    const QRegularExpressionMatch a = action.match(html);
    if (f.hasMatch() && a.hasMatch()) {
        page.action = QUrl(plain(a.captured(1)));
        auto it = input.globalMatch(f.captured(1));
        while (it.hasNext()) {
            const QString tag = it.next().captured(0);
            const QString key = name.match(tag).captured(1);
            if (!key.isEmpty())
                page.fields.append({key, plain(value.match(tag).captured(1))});
        }
    }
    static const QRegularExpression title(QStringLiteral(R"(<title>\s*([^<]*?)\s*(?:-\s*JCoreBox)?\s*</title>)"),
                                          QRegularExpression::CaseInsensitiveOption);
    QRegularExpressionMatch m = title.match(html);
    if (m.hasMatch())
        page.name = LinkUtils::sanitizeFileName(plain(m.captured(1)));
    static const QRegularExpression size(QStringLiteral(R"(>\s*(\d+(?:[.,]\d+)?\s*(?:B|KB|MB|GB|TB))\s*<)"), QRegularExpression::CaseInsensitiveOption);
    if ((m = size.match(html)).hasMatch())
        page.size = MediafirePlugin::parseSize(m.captured(1));
    page.offline = page.action.isEmpty()
                   && (html.contains(QStringLiteral("no existe"), Qt::CaseInsensitive)
                       || html.contains(QStringLiteral("not found"), Qt::CaseInsensitive)
                       || html.contains(QStringLiteral("eliminado"), Qt::CaseInsensitive));
    return page;
}

void JCoreBoxPlugin::crawl(const LinkRequest &request, CrawlFn done)
{
    const QUrl url = request.url;
    if (kind(url) == QStringLiteral("c")) {
        crawlFolder(url, request.packageName, done);
        return;
    }
    // Un archivo suelto: nombre y tamaño de su página
    Net::get(url, this, [url, request, done](const Net::Response &r) {
        const FilePage page = parseFile(r.text());
        CrawledLink link;
        link.url = url.toString();
        link.name = page.name.isEmpty() ? request.name : page.name;
        link.size = page.size;
        link.pluginId = QStringLiteral("jcorebox");
        link.packageName = request.packageName;
        link.availability = r.status == 404 || page.offline ? Availability::Offline
                            : r.ok() && !page.action.isEmpty() ? Availability::Online
                                                               : Availability::Unknown;
        if (!link.name.isEmpty())
            link.extra.insert(QStringLiteral("nameFromCrawler"), true);
        done({link}, {});
    });
}

void JCoreBoxPlugin::crawlFolder(const QUrl &rootUrl, const QString &packageName, CrawlFn done)
{
    // Todas las páginas de la carpeta y sus subcarpetas (100 archivos por página)
    struct State {
        QList<CrawledLink> links;
        QSet<QString> visited;
        QString package;
        int pending = 0;
        QString error;
    };
    auto state = std::make_shared<State>();
    state->package = packageName;
    QPointer<JCoreBoxPlugin> self(this);
    auto fetch = std::make_shared<std::function<void(QUrl, int)>>();
    std::weak_ptr<std::function<void(QUrl, int)>> weak = fetch;
    auto finishOne = [state, done] {
        if (--state->pending > 0)
            return;
        done(state->links, state->links.isEmpty()
                               ? (state->error.isEmpty() ? tr("No se encontraron archivos en la carpeta de JCoreBox") : state->error)
                               : QString());
    };
    *fetch = [self, state, weak, finishOne](QUrl url, int depth) {
        auto fetch = weak.lock();
        if (!self || !fetch)
            return;
        QUrlQuery q(url);
        if (!q.hasQueryItem(QStringLiteral("per_page"))) {
            q.addQueryItem(QStringLiteral("per_page"), QStringLiteral("100"));
            url.setQuery(q);
        }
        if (state->visited.contains(url.toString()) || state->visited.size() > 200)
            return;
        state->visited.insert(url.toString());
        ++state->pending;
        Net::get(url, self, [state, fetch, finishOne, url, depth](const Net::Response &r) {
            if (!r.ok()) {
                state->error = r.status == 404 ? tr("La carpeta de JCoreBox no existe")
                                               : tr("JCoreBox no respondió (%1)").arg(r.status);
                finishOne();
                return;
            }
            const FolderPage page = parseFolder(r.text(), url);
            if (state->package.isEmpty())
                state->package = page.title.isEmpty() ? QStringLiteral("JCoreBox") : page.title;
            for (const Entry &e : page.entries) {
                if (e.folder) {
                    if (depth < 8)
                        (*fetch)(QUrl(e.url), depth + 1);
                    continue;
                }
                CrawledLink link;
                link.url = e.url;
                link.name = e.name;
                link.size = e.size;
                link.availability = Availability::Online;
                link.pluginId = QStringLiteral("jcorebox");
                link.packageName = state->package;
                link.extra.insert(QStringLiteral("nameFromCrawler"), true);
                state->links << link;
            }
            for (const QString &p : page.pages)
                (*fetch)(QUrl(p), depth);
            finishOne();
        });
    };
    ++state->pending;
    (*fetch)(rootUrl, 0);
    finishOne();
}

void JCoreBoxPlugin::check(const LinkRequest &request, CheckFn done)
{
    Net::get(request.url, this, [done](const Net::Response &r) {
        const FilePage page = parseFile(r.text());
        CheckResult result;
        result.name = page.name;
        result.size = page.size;
        result.availability = r.status == 404 || page.offline ? Availability::Offline
                              : r.ok() && !page.action.isEmpty() ? Availability::Online
                                                                 : Availability::Unknown;
        done(result);
    });
}

void JCoreBoxPlugin::resolve(const LinkRequest &request, StatusFn status, ResolveFn done)
{
    const QUrl source = request.url;
    const QString name = request.name;
    QPointer<JCoreBoxPlugin> self(this);
    Net::get(source, this, [self, source, name, status, done](const Net::Response &r) {
        if (!self)
            return;
        const FilePage page = parseFile(r.text());
        if (r.status == 404 || page.offline) {
            done(ResolveResult::offline());
            return;
        }
        if (page.action.isEmpty()) {
            done(ResolveResult::failure(r.ok() ? tr("No se encontró el formulario de descarga de JCoreBox")
                                               : tr("JCoreBox no respondió (%1)").arg(r.status)));
            return;
        }
        status(LinkState::Resolving, tr("Pidiendo el enlace de descarga a JCoreBox..."));
        QUrlQuery post;
        for (const auto &f : page.fields)
            post.addQueryItem(f.first, f.second);
        post.addQueryItem(QStringLiteral("r2mh_ajax_download"), QStringLiteral("1"));
        // QUrlQuery no codifica '+': se hace a mano para el token
        QByteArray body;
        for (const auto &item : post.queryItems(QUrl::FullyDecoded)) {
            if (!body.isEmpty())
                body += '&';
            body += QUrl::toPercentEncoding(item.first) + '=' + QUrl::toPercentEncoding(item.second);
        }
        Net::post(page.action, body, "application/x-www-form-urlencoded", self,
                  [source, name, page, done](const Net::Response &r2) {
                      const QJsonObject o = QJsonDocument::fromJson(r2.body).object();
                      const QJsonObject data = o.value(QStringLiteral("data")).toObject();
                      const QString url = data.value(QStringLiteral("url")).toString();
                      if (r2.status == 429) {
                          ResolveResult wait;
                          wait.kind = ResolveResult::Wait;
                          wait.waitSeconds = 60;
                          done(wait);
                          return;
                      }
                      if (!o.value(QStringLiteral("success")).toBool() || url.isEmpty()) {
                          const QString message = data.value(QStringLiteral("message")).toString();
                          done(ResolveResult::failure(message.isEmpty() ? tr("JCoreBox no dio el enlace de descarga (%1)").arg(r2.status)
                                                                        : QStringLiteral("JCoreBox: %1").arg(message)));
                          return;
                      }
                      QString fileName = name;
                      if (fileName.isEmpty())
                          fileName = LinkUtils::sanitizeFileName(data.value(QStringLiteral("filename")).toString());
                      if (fileName.isEmpty())
                          fileName = page.name;
                      ResolveResult result = ResolveResult::http(QUrl(url), fileName,
                                                                 {{QStringLiteral("Referer"), source.toString()}});
                      result.rejectHtml = true;
                      done(result);
                  },
                  {{QStringLiteral("Referer"), source.toString()},
                   {QStringLiteral("Origin"), QStringLiteral("https://jcorebox.com")},
                   {QStringLiteral("X-Requested-With"), QStringLiteral("XMLHttpRequest")}});
    });
}
