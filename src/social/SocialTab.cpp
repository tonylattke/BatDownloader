#include "SocialTab.h"

#include "browser/BrowserService.h"
#include "social/Accounts.h"

#include "app/Settings.h"
#include "core/LinkUtils.h"
#include "core/Net.h"
#include "plugins/MediaPlugin.h"

#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QDir>
#include <QHBoxLayout>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPainter>
#include <QPixmap>
#include <QPushButton>
#include <QStyle>
#include <QVBoxLayout>

namespace {
constexpr int kThumb = 180;

QIcon placeholderIcon(MediaItem::Kind kind)
{
    QPixmap pm(kThumb, kThumb);
    pm.fill(QColor(0x22, 0x25, 0x2d));
    QPainter p(&pm);
    p.setPen(QColor(0x6c, 0x73, 0x82));
    QFont f = p.font();
    f.setPointSize(28);
    p.setFont(f);
    p.drawText(pm.rect(), Qt::AlignCenter, kind == MediaItem::Image ? QStringLiteral("🖼") : kind == MediaItem::Audio ? QStringLiteral("♪") : QStringLiteral("▶"));
    return QIcon(pm);
}

QString itemLabel(const MediaItem &item)
{
    QString kind = item.kind == MediaItem::Image ? QObject::tr("Foto") : item.kind == MediaItem::Audio ? QObject::tr("Audio") : QObject::tr("Vídeo");
    QStringList details;
    if (item.height > 0)
        details << QStringLiteral("%1p").arg(item.height);
    else if (!item.heights.isEmpty())
        details << QStringLiteral("%1p").arg(item.heights.first());
    if (item.duration > 0)
        details << LinkUtils::formatEta(qint64(item.duration));
    if (item.size > 0)
        details << LinkUtils::formatBytes(item.size);
    QString title = item.title.isEmpty() ? item.fileName : item.title;
    if (title.size() > 40)
        title = title.left(38) + QStringLiteral("…");
    return QStringLiteral("[%1] %2\n%3").arg(kind, title, details.join(QStringLiteral(" · ")));
}
} // namespace

SocialTab::SocialTab(QWidget *parent)
    : QWidget(parent)
    , m_extractor(new MediaExtractor(this))
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(16, 12, 16, 12);

    auto *title = new QLabel(tr("<b style='font-size:15px'>Descargar de X/Twitter, Instagram, Facebook, YouTube, TikTok...</b>"), this);
    layout->addWidget(title);
    auto *hint = new QLabel(tr("Pega el enlace de un tweet, post, carrusel, reel, story, highlight, vídeo, álbum o perfil completo y pulsa "
                               "«Analizar». Para stories, grupos y contenido privado, inicia sesión una vez con los botones de abajo."),
                            this);
    hint->setWordWrap(true);
    hint->setStyleSheet(QStringLiteral("color:#6c7382;"));
    layout->addWidget(hint);

    auto *row = new QHBoxLayout;
    m_url = new QLineEdit(this);
    m_url->setPlaceholderText(QStringLiteral("https://x.com/usuario/status/123...   ·   https://www.instagram.com/p/...   ·   https://www.facebook.com/..."));
    m_url->setClearButtonEnabled(true);
    auto *paste = new QPushButton(tr("Pegar"), this);
    m_analyze = new QPushButton(tr("Analizar"), this);
    m_analyze->setObjectName(QStringLiteral("primary"));
    row->addWidget(m_url, 1);
    row->addWidget(paste);
    row->addWidget(m_analyze);
    layout->addLayout(row);

    auto *options = new QHBoxLayout;
    options->addWidget(new QLabel(tr("Calidad de vídeo:"), this));
    m_quality = new QComboBox(this);
    m_quality->addItems({tr("Mejor calidad"), tr("Hasta 1080p"), tr("Hasta 720p"), tr("Hasta 480p"), tr("Solo audio (MP3)")});
    m_quality->setCurrentIndex(Settings::instance()->socialQuality());
    options->addWidget(m_quality);
    options->addStretch(1);
    // Un botón por cuenta: muestra si hay sesión y la abre en el navegador integrado
    for (const Accounts::Platform &platform : Accounts::platforms()) {
        auto *button = new QPushButton(this);
        const QString id = platform.id;
        auto refresh = [button, id] {
            const Accounts::Platform *p = Accounts::byId(id);
            const bool on = p && Accounts::isLoggedIn(*p);
            button->setText(on ? QStringLiteral("✓ %1").arg(p->name) : tr("Iniciar sesión en %1").arg(p ? p->name : id));
            button->setToolTip(on ? tr("Sesión iniciada en %1").arg(p->name) : QString());
        };
        refresh();
        connect(BrowserService::instance(), &BrowserService::cookiesChanged, button, refresh);
        connect(button, &QPushButton::clicked, this, [this, id] {
            if (const Accounts::Platform *p = Accounts::byId(id))
                Q_EMIT openInBrowser(Accounts::isLoggedIn(*p) ? QUrl(QStringLiteral("https://") + p->domains.first()) : p->loginUrl);
        });
        options->addWidget(button);
    }
    layout->addLayout(options);

    m_status = new QLabel(this);
    m_status->setWordWrap(true);
    m_status->setTextInteractionFlags(Qt::TextSelectableByMouse);
    layout->addWidget(m_status);

    m_grid = new QListWidget(this);
    m_grid->setViewMode(QListView::IconMode);
    m_grid->setIconSize(QSize(kThumb, kThumb));
    m_grid->setGridSize(QSize(kThumb + 40, kThumb + 70));
    m_grid->setResizeMode(QListView::Adjust);
    m_grid->setMovement(QListView::Static);
    m_grid->setWordWrap(true);
    m_grid->setSpacing(6);
    m_grid->setSelectionMode(QAbstractItemView::NoSelection);
    layout->addWidget(m_grid, 1);

    auto *bottom = new QHBoxLayout;
    auto *all = new QPushButton(tr("Seleccionar todo"), this);
    auto *none = new QPushButton(tr("Ninguno"), this);
    m_toGrabber = new QPushButton(tr("Añadir al Capturador de Enlaces"), this);
    m_download = new QPushButton(tr("Descargar seleccionados"), this);
    m_download->setObjectName(QStringLiteral("primary"));
    bottom->addWidget(all);
    bottom->addWidget(none);
    bottom->addStretch(1);
    bottom->addWidget(m_toGrabber);
    bottom->addWidget(m_download);
    layout->addLayout(bottom);
    m_download->setEnabled(false);
    m_toGrabber->setEnabled(false);

    connect(paste, &QPushButton::clicked, this, [this] {
        const QStringList urls = LinkUtils::extractUrls(QApplication::clipboard()->text());
        if (!urls.isEmpty()) {
            m_url->setText(urls.first());
            analyze(urls.first());
        }
    });
    connect(m_analyze, &QPushButton::clicked, this, [this] { analyze(m_url->text().trimmed()); });
    connect(m_url, &QLineEdit::returnPressed, this, [this] { analyze(m_url->text().trimmed()); });
    connect(m_quality, &QComboBox::currentIndexChanged, this,
            [](int q) { Settings::instance()->setValue(QStringLiteral("social/quality"), q); });
    auto setAll = [this](bool on) {
        for (int i = 0; i < m_grid->count(); ++i)
            m_grid->item(i)->setCheckState(on ? Qt::Checked : Qt::Unchecked);
    };
    connect(all, &QPushButton::clicked, this, [setAll] { setAll(true); });
    connect(none, &QPushButton::clicked, this, [setAll] { setAll(false); });
    connect(m_grid, &QListWidget::itemClicked, this, [](QListWidgetItem *item) {
        item->setCheckState(item->checkState() == Qt::Checked ? Qt::Unchecked : Qt::Checked);
    });
    connect(m_download, &QPushButton::clicked, this, [this] { download(true); });
    connect(m_toGrabber, &QPushButton::clicked, this, [this] { download(false); });
}

void SocialTab::setBusy(bool busy, const QString &message)
{
    m_analyze->setEnabled(!busy);
    m_status->setText(message);
}

void SocialTab::analyze(const QString &input)
{
    const QStringList urls = LinkUtils::extractUrls(input);
    if (urls.isEmpty()) {
        m_status->setText(tr("Escribe o pega un enlace."));
        return;
    }
    const QString url = urls.first();
    m_url->setText(url);
    m_source = url;
    m_items.clear();
    m_grid->clear();
    m_download->setEnabled(false);
    m_toGrabber->setEnabled(false);
    setBusy(true, tr("Analizando %1 ...").arg(url));
    const int generation = ++m_generation;
    m_extractor->extract(url, [this, generation](const QList<MediaItem> &items, const QString &error) {
        if (generation != m_generation)
            return;
        if (items.isEmpty()) {
            setBusy(false, tr("No se encontró nada que descargar.\n%1").arg(error));
            return;
        }
        setBusy(false, tr("%n elemento(s) encontrados. Elige cuáles descargar.", nullptr, int(items.size())));
        showItems(items);
    });
}

void SocialTab::showItems(const QList<MediaItem> &items)
{
    m_items = items;
    for (int i = 0; i < items.size(); ++i) {
        const MediaItem &item = items[i];
        auto *w = new QListWidgetItem(placeholderIcon(item.kind), itemLabel(item), m_grid);
        w->setFlags(Qt::ItemIsEnabled | Qt::ItemIsUserCheckable);
        w->setCheckState(Qt::Checked);
        w->setToolTip(item.title.isEmpty() ? item.fileName : item.title);
        w->setTextAlignment(Qt::AlignHCenter | Qt::AlignTop);
        if (!item.thumbnail.isEmpty())
            loadThumbnail(i, item.thumbnail);
    }
    m_download->setEnabled(true);
    m_toGrabber->setEnabled(true);
}

void SocialTab::loadThumbnail(int row, const QString &url)
{
    const int generation = m_generation;
    Net::get(QUrl(url), this, [this, row, generation](const Net::Response &r) {
        if (generation != m_generation || row >= m_grid->count() || !r.ok())
            return;
        QImage image;
        if (!image.loadFromData(r.body))
            return;
        image = image.scaled(kThumb, kThumb, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        QPixmap canvas(kThumb, kThumb);
        canvas.fill(QColor(0x14, 0x16, 0x1b));
        QPainter p(&canvas);
        p.drawImage((kThumb - image.width()) / 2, (kThumb - image.height()) / 2, image);
        if (m_items.value(row).kind == MediaItem::Video) {
            // Marca de vídeo
            p.setRenderHint(QPainter::Antialiasing);
            p.setBrush(QColor(0, 0, 0, 150));
            p.setPen(Qt::NoPen);
            p.drawEllipse(QPoint(kThumb / 2, kThumb / 2), 22, 22);
            p.setBrush(Qt::white);
            const QPoint c(kThumb / 2 + 3, kThumb / 2);
            const QPoint tri[3] = {c + QPoint(-8, -11), c + QPoint(-8, 11), c + QPoint(11, 0)};
            p.drawPolygon(tri, 3);
        }
        p.end();
        m_grid->item(row)->setIcon(QIcon(canvas));
    });
}

void SocialTab::download(bool startNow)
{
    const int quality = m_quality->currentIndex();
    QList<CrawledLink> links;
    QString package;
    for (int i = 0; i < m_grid->count() && i < m_items.size(); ++i) {
        if (m_grid->item(i)->checkState() != Qt::Checked)
            continue;
        const MediaItem &item = m_items[i];
        if (package.isEmpty()) {
            package = item.uploader.isEmpty() ? item.title : item.uploader + QStringLiteral(" - ") + item.title;
            if (package.isEmpty())
                package = LinkUtils::hostOf(QUrl(m_source));
            package = LinkUtils::sanitizeFileName(package.left(80));
        }
        links << MediaPlugin::linkFor(item, quality, package);
    }
    if (links.isEmpty()) {
        m_status->setText(tr("No hay nada seleccionado."));
        return;
    }
    CrawlOptions options;
    QString base = Settings::instance()->downloadFolder();
    const QString sub = Settings::instance()->socialSubfolder().trimmed();
    if (!sub.isEmpty())
        base += QLatin1Char('/') + LinkUtils::sanitizeFileName(sub);
    options.folder = base;
    options.extract = false;
    options.autoStart = startNow;
    Q_EMIT downloadRequested(links, options);
    m_status->setText(startNow ? tr("%n elemento(s) añadidos a Descargas.", nullptr, int(links.size()))
                               : tr("%n elemento(s) añadidos al Capturador de Enlaces.", nullptr, int(links.size())));
}
