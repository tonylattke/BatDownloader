#include "BrowserService.h"

#include "BrowserTab.h"
#include "app/Settings.h"
#include "core/Net.h"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QNetworkAccessManager>
#include <QNetworkCookie>
#include <QRegularExpression>
#include <QSaveFile>
#include <QTimer>
#include <QWebEngineCookieStore>
#include <QWebEngineDownloadRequest>
#include <QWebEngineProfile>
#include <QWebEngineSettings>

bool CookieJar::exportNetscape(const QString &path, const QStringList &domains) const
{
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly))
        return false;
    QByteArray out = "# Netscape HTTP Cookie File\n# Generado por BatDownloader\n";
    for (const QNetworkCookie &c : allCookies()) {
        QString domain = c.domain();
        const QString bare = domain.startsWith(QLatin1Char('.')) ? domain.mid(1) : domain;
        bool wanted = domains.isEmpty();
        for (const QString &d : domains)
            if (bare == d || bare.endsWith(QLatin1Char('.') + d))
                wanted = true;
        if (!wanted)
            continue;
        if (!domain.startsWith(QLatin1Char('.')) && !c.domain().isEmpty())
            domain = QLatin1Char('.') + domain;
        const qint64 expiry = c.isSessionCookie() ? 0 : c.expirationDate().toSecsSinceEpoch();
        out += domain.toUtf8() + "\tTRUE\t" + (c.path().isEmpty() ? QByteArray("/") : c.path().toUtf8()) + '\t'
               + (c.isSecure() ? "TRUE" : "FALSE") + '\t' + QByteArray::number(expiry) + '\t' + c.name() + '\t'
               + c.value() + '\n';
    }
    f.write(out);
    return f.commit();
}

BrowserPage::BrowserPage(QWebEngineProfile *profile, const QString &requestId, QObject *parent)
    : QWebEnginePage(profile, parent)
    , m_requestId(requestId)
{
}

QWebEnginePage *BrowserPage::createWindow(WebWindowType type)
{
    Q_UNUSED(type)
    return BrowserService::instance()->createPopup(this);
}

BrowserService *BrowserService::instance()
{
    static BrowserService *service = new BrowserService;
    return service;
}

BrowserService::BrowserService()
    : QObject(nullptr)
{
}

void BrowserService::init()
{
    if (m_profile)
        return;
    // Perfil con nombre = cookies y caché en disco: el inicio de sesión y el
    // paso de Cloudflare se recuerdan entre sesiones
    m_profile = new QWebEngineProfile(QStringLiteral("BatDownloader"), qApp);
    m_profile->setPersistentCookiesPolicy(QWebEngineProfile::ForcePersistentCookies);
    m_profile->setHttpCacheType(QWebEngineProfile::DiskHttpCache);
    // Sin la marca "QtWebEngine/x.y" en el User-Agent, que algunas webs bloquean
    QString ua = m_profile->httpUserAgent();
    ua.remove(QRegularExpression(QStringLiteral(R"(QtWebEngine/[\d.]+\s*)")));
    m_profile->setHttpUserAgent(ua.simplified());
    Net::setBrowserUserAgent(m_profile->httpUserAgent());
    m_profile->settings()->setAttribute(QWebEngineSettings::FullScreenSupportEnabled, true);
    m_profile->settings()->setAttribute(QWebEngineSettings::LocalContentCanAccessRemoteUrls, false);

    m_jar = new CookieJar;
    Net::nam()->setCookieJar(m_jar);
    QWebEngineCookieStore *store = m_profile->cookieStore();
    m_cookiesTimer = new QTimer(this);
    m_cookiesTimer->setSingleShot(true);
    m_cookiesTimer->setInterval(500);
    connect(m_cookiesTimer, &QTimer::timeout, this, &BrowserService::cookiesChanged);
    connect(store, &QWebEngineCookieStore::cookieAdded, this, [this](const QNetworkCookie &cookie) {
        m_jar->deleteCookie(cookie);
        m_jar->insertCookie(cookie);
        if (!m_cookiesTimer->isActive())
            m_cookiesTimer->start();
    });
    connect(store, &QWebEngineCookieStore::cookieRemoved, this, [this](const QNetworkCookie &cookie) {
        m_jar->deleteCookie(cookie);
        if (!m_cookiesTimer->isActive())
            m_cookiesTimer->start();
    });
    store->loadAllCookies();

    connect(m_profile, &QWebEngineProfile::downloadRequested, this, &BrowserService::onDownloadRequested);
    connect(qApp, &QCoreApplication::aboutToQuit, this, &BrowserService::shutdown);
}

void BrowserService::shutdown()
{
    m_captures.clear();
    if (m_evalPage)
        delete m_evalPage;
    // Las páginas ocultas (filecrypt) cuelgan de este objeto
    const QList<QWebEnginePage *> pages = findChildren<QWebEnginePage *>();
    qDeleteAll(pages);
}

BrowserPage *BrowserService::openTab(const QUrl &url, const QString &requestId, bool focus, const QString &banner)
{
    auto *page = new BrowserPage(m_profile, requestId);
    if (m_tab)
        m_tab->addPage(page, focus, banner);
    else
        page->setParent(this);
    page->load(url);
    if (!banner.isEmpty())
        Q_EMIT attentionNeeded(banner);
    return page;
}

void BrowserService::closeRequest(const QString &requestId)
{
    if (requestId.isEmpty())
        return;
    if (m_tab)
        m_tab->closePages(requestId);
}

void BrowserService::setTab(BrowserTab *tab)
{
    m_tab = tab;
}

void BrowserService::clearCookies()
{
    if (m_profile)
        m_profile->cookieStore()->deleteAllCookies();
    if (m_jar)
        m_jar->clear();
    Q_EMIT cookiesChanged();
}

void BrowserService::deleteCookies(const QStringList &domains)
{
    if (!m_jar)
        return;
    for (const QNetworkCookie &c : m_jar->cookies()) {
        QString d = c.domain();
        if (d.startsWith(QLatin1Char('.')))
            d.remove(0, 1);
        bool match = false;
        for (const QString &want : domains)
            if (d == want || d.endsWith(QLatin1Char('.') + want))
                match = true;
        if (!match)
            continue;
        // El almacén del navegador avisa (cookieRemoved) y eso la quita también del tarro
        if (m_profile)
            m_profile->cookieStore()->deleteCookie(c);
        m_jar->deleteCookie(c);
    }
    Q_EMIT cookiesChanged();
}

QWebEnginePage *BrowserService::createPopup(BrowserPage *opener)
{
    auto *page = new BrowserPage(m_profile, opener ? opener->requestId() : QString());
    if (m_tab)
        m_tab->addPage(page, true, {});
    else
        page->setParent(this);
    return page;
}

void BrowserService::captureDownload(const QString &requestId, const QUrl &url, const QString &banner,
                                     std::function<void(QWebEngineDownloadRequest *)> onDownload)
{
    m_captures.insert(requestId, std::move(onDownload));
    openTab(url, requestId, false, banner);
}

void BrowserService::cancelCapture(const QString &requestId)
{
    m_captures.remove(requestId);
    closeRequest(requestId);
}

void BrowserService::onDownloadRequested(QWebEngineDownloadRequest *download)
{
    auto *page = qobject_cast<BrowserPage *>(download->page());
    const QString requestId = page ? page->requestId() : QString();
    if (!requestId.isEmpty() && m_captures.contains(requestId)) {
        auto onDownload = m_captures.take(requestId);
        onDownload(download);
        // La pestaña ya no hace falta; si la descarga sigue en el navegador
        // (p. ej. un blob de Mega), se espera a que termine para no cortarla
        if (download->state() == QWebEngineDownloadRequest::DownloadCancelled) {
            QTimer::singleShot(1000, this, [this, requestId] { closeRequest(requestId); });
        } else {
            QPointer<QWebEngineDownloadRequest> guard(download);
            connect(download, &QWebEngineDownloadRequest::isFinishedChanged, this, [this, requestId, guard] {
                if (guard && guard->isFinished())
                    closeRequest(requestId);
            });
        }
        return;
    }
    const QString scheme = download->url().scheme().toLower();
    if (scheme == QStringLiteral("http") || scheme == QStringLiteral("https")) {
        // Descarga hecha a mano: pasa a la lista de descargas (reanudable)
        const QString referer = page ? page->url().toString() : QString();
        Q_EMIT manualDownload(download->url(), download->downloadFileName(), referer);
        download->cancel();
        return;
    }
    download->setDownloadDirectory(Settings::instance()->downloadFolder());
    download->accept();
}

void BrowserService::evaluate(const QString &script, QObject *context, std::function<void(const QVariant &)> done)
{
    m_evalQueue.append({script, context, context != nullptr, std::move(done)});
    if (!m_evalPage) {
        m_evalReady = false;
        m_evalPage = new QWebEnginePage(m_profile, this);
        connect(m_evalPage, &QWebEnginePage::loadFinished, this, [this] {
            m_evalReady = true;
            flushEvaluations();
        });
        m_evalPage->setHtml(QStringLiteral("<html><body></body></html>"));
        return;
    }
    if (m_evalReady)
        flushEvaluations();
}

void BrowserService::flushEvaluations()
{
    const QList<Evaluation> queue = m_evalQueue;
    m_evalQueue.clear();
    for (const Evaluation &e : queue) {
        QPointer<QObject> context = e.context;
        const bool hasContext = e.hasContext;
        auto done = e.done;
        m_evalPage->runJavaScript(e.script, [context, hasContext, done](const QVariant &v) {
            if (hasContext && !context)
                return;
            done(v);
        });
    }
}
