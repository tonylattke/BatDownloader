#include "FilecryptPlugin.h"

#include "ClickNLoadServer.h"
#include "browser/BrowserService.h"
#include "core/LinkUtils.h"
#include "plugins/MediafirePlugin.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <QSharedPointer>
#include <QTimer>
#include <QWebEngineProfile>

namespace {

bool isFilecryptHost(const QString &host)
{
    return host.contains(QStringLiteral("filecrypt."));
}

// Destinos que no son el hoster (captchas, Cloudflare, anuncios típicos)
bool isHosterTarget(const QUrl &url)
{
    const QString scheme = url.scheme().toLower();
    if (scheme != QStringLiteral("http") && scheme != QStringLiteral("https"))
        return false;
    const QString host = LinkUtils::hostOf(url);
    if (host.isEmpty() || isFilecryptHost(host))
        return false;
    static const QStringList ignored = {QStringLiteral("google.com"), QStringLiteral("gstatic.com"),
                                        QStringLiteral("recaptcha.net"), QStringLiteral("hcaptcha.com"),
                                        QStringLiteral("cloudflare.com"), QStringLiteral("doubleclick.net"),
                                        QStringLiteral("googlesyndication.com")};
    for (const QString &i : ignored)
        if (host == i || host.endsWith(QLatin1Char('.') + i))
            return false;
    return true;
}

// Página oculta que abre /Link/<id>.html y se detiene en cuanto intenta ir al hoster
class LinkResolverPage : public QWebEnginePage
{
public:
    LinkResolverPage(QWebEngineProfile *profile, QObject *parent, std::function<void(const QUrl &)> onTarget)
        : QWebEnginePage(profile, parent)
        , m_onTarget(std::move(onTarget))
    {
        connect(this, &QWebEnginePage::urlChanged, this, [this](const QUrl &url) {
            if (isHosterTarget(url))
                report(url);
        });
    }

protected:
    bool acceptNavigationRequest(const QUrl &url, NavigationType type, bool isMainFrame) override
    {
        Q_UNUSED(type)
        if (isMainFrame && isHosterTarget(url)) {
            report(url);
            return false;
        }
        return true;
    }
    QWebEnginePage *createWindow(WebWindowType) override
    {
        return new LinkResolverPage(profile(), parent(), m_onTarget);
    }

private:
    void report(const QUrl &url)
    {
        if (m_onTarget) {
            auto cb = m_onTarget;
            m_onTarget = nullptr;
            cb(url);
        }
    }
    std::function<void(const QUrl &)> m_onTarget;
};

const char *kScanScript = R"JS(
(function () {
  var r = {title: '', cnl: [], forms: [], ids: [], dataIds: [], rows: [], password: false};
  var head = document.querySelector('h2') || document.querySelector('h1');
  r.title = (head && head.innerText.trim()) || document.title || '';
  var html = document.documentElement.innerHTML;
  var m;
  var re = /CNLPOP\(\s*['"]([^'"]*)['"]\s*,\s*['"]([^'"]*)['"]\s*,\s*['"]([^'"]*)['"]\s*,\s*['"]([^'"]*)['"]/g;
  while ((m = re.exec(html))) r.cnl.push([m[1], m[2], m[3], m[4]]);
  document.querySelectorAll('form').forEach(function (f) {
    var jk = f.querySelector('[name=jk]'), c = f.querySelector('[name=crypted]');
    if (jk && c) r.forms.push({jk: jk.value, crypted: c.value});
  });
  var re2 = /openLink\(\s*['"]([^'"]+)['"]/g;
  while ((m = re2.exec(html))) if (r.ids.indexOf(m[1]) < 0) r.ids.push(m[1]);
  document.querySelectorAll('a[href*="/Link/"]').forEach(function (a) {
    var mm = a.href.match(/\/Link\/([^\/.?#]+)/);
    if (mm && r.ids.indexOf(mm[1]) < 0) r.ids.push(mm[1]);
  });
  document.querySelectorAll('table tr').forEach(function (tr) {
    var tds = tr.querySelectorAll('td');
    if (tds.length < 2) return;
    r.rows.push(Array.prototype.map.call(tds, function (td) { return td.innerText.trim(); }));
    tr.querySelectorAll('button, a, i, span').forEach(function (el) {
      for (var i = 0; i < el.attributes.length; i++) {
        var at = el.attributes[i];
        if (at.name.indexOf('data-') === 0 && /^[A-Za-z0-9]{10,}$/.test(at.value) && r.dataIds.indexOf(at.value) < 0)
          r.dataIds.push(at.value);
      }
    });
  });
  r.password = !!document.querySelector('input[type=password]');
  return JSON.stringify(r);
})()
)JS";

} // namespace

// Un contenedor abierto en el navegador integrado
class FilecryptSession : public QObject
{
public:
    FilecryptSession(const LinkRequest &request, CrawlFn done, QObject *parent)
        : QObject(parent)
        , m_request(request)
        , m_done(std::move(done))
    {
        m_requestId = QStringLiteral("filecrypt-") + newId();
        m_base = QStringLiteral("%1://%2").arg(request.url.scheme(), request.url.host());
    }

    void start()
    {
        connect(BrowserService::instance(), &BrowserService::requestClosed, this, [this](const QString &id) {
            if (id == m_requestId && !m_finished)
                finish({}, tr("Cancelado: se cerró la pestaña de filecrypt"));
        });
        const QString banner = tr("filecrypt: si aparece Cloudflare o un captcha, resuélvelo aquí (y escribe la contraseña del "
                                  "contenedor si la pide). BatDownloader recogerá los enlaces solo; si no lo consigue, pulsa "
                                  "el botón «Click'n'Load» de la página.");
        m_page = BrowserService::instance()->openTab(m_request.url, m_requestId, true, banner);
        m_timer.setInterval(2000);
        connect(&m_timer, &QTimer::timeout, this, [this] { scan(); });
        m_timer.start();
    }

    bool finished() const { return m_finished; }
    QString pageHost() const { return m_page ? LinkUtils::hostOf(m_page->url()) : QString(); }

    void takeClickNLoad(const CnlPackage &package)
    {
        if (!package.packageName.isEmpty())
            m_title = package.packageName;
        m_passwords = package.passwords;
        finishWithUrls(package.urls);
    }

private:
    void scan()
    {
        if (m_busy || m_finished || !m_page)
            return;
        QPointer<FilecryptSession> self(this);
        m_page->runJavaScript(QString::fromUtf8(kScanScript), [self](const QVariant &v) {
            if (self && !self->m_finished && !self->m_busy)
                self->handleScan(v.toString());
        });
    }

    void handleScan(const QString &json)
    {
        const QJsonObject o = QJsonDocument::fromJson(json.toUtf8()).object();
        if (o.isEmpty())
            return;
        m_title = cleanTitle(o.value(QStringLiteral("title")).toString());
        m_rows.clear();
        for (const QJsonValue &row : o.value(QStringLiteral("rows")).toArray()) {
            QStringList cells;
            for (const QJsonValue &c : row.toArray())
                cells << c.toString();
            m_rows << cells;
        }
        // Pares (jk, crypted) de Click'n'Load
        QList<QPair<QString, QString>> pairs;
        for (const QJsonValue &v : o.value(QStringLiteral("cnl")).toArray()) {
            QString jk, crypted;
            for (const QJsonValue &arg : v.toArray()) {
                const QString s = arg.toString();
                if (s.contains(QStringLiteral("function")) || !ClickNLoadServer::quickKeyFromJk(s).isEmpty())
                    jk = s;
                else if (s.size() > crypted.size() && QRegularExpression(QStringLiteral("^[A-Za-z0-9+/= ]{24,}$")).match(s).hasMatch())
                    crypted = s;
            }
            if (!jk.isEmpty() && !crypted.isEmpty())
                pairs.append({jk, crypted});
        }
        for (const QJsonValue &v : o.value(QStringLiteral("forms")).toArray()) {
            const QJsonObject f = v.toObject();
            pairs.append({f.value(QStringLiteral("jk")).toString(), f.value(QStringLiteral("crypted")).toString()});
        }
        QStringList ids;
        for (const QJsonValue &v : o.value(QStringLiteral("ids")).toArray())
            ids << v.toString();
        if (ids.isEmpty())
            for (const QJsonValue &v : o.value(QStringLiteral("dataIds")).toArray())
                ids << v.toString();
        // Si los botones ya fallaron, solo queda esperar a Click'n'Load
        if (m_failedIds)
            ids.clear();

        if (pairs.isEmpty() && ids.isEmpty())
            return; // aún en Cloudflare/captcha: se vuelve a mirar en 2 s
        m_busy = true;
        m_ids = ids;
        decryptPairs(pairs, {});
    }

    void decryptPairs(QList<QPair<QString, QString>> pairs, QStringList urls)
    {
        if (pairs.isEmpty()) {
            if (!urls.isEmpty()) {
                finishWithUrls(urls);
                return;
            }
            if (!m_ids.isEmpty()) {
                resolveIds();
                return;
            }
            m_busy = false;
            return;
        }
        const auto pair = pairs.takeFirst();
        QPointer<FilecryptSession> self(this);
        ClickNLoadServer::keyFromJk(pair.first, this, [self, pair, pairs, urls](const QString &key) mutable {
            if (!self || self->m_finished)
                return;
            for (const QString &u : ClickNLoadServer::decryptLinks(key.toLatin1(), pair.second))
                if (!urls.contains(u))
                    urls << u;
            self->decryptPairs(pairs, urls);
        });
    }

    void resolveIds()
    {
        m_resolved.clear();
        m_pendingIds = m_ids;
        resolveNextId();
    }

    void resolveNextId()
    {
        if (m_finished)
            return;
        if (m_pendingIds.isEmpty()) {
            if (m_resolved.isEmpty()) {
                // Ningún botón llevó a un hoster: se deja la pestaña abierta para Click'n'Load
                m_busy = false;
                m_ids.clear();
                m_failedIds = true;
                return;
            }
            finishWithUrls(m_resolved);
            return;
        }
        const QString id = m_pendingIds.takeFirst();
        const QUrl url(QStringLiteral("%1/Link/%2.html").arg(m_base, id));
        QPointer<FilecryptSession> self(this);
        auto done = QSharedPointer<bool>::create(false);
        auto *holder = new QObject(BrowserService::instance());
        auto finishOne = [self, done, holder](const QUrl &target) {
            if (*done)
                return;
            *done = true;
            holder->deleteLater();
            if (!self)
                return;
            if (target.isValid() && !self->m_resolved.contains(target.toString()))
                self->m_resolved << target.toString();
            QTimer::singleShot(600, self, [self] {
                if (self)
                    self->resolveNextId();
            });
        };
        auto *page = new LinkResolverPage(BrowserService::instance()->profile(), holder, finishOne);
        page->load(url);
        QTimer::singleShot(20000, holder, [finishOne] { finishOne(QUrl()); });
    }

    void finishWithUrls(const QStringList &urls)
    {
        QList<CrawledLink> links;
        const QString package = m_title.isEmpty() ? m_request.packageName : m_title;
        // Nombre y tamaño desde la tabla del contenedor, si coincide el número de filas
        QList<QPair<QString, qint64>> meta;
        static const QRegularExpression fileRe(QStringLiteral(R"(\.[A-Za-z0-9]{2,5}$)"));
        static const QRegularExpression sizeRe(QStringLiteral(R"(^\d+(?:[.,]\d+)?\s*[KMGT]?i?B$)"),
                                               QRegularExpression::CaseInsensitiveOption);
        for (const QStringList &row : std::as_const(m_rows)) {
            QString name;
            qint64 size = -1;
            for (const QString &cell : row) {
                if (name.isEmpty() && fileRe.match(cell).hasMatch() && !cell.contains(QLatin1Char(' ')))
                    name = cell;
                else if (size < 0 && sizeRe.match(cell).hasMatch())
                    size = MediafirePlugin::parseSize(cell);
            }
            if (!name.isEmpty())
                meta.append({name, size});
        }
        const bool useMeta = meta.size() == urls.size();
        for (int i = 0; i < urls.size(); ++i) {
            CrawledLink link;
            link.url = urls[i];
            link.packageName = LinkUtils::sanitizeFileName(package);
            if (!m_passwords.isEmpty())
                link.password = m_passwords.first();
            if (useMeta) {
                link.name = meta[i].first;
                link.size = meta[i].second;
            }
            links << link;
        }
        finish(links, links.isEmpty() ? tr("filecrypt no devolvió enlaces") : QString());
    }

    void finish(const QList<CrawledLink> &links, const QString &error)
    {
        if (m_finished)
            return;
        m_finished = true;
        m_timer.stop();
        if (CrawlFn done = m_done) {
            m_done = nullptr;
            done(links, error);
        }
        BrowserService::instance()->closeRequest(m_requestId);
        deleteLater();
    }

    static QString cleanTitle(QString title)
    {
        static const QRegularExpression suffix(QStringLiteral(R"(\s*[-|–]\s*filecrypt.*$)"), QRegularExpression::CaseInsensitiveOption);
        title.remove(suffix);
        title.remove(QRegularExpression(QStringLiteral(R"(^\s*(Container|Ordner)\s*:?\s*)"), QRegularExpression::CaseInsensitiveOption));
        return title.trimmed();
    }

    LinkRequest m_request;
    CrawlFn m_done;
    QString m_requestId;
    QString m_base;
    QPointer<QWebEnginePage> m_page;
    QTimer m_timer;
    QString m_title;
    QStringList m_passwords;
    QList<QStringList> m_rows;
    QStringList m_ids;
    QStringList m_pendingIds;
    QStringList m_resolved;
    bool m_busy = false;
    bool m_finished = false;
    bool m_failedIds = false;
};

FilecryptPlugin::FilecryptPlugin(ClickNLoadServer *cnl, QObject *parent)
    : Plugin(parent)
{
    Q_UNUSED(cnl)
}

bool FilecryptPlugin::canHandle(const QUrl &url) const
{
    return isFilecryptHost(url.host().toLower()) && url.path().contains(QStringLiteral("/Container/"), Qt::CaseInsensitive);
}

void FilecryptPlugin::crawl(const LinkRequest &request, CrawlFn done)
{
    auto *session = new FilecryptSession(request, std::move(done), this);
    const QString key = newId();
    m_sessions.insert(key, session);
    connect(session, &QObject::destroyed, this, [this, key] { m_sessions.remove(key); });
    session->start();
}

bool FilecryptPlugin::consumeClickNLoad(const CnlPackage &package)
{
    const QString sourceHost = LinkUtils::hostOf(QUrl(package.source));
    FilecryptSession *best = nullptr;
    for (FilecryptSession *s : std::as_const(m_sessions)) {
        if (!s || s->finished())
            continue;
        if (!best || (!sourceHost.isEmpty() && s->pageHost() == sourceHost))
            best = s;
    }
    // Solo si el envío viene de filecrypt (o no dice de dónde viene)
    if (!best || (!sourceHost.isEmpty() && !isFilecryptHost(sourceHost)))
        return false;
    best->takeClickNLoad(package);
    return true;
}
