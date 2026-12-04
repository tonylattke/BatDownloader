#include "LinkCrawler.h"

#include "app/Settings.h"
#include "core/LinkUtils.h"
#include "core/PackageModel.h"
#include "plugins/PluginRegistry.h"

#include <QDir>
#include <QRegularExpression>
#include <QSet>

namespace {
constexpr int kMaxDepth = 4;
constexpr int kParallelChecks = 4;
} // namespace

LinkCrawler::LinkCrawler(PluginRegistry *registry, PackageModel *grabber, QObject *parent)
    : QObject(parent)
    , m_registry(registry)
    , m_grabber(grabber)
{
}

void LinkCrawler::addText(const QString &text, const CrawlOptions &options)
{
    const QStringList urls = LinkUtils::extractUrls(text);
    if (urls.isEmpty()) {
        Q_EMIT message(tr("No se encontró ningún enlace en el texto"));
        return;
    }
    addUrls(urls, options);
}

void LinkCrawler::addUrls(const QStringList &urls, const CrawlOptions &options)
{
    for (const QString &url : urls) {
        CrawledLink link;
        link.url = url;
        link.packageName = options.packageName;
        link.password = options.password;
        link.comment = options.comment;
        crawlUrl(link, options, 0);
    }
}

void LinkCrawler::addCrawled(const QList<CrawledLink> &links, const CrawlOptions &options)
{
    QList<CrawledLink> direct;
    for (const CrawledLink &l : links) {
        if (l.pluginId.isEmpty())
            crawlUrl(l, options, 1);
        else
            direct << l;
    }
    if (!direct.isEmpty())
        addLinks(direct, options);
}

void LinkCrawler::crawlUrl(const CrawledLink &link, const CrawlOptions &options, int depth)
{
    const QUrl url(link.url);
    Plugin *plugin = m_registry->find(url, link.pluginId);
    if (!plugin) {
        Q_EMIT message(tr("Enlace no soportado: %1").arg(link.url));
        return;
    }
    if (!plugin->isCrawler() || !link.pluginId.isEmpty() || depth >= kMaxDepth) {
        addLinks({link}, options);
        return;
    }
    ++m_pending;
    notifyBusy();
    LinkRequest request;
    request.id = newId();
    request.url = url;
    request.name = link.name;
    request.packageName = link.packageName;
    request.extra = link.extra;
    plugin->crawl(request, [this, link, options, depth](const QList<CrawledLink> &found, const QString &error) {
        --m_pending;
        notifyBusy();
        if (found.isEmpty()) {
            Q_EMIT message(error.isEmpty() ? tr("No se encontraron enlaces en %1").arg(link.url)
                                           : QStringLiteral("%1: %2").arg(link.url, error));
            return;
        }
        QList<CrawledLink> ready;
        for (CrawledLink child : found) {
            if (child.packageName.isEmpty())
                child.packageName = link.packageName;
            if (child.password.isEmpty())
                child.password = link.password;
            if (child.comment.isEmpty())
                child.comment = link.comment;
            if (child.pluginId.isEmpty())
                crawlUrl(child, options, depth + 1);
            else
                ready << child;
        }
        if (!ready.isEmpty())
            addLinks(ready, options);
    });
}

void LinkCrawler::addLinks(const QList<CrawledLink> &links, const CrawlOptions &options)
{
    Settings *s = Settings::instance();
    const QString base = QDir::cleanPath(options.folder.isEmpty() ? s->downloadFolder() : options.folder);
    QSet<QString> known;
    for (const DownloadLink *l : m_grabber->allLinks())
        known.insert(l->url);

    QList<FilePackage *> touched;
    for (const CrawledLink &c : links) {
        if (c.url.isEmpty() || known.contains(c.url))
            continue;
        known.insert(c.url);
        const QUrl url(c.url);
        auto *link = new DownloadLink;
        link->id = newId();
        link->url = c.url;
        link->name = c.name.isEmpty() ? LinkUtils::fileNameFromUrl(url) : LinkUtils::sanitizeFileName(c.name);
        if (!c.name.isEmpty())
            link->extra.insert(QStringLiteral("nameFromCrawler"), true);
        link->size = c.size;
        link->host = LinkUtils::hostOf(url);
        link->availability = c.availability;
        link->pluginId = c.pluginId;
        link->comment = c.comment;
        for (auto it = c.extra.begin(); it != c.extra.end(); ++it)
            link->extra.insert(it.key(), it.value());
        if (link->pluginId.isEmpty()) {
            if (Plugin *p = m_registry->find(url))
                link->pluginId = p->id() == QStringLiteral("direct") ? QString() : p->id();
        }

        QString packageName = !c.packageName.isEmpty() ? c.packageName : options.packageName;
        bool various = false;
        if (packageName.isEmpty()) {
            if (LinkUtils::isArchiveFile(link->name) || !s->groupSingles()) {
                packageName = LinkUtils::packageNameFromFile(link->name);
            } else {
                packageName = tr("Varios");
                various = true;
            }
        }
        packageName = LinkUtils::sanitizeFileName(packageName);
        if (packageName.isEmpty())
            packageName = tr("Varios");
        const QString folder = various ? base : QDir::cleanPath(base + QLatin1Char('/') + packageName);
        FilePackage *package = m_grabber->findPackage(packageName, folder);
        if (!package) {
            package = new FilePackage;
            package->id = newId();
            package->name = packageName;
            package->folder = folder;
            package->extract = options.extract;
            package->comment = options.comment;
            package->expanded = false;
            m_grabber->addPackage(package);
        }
        if (package->password.isEmpty())
            package->password = !c.password.isEmpty() ? c.password : options.password;
        m_grabber->addLinks(package, {link});
        if (!touched.contains(package))
            touched << package;
        if (link->availability == Availability::Unknown)
            m_checkQueue << link->id;
    }
    runChecks();
    if (options.autoStart && !touched.isEmpty())
        Q_EMIT autoStartRequested(touched);
}

void LinkCrawler::recheck(const QList<DownloadLink *> &links)
{
    for (DownloadLink *l : links) {
        l->availability = Availability::Unknown;
        m_grabber->linkChanged(l);
        if (!m_checkQueue.contains(l->id))
            m_checkQueue << l->id;
    }
    runChecks();
}

void LinkCrawler::runChecks()
{
    while (m_checking < kParallelChecks && !m_checkQueue.isEmpty()) {
        DownloadLink *link = m_grabber->link(m_checkQueue.takeFirst());
        if (!link)
            continue;
        const QUrl url(link->url);
        Plugin *plugin = m_registry->find(url, link->pluginId);
        if (!plugin)
            continue;
        ++m_checking;
        link->availability = Availability::Checking;
        m_grabber->linkChanged(link);
        LinkRequest request;
        request.id = link->id;
        request.url = url;
        request.name = link->extra.value(QStringLiteral("nameFromCrawler")).toBool() ? link->name : QString();
        request.extra = link->extra;
        const QString id = link->id;
        const bool directPlugin = plugin->id() == QStringLiteral("direct");
        plugin->check(request, [this, id, directPlugin](const CheckResult &r) {
            --m_checking;
            if (DownloadLink *l = m_grabber->link(id)) {
                l->availability = r.availability == Availability::Checking ? Availability::Unknown : r.availability;
                if (!r.name.isEmpty())
                    l->name = LinkUtils::sanitizeFileName(r.name);
                if (r.size >= 0)
                    l->size = r.size;
                // Una "descarga directa" que resulta ser una página: al navegador integrado.
                // Solo esa: los hosters con plugin propio (MediaFire, Mega, 1fichier...) se
                // descargan siempre con su plugin, aunque la comprobación no fuera concluyente.
                if (directPlugin && r.availability == Availability::NeedsBrowser && l->pluginId.isEmpty())
                    l->pluginId = QStringLiteral("browser");
                m_grabber->linkChanged(l);
            }
            notifyBusy();
            runChecks();
        });
    }
    notifyBusy();
}

void LinkCrawler::notifyBusy()
{
    Q_EMIT busyChanged(m_pending, m_checking + int(m_checkQueue.size()));
}

void LinkCrawler::mergeMirrors(PackageModel *model, FilePackage *package)
{
    QHash<QString, DownloadLink *> byName;
    QList<DownloadLink *> duplicates;
    static const QRegularExpression hasExtension(QStringLiteral(R"(\.[A-Za-z0-9]{2,5}$)"));
    for (DownloadLink *l : std::as_const(package->links)) {
        // Solo nombres de archivo reales: un nombre sacado del host ("1fichier.com") no identifica nada
        if (l->name == l->host || !hasExtension.match(l->name).hasMatch())
            continue;
        const QString key = l->name.toLower();
        DownloadLink *first = byName.value(key);
        if (first && first->host != l->host && (first->size < 0 || l->size < 0 || first->size == l->size)) {
            first->mirrors << l->url;
            first->mirrors += l->mirrors;
            if (first->size < 0)
                first->size = l->size;
            duplicates << l;
        } else if (!first) {
            byName.insert(key, l);
        }
    }
    if (!duplicates.isEmpty())
        model->removeLinks(duplicates);
}
