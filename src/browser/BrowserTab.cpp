#include "BrowserTab.h"

#include "BrowserService.h"
#include "app/Theme.h"

#include <QDesktopServices>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QStyle>
#include <QTabBar>
#include <QTabWidget>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWebEngineHistory>
#include <QWebEngineProfile>
#include <QWebEngineView>

namespace {
const char *kBanner = "bdBanner";
}

BrowserTab::BrowserTab(QWidget *parent)
    : QWidget(parent)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    auto *bar = new QWidget(this);
    bar->setObjectName(QStringLiteral("browserBar"));
    auto *barLayout = new QHBoxLayout(bar);
    barLayout->setContentsMargins(6, 4, 6, 4);
    auto tool = [this, bar](QStyle::StandardPixmap icon, const QString &tip) {
        auto *b = new QToolButton(bar);
        b->setIcon(style()->standardIcon(icon));
        b->setToolTip(tip);
        b->setAutoRaise(true);
        return b;
    };
    m_back = tool(QStyle::SP_ArrowBack, tr("Atrás"));
    m_forward = tool(QStyle::SP_ArrowForward, tr("Adelante"));
    m_reload = tool(QStyle::SP_BrowserReload, tr("Recargar"));
    auto *newTab = tool(QStyle::SP_FileDialogNewFolder, tr("Nueva pestaña"));
    m_address = new QLineEdit(bar);
    m_address->setPlaceholderText(tr("Escribe una dirección y pulsa Intro"));
    m_address->setClearButtonEnabled(true);
    auto *capture = new QToolButton(bar);
    capture->setText(tr("Capturar enlaces de la página"));
    capture->setToolTip(tr("Envía todos los enlaces de esta página al Capturador de Enlaces"));
    auto *external = tool(QStyle::SP_DesktopIcon, tr("Abrir en el navegador del sistema"));
    barLayout->addWidget(m_back);
    barLayout->addWidget(m_forward);
    barLayout->addWidget(m_reload);
    barLayout->addWidget(m_address, 1);
    barLayout->addWidget(capture);
    barLayout->addWidget(external);
    barLayout->addWidget(newTab);
    layout->addWidget(bar);

    m_banner = new QLabel(this);
    m_banner->setWordWrap(true);
    m_banner->setStyleSheet(QStringLiteral("background:#5a4a1e;color:#f5e6b8;padding:6px 10px;"));
    m_banner->hide();
    layout->addWidget(m_banner);

    m_tabs = new QTabWidget(this);
    m_tabs->setTabsClosable(true);
    m_tabs->setMovable(true);
    m_tabs->setDocumentMode(true);
    m_tabs->tabBar()->setElideMode(Qt::ElideRight);
    Theme::enableMiddleClickClose(m_tabs);
    layout->addWidget(m_tabs, 1);

    connect(m_tabs, &QTabWidget::tabCloseRequested, this, &BrowserTab::closeTab);
    connect(m_tabs, &QTabWidget::currentChanged, this, &BrowserTab::updateBar);
    connect(m_back, &QToolButton::clicked, this, [this] {
        if (auto *v = currentView())
            v->back();
    });
    connect(m_forward, &QToolButton::clicked, this, [this] {
        if (auto *v = currentView())
            v->forward();
    });
    connect(m_reload, &QToolButton::clicked, this, [this] {
        if (auto *v = currentView())
            v->reload();
    });
    connect(newTab, &QToolButton::clicked, this, [this] {
        openUrl(QUrl(QStringLiteral("about:blank")));
        m_address->setFocus();
    });
    connect(m_address, &QLineEdit::returnPressed, this, [this] {
        const QUrl url = QUrl::fromUserInput(m_address->text().trimmed());
        if (!url.isValid())
            return;
        if (auto *v = currentView())
            v->load(url);
        else
            openUrl(url);
    });
    connect(capture, &QToolButton::clicked, this, &BrowserTab::captureLinks);
    connect(external, &QToolButton::clicked, this, [this] {
        if (auto *v = currentView())
            QDesktopServices::openUrl(v->url());
    });
    updateBar();
}

void BrowserTab::openUrl(const QUrl &url)
{
    auto *page = new BrowserPage(BrowserService::instance()->profile(), QString());
    addPage(page, true, {});
    page->load(url);
}

void BrowserTab::addPage(BrowserPage *page, bool focus, const QString &banner)
{
    auto *view = new QWebEngineView(m_tabs);
    page->setParent(view);
    view->setPage(page);
    view->setProperty(kBanner, banner);
    const int index = m_tabs->addTab(view, tr("Cargando..."));
    connect(view, &QWebEngineView::titleChanged, this, [this, view](const QString &title) {
        const int i = m_tabs->indexOf(view);
        if (i >= 0) {
            m_tabs->setTabText(i, title.left(32));
            m_tabs->setTabToolTip(i, title);
        }
    });
    connect(view, &QWebEngineView::iconChanged, this, [this, view](const QIcon &icon) {
        const int i = m_tabs->indexOf(view);
        if (i >= 0)
            m_tabs->setTabIcon(i, icon);
    });
    connect(view, &QWebEngineView::urlChanged, this, [this, view] {
        if (view == currentView())
            updateBar();
    });
    connect(view->page(), &QWebEnginePage::windowCloseRequested, this, [this, view] {
        const int i = m_tabs->indexOf(view);
        if (i >= 0)
            closeTab(i);
    });
    if (focus || !banner.isEmpty()) {
        m_tabs->setCurrentIndex(index);
        if (!banner.isEmpty())
            Q_EMIT attention();
    }
    updateBar();
}

void BrowserTab::closePages(const QString &requestId)
{
    for (int i = m_tabs->count() - 1; i >= 0; --i) {
        auto *view = qobject_cast<QWebEngineView *>(m_tabs->widget(i));
        auto *page = view ? qobject_cast<BrowserPage *>(view->page()) : nullptr;
        if (page && page->requestId() == requestId) {
            m_tabs->removeTab(i);
            view->deleteLater();
        }
    }
    updateBar();
}

void BrowserTab::closeTab(int index)
{
    auto *view = qobject_cast<QWebEngineView *>(m_tabs->widget(index));
    if (!view)
        return;
    auto *page = qobject_cast<BrowserPage *>(view->page());
    const QString requestId = page ? page->requestId() : QString();
    m_tabs->removeTab(index);
    view->deleteLater();
    if (!requestId.isEmpty()) {
        // Si era la última pestaña de la petición, se da por cancelada
        bool remaining = false;
        for (int i = 0; i < m_tabs->count(); ++i) {
            auto *v = qobject_cast<QWebEngineView *>(m_tabs->widget(i));
            auto *p = v ? qobject_cast<BrowserPage *>(v->page()) : nullptr;
            if (p && p->requestId() == requestId)
                remaining = true;
        }
        if (!remaining)
            Q_EMIT requestClosed(requestId);
    }
    updateBar();
}

QWebEngineView *BrowserTab::currentView() const
{
    return qobject_cast<QWebEngineView *>(m_tabs->currentWidget());
}

void BrowserTab::updateBar()
{
    QWebEngineView *view = currentView();
    m_back->setEnabled(view && view->history()->canGoBack());
    m_forward->setEnabled(view && view->history()->canGoForward());
    m_reload->setEnabled(view != nullptr);
    if (!m_address->hasFocus())
        m_address->setText(view && view->url() != QUrl(QStringLiteral("about:blank")) ? view->url().toString() : QString());
    const QString banner = view ? view->property(kBanner).toString() : QString();
    m_banner->setText(banner);
    m_banner->setVisible(!banner.isEmpty());
}

void BrowserTab::captureLinks()
{
    QWebEngineView *view = currentView();
    if (!view)
        return;
    const QString title = view->title();
    view->page()->runJavaScript(
        QStringLiteral("Array.from(document.querySelectorAll('a[href]')).map(a => a.href)"
                       ".concat(Array.from(document.querySelectorAll('textarea, pre, code')).map(e => e.innerText))"
                       ".join('\\n')"),
        [this, title](const QVariant &result) {
            const QString text = result.toString();
            QStringList urls;
            for (const QString &line : text.split(QLatin1Char('\n')))
                if (!line.trimmed().isEmpty())
                    urls << line.trimmed();
            Q_EMIT linksCaptured(urls, title);
        });
}
