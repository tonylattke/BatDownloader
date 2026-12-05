#include "MainWindow.h"

#include "Settings.h"
#include "Theme.h"
#include "browser/BrowserService.h"
#include "browser/BrowserTab.h"
#include "core/ClipboardMonitor.h"
#include "core/DownloadManager.h"
#include "core/LinkUtils.h"
#include "core/Net.h"
#include "core/PackageModel.h"
#include "core/QueueStore.h"
#include "core/SpeedLimiter.h"
#include "decrypter/ClickNLoadServer.h"
#include "decrypter/DlcContainer.h"
#include "decrypter/FilecryptPlugin.h"
#include "extract/ExtractionManager.h"
#include "plugins/BrowserHosterPlugin.h"
#include "plugins/DirectHttpPlugin.h"
#include "plugins/GofilePlugin.h"
#include "plugins/MediaPlugin.h"
#include "plugins/MediafirePlugin.h"
#include "plugins/JCoreBoxPlugin.h"
#include "plugins/MegaPlugin.h"
#include "plugins/OneFichierPlugin.h"
#include "plugins/PixeldrainPlugin.h"
#include "plugins/PluginRegistry.h"
#include "social/SocialTab.h"
#include "ui/AddLinksDialog.h"
#include "ui/InfoPanel.h"
#include "ui/PackageView.h"
#include "ui/SettingsPage.h"
#include "ui/TaskbarProgress.h"
#include "ui/Toast.h"

#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QCloseEvent>
#include <QDesktopServices>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QMimeData>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QProcess>
#include <QPushButton>
#include <QSettings>
#include <QStatusBar>
#include <QStyle>
#include <QSystemTrayIcon>
#include <QTabWidget>
#include <QTimer>
#include <QToolBar>
#include <QTreeView>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
{
    setWindowTitle(QStringLiteral("BatDownloader"));
    resize(1400, 820);
    setAcceptDrops(true); // arrastrar .dlc, listas .txt o enlaces a la ventana

    m_downloads = new PackageModel(this);
    m_grabber = new PackageModel(this);
    m_registry = new PluginRegistry(this);
    m_cnl = new ClickNLoadServer(this);
    buildPlugins();
    m_manager = new DownloadManager(m_downloads, m_registry, this);
    m_crawler = new LinkCrawler(m_registry, m_grabber, this);
    m_extractor = new ExtractionManager(m_downloads, this);
    m_store = new QueueStore(m_downloads, m_grabber, this);
    m_clipboard = new ClipboardMonitor(this);

    buildUi();
    buildToolbar();
    buildTray();
    connectSignals();

    m_store->load();
    // Opciones que se aplican al arrancar
    for (const QString &key : {QStringLiteral("connection/speedLimit"), QStringLiteral("connection/proxy"),
                               QStringLiteral("general/clipboardMonitor"), QStringLiteral("browser/clickNLoad")})
        applySettings(key);

    const QByteArray geometry = QSettings().value(QStringLiteral("ui/geometry")).toByteArray();
    if (!geometry.isEmpty())
        restoreGeometry(geometry);

    m_taskbarProgress = new TaskbarProgress(this);
    auto *statusTimer = new QTimer(this);
    statusTimer->setInterval(1000);
    connect(statusTimer, &QTimer::timeout, this, &MainWindow::updateStatus);
    statusTimer->start();
}

MainWindow::~MainWindow() = default;

void MainWindow::buildPlugins()
{
    // Orden: primero los específicos; "direct" (cualquier http) el último
    m_filecrypt = new FilecryptPlugin(m_cnl);
    m_registry->add(m_filecrypt);
    m_registry->add(new GofilePlugin);
    m_registry->add(new PixeldrainPlugin);
    m_registry->add(new MediafirePlugin);
    m_registry->add(new MegaPlugin);
    m_registry->add(new OneFichierPlugin);
    m_registry->add(new JCoreBoxPlugin);
    m_registry->add(new MediaPlugin);
    m_registry->add(new BrowserHosterPlugin);
    m_registry->add(new DirectHttpPlugin);
}

void MainWindow::buildUi()
{
    m_tabs = new QTabWidget(this);
    m_tabs->setDocumentMode(true);
    setCentralWidget(m_tabs);

    m_tabs->addTab(buildDownloadsTab(), style()->standardIcon(QStyle::SP_ArrowDown), tr("Descargas"));
    m_tabs->addTab(buildGrabberTab(), style()->standardIcon(QStyle::SP_FileDialogContentsView), tr("Capturador de Enlaces"));

    m_browser = new BrowserTab(this);
    BrowserService::instance()->setTab(m_browser);
    m_tabs->addTab(m_browser, style()->standardIcon(QStyle::SP_DriveNetIcon), tr("Navegador"));

    m_social = new SocialTab(this);
    m_tabs->addTab(m_social, style()->standardIcon(QStyle::SP_MediaPlay), tr("Redes sociales"));

    m_settingsPage = new SettingsPage(this);
    m_tabs->addTab(m_settingsPage, style()->standardIcon(QStyle::SP_FileDialogDetailedView), tr("Opciones"));

    connect(m_tabs, &QTabWidget::currentChanged, this, [this](int index) {
        if (m_tabs->widget(index) == m_browser)
            m_tabs->setTabIcon(index, style()->standardIcon(QStyle::SP_DriveNetIcon));
    });

    // Menús
    QMenu *file = menuBar()->addMenu(tr("&Archivo"));
    file->addAction(tr("Añadir enlaces..."), QKeySequence(Qt::CTRL | Qt::Key_N), this, [this] { showAddLinks(); });
    file->addAction(tr("Añadir enlaces del portapapeles"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_V), this, [this] {
        const QString text = QApplication::clipboard()->text();
        if (!LinkUtils::extractUrls(text).isEmpty()) {
            m_crawler->addText(text);
            m_tabs->setCurrentIndex(1);
        }
    });
    file->addAction(tr("Abrir contenedor DLC o lista de enlaces..."), QKeySequence(Qt::CTRL | Qt::Key_O), this, [this] {
        const QStringList paths = QFileDialog::getOpenFileNames(
            this, tr("Abrir contenedor DLC o lista de enlaces"), QString(),
            tr("Contenedores y listas (*.dlc *.txt);;Contenedores DLC (*.dlc);;Texto (*.txt);;Todos (*)"));
        if (paths.isEmpty())
            return;
        const QString text = openFiles(paths);
        if (!LinkUtils::extractUrls(text).isEmpty())
            m_crawler->addText(text);
        m_tabs->setCurrentWidget(m_grabberView->parentWidget());
    });
    file->addSeparator();
    file->addAction(tr("Abrir carpeta de descargas"), this, [] {
        QDir().mkpath(Settings::instance()->downloadFolder());
        QDesktopServices::openUrl(QUrl::fromLocalFile(Settings::instance()->downloadFolder()));
    });
    file->addSeparator();
    file->addAction(tr("Salir"), QKeySequence::Quit, this, [this] {
        m_quitting = true;
        close();
    });
    QMenu *settings = menuBar()->addMenu(tr("A&justes"));
    settings->addAction(tr("Opciones"), this, [this] { m_tabs->setCurrentWidget(m_settingsPage); });
    QMenu *tools = menuBar()->addMenu(tr("&Herramientas"));
    tools->addAction(tr("Redes sociales (X, Instagram...)"), this, [this] { m_tabs->setCurrentWidget(m_social); });
    tools->addAction(tr("Navegador integrado"), this, [this] { m_tabs->setCurrentWidget(m_browser); });
    tools->addAction(tr("Herramientas externas (yt-dlp, gallery-dl, 7-Zip)"), this,
                     [this] { m_tabs->setCurrentWidget(m_settingsPage); });
    QMenu *help = menuBar()->addMenu(tr("A&yuda"));
    help->addAction(tr("Acerca de BatDownloader"), this, [this] {
        QMessageBox::about(this, tr("Acerca de BatDownloader"),
                           tr("<b>BatDownloader %1</b><br>Gestor de descargas con navegador integrado, filecrypt, "
                              "Click'n'Load, hosters gratis, X/Twitter, Instagram y extracción automática.<br><br>"
                              "Usa yt-dlp, gallery-dl, FFmpeg y 7-Zip.")
                               .arg(QApplication::applicationVersion()));
    });

    // Barra de estado
    m_statusMessage = new QLabel(this);
    m_statusSpeed = new QLabel(this);
    m_statusCnl = new QLabel(this);
    m_countdownCancel = new QPushButton(tr("Cancelar"), this);
    m_countdownCancel->hide();
    statusBar()->addWidget(m_statusMessage, 1);
    statusBar()->addPermanentWidget(m_countdownCancel);
    statusBar()->addPermanentWidget(m_statusCnl);
    statusBar()->addPermanentWidget(m_statusSpeed);
    connect(m_countdownCancel, &QPushButton::clicked, this, &MainWindow::cancelCountdown);
}

QWidget *MainWindow::buildDownloadsTab()
{
    auto *page = new QWidget(this);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    m_downloadsView = new PackageView(m_downloads, QStringLiteral("downloads"), {PackageModel::Avail}, page);
    layout->addWidget(m_downloadsView, 1);
    layout->addWidget(new InfoPanel(m_downloads, InfoPanel::Downloads, page));

    auto *bar = new QWidget(page);
    bar->setObjectName(QStringLiteral("bottomBar"));
    auto *h = new QHBoxLayout(bar);
    h->setContentsMargins(6, 4, 6, 4);
    auto *add = new QPushButton(style()->standardIcon(QStyle::SP_FileDialogNewFolder), tr("Añadir enlaces"), bar);
    auto *search = new QLineEdit(bar);
    search->setPlaceholderText(tr("Escribe el nombre de archivo que estás buscando..."));
    search->setClearButtonEnabled(true);
    h->addWidget(add);
    h->addWidget(search, 1);
    layout->addWidget(bar);

    connect(add, &QPushButton::clicked, this, [this] { showAddLinks(); });
    connect(search, &QLineEdit::textChanged, m_downloadsView, &PackageView::setFilter);
    m_downloadsView->setMenuBuilder([this](QMenu *menu) { buildDownloadsMenu(menu); });
    connect(m_downloadsView, &PackageView::linkActivated, this, [](DownloadLink *l) {
        if (!l->filePath.isEmpty() && QFile::exists(l->filePath))
            QDesktopServices::openUrl(QUrl::fromLocalFile(l->filePath));
    });
    connect(m_downloadsView, &PackageView::deletePressed, this, [this] {
        const QList<DownloadLink *> links = m_downloadsView->selectedLinks();
        if (links.isEmpty())
            return;
        if (QMessageBox::question(this, tr("Eliminar"), tr("¿Quitar %n enlace(s) de la lista? Los archivos no se borran.", nullptr, int(links.size())))
            == QMessageBox::Yes)
            removeDownloads(links, false);
    });
    return page;
}

QWidget *MainWindow::buildGrabberTab()
{
    auto *page = new QWidget(this);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    m_grabberView = new PackageView(m_grabber, QStringLiteral("grabber"),
                                    {PackageModel::Connection, PackageModel::Status, PackageModel::Speed, PackageModel::Remaining,
                                     PackageModel::Done, PackageModel::Progress},
                                    page);
    layout->addWidget(m_grabberView, 1);
    layout->addWidget(new InfoPanel(m_grabber, InfoPanel::Grabber, page));

    auto *bar = new QWidget(page);
    bar->setObjectName(QStringLiteral("bottomBar"));
    auto *h = new QHBoxLayout(bar);
    h->setContentsMargins(6, 4, 6, 4);
    auto *add = new QPushButton(style()->standardIcon(QStyle::SP_FileDialogNewFolder), tr("Añadir enlaces"), bar);
    auto *search = new QLineEdit(bar);
    search->setPlaceholderText(tr("Escribe el nombre de archivo que estás buscando..."));
    search->setClearButtonEnabled(true);
    m_grabberStatus = new QLabel(bar);
    auto *clear = new QPushButton(tr("Vaciar lista"), bar);
    auto *toDownloads = new QPushButton(tr("Añadir a Descargas"), bar);
    auto *startAll = new QPushButton(style()->standardIcon(QStyle::SP_MediaPlay), tr("Iniciar todas las descargas"), bar);
    startAll->setObjectName(QStringLiteral("primary"));
    h->addWidget(add);
    h->addWidget(search, 1);
    h->addWidget(m_grabberStatus);
    h->addWidget(clear);
    h->addWidget(toDownloads);
    h->addWidget(startAll);
    layout->addWidget(bar);

    connect(add, &QPushButton::clicked, this, [this] { showAddLinks(); });
    connect(search, &QLineEdit::textChanged, m_grabberView, &PackageView::setFilter);
    connect(clear, &QPushButton::clicked, this, [this] {
        if (!m_grabber->packages().isEmpty()
            && QMessageBox::question(this, tr("Vaciar"), tr("¿Quitar todos los enlaces del Capturador?")) == QMessageBox::Yes)
            m_grabber->clear();
    });
    connect(toDownloads, &QPushButton::clicked, this, [this] {
        QList<FilePackage *> selected = m_grabberView->touchedPackages();
        moveToDownloads(selected.isEmpty() ? m_grabber->packages() : selected, false);
    });
    connect(startAll, &QPushButton::clicked, this, [this] { moveToDownloads(m_grabber->packages(), true); });
    m_grabberView->setMenuBuilder([this](QMenu *menu) { buildGrabberMenu(menu); });
    connect(m_grabberView, &PackageView::deletePressed, this, [this] { m_grabber->removeLinks(m_grabberView->selectedLinks()); });
    return page;
}

void MainWindow::buildToolbar()
{
    QToolBar *bar = addToolBar(tr("Principal"));
    bar->setObjectName(QStringLiteral("mainToolbar"));
    bar->setMovable(false);
    bar->setIconSize(QSize(20, 20));
    bar->setToolButtonStyle(Qt::ToolButtonIconOnly);

    m_startAction = bar->addAction(style()->standardIcon(QStyle::SP_MediaPlay), tr("Iniciar descargas"));
    m_stopAction = bar->addAction(style()->standardIcon(QStyle::SP_MediaStop), tr("Detener descargas"));
    m_stopAction->setEnabled(false);
    connect(m_startAction, &QAction::triggered, this, [this] {
        cancelCountdown();
        m_manager->start();
    });
    connect(m_stopAction, &QAction::triggered, this, [this] {
        cancelCountdown();
        m_manager->stop();
    });
    bar->addSeparator();
    const QList<QPair<QStyle::StandardPixmap, QString>> moves = {{QStyle::SP_ArrowUp, tr("Mover al principio")},
                                                                 {QStyle::SP_ArrowUp, tr("Subir")},
                                                                 {QStyle::SP_ArrowDown, tr("Bajar")},
                                                                 {QStyle::SP_ArrowDown, tr("Mover al final")}};
    const QList<int> modes = {PackageModel::Top, PackageModel::Up, PackageModel::Down, PackageModel::Bottom};
    for (int i = 0; i < moves.size(); ++i) {
        QAction *a = bar->addAction(style()->standardIcon(moves[i].first), moves[i].second);
        if (i == 0 || i == 3) {
            // Distingue "al principio/final" de "subir/bajar" con una flecha doble
            a->setIcon(style()->standardIcon(i == 0 ? QStyle::SP_TitleBarShadeButton : QStyle::SP_TitleBarUnshadeButton));
        }
        const int mode = modes[i];
        connect(a, &QAction::triggered, this, [this, mode] { moveSelection(mode); });
    }
    bar->addSeparator();
    QAction *add = bar->addAction(style()->standardIcon(QStyle::SP_FileDialogNewFolder), tr("Añadir enlaces"));
    connect(add, &QAction::triggered, this, [this] { showAddLinks(); });
    m_clipboardAction = bar->addAction(style()->standardIcon(QStyle::SP_DialogSaveButton), tr("Vigilar el portapapeles"));
    m_clipboardAction->setCheckable(true);
    m_clipboardAction->setChecked(Settings::instance()->clipboardMonitor());
    connect(m_clipboardAction, &QAction::toggled, this,
            [](bool on) { Settings::instance()->setValue(QStringLiteral("general/clipboardMonitor"), on); });
    m_shutdownAction = bar->addAction(style()->standardIcon(QStyle::SP_BrowserStop), tr("Apagar el equipo al terminar"));
    m_shutdownAction->setCheckable(true);
}

void MainWindow::buildTray()
{
    if (!QSystemTrayIcon::isSystemTrayAvailable())
        return;
    m_tray = new QSystemTrayIcon(windowIcon().isNull() ? QApplication::windowIcon() : windowIcon(), this);
    m_tray->setToolTip(QStringLiteral("BatDownloader"));
    auto *menu = new QMenu(this);
    menu->addAction(tr("Mostrar BatDownloader"), this, [this] {
        showNormal();
        raise();
        activateWindow();
    });
    menu->addAction(m_startAction);
    menu->addAction(m_stopAction);
    menu->addSeparator();
    menu->addAction(tr("Salir"), this, [this] {
        m_quitting = true;
        close();
    });
    m_tray->setContextMenu(menu);
    connect(m_tray, &QSystemTrayIcon::activated, this, [this](QSystemTrayIcon::ActivationReason reason) {
        if (reason == QSystemTrayIcon::Trigger || reason == QSystemTrayIcon::DoubleClick) {
            if (isVisible() && !isMinimized()) {
                hide();
            } else {
                showNormal();
                raise();
                activateWindow();
            }
        }
    });
    m_tray->show();
}

void MainWindow::connectSignals()
{
    BrowserService *browser = BrowserService::instance();
    connect(m_browser, &BrowserTab::requestClosed, browser, &BrowserService::requestClosed);
    connect(m_browser, &BrowserTab::attention, this, [this] {
        m_tabs->setCurrentWidget(m_browser);
        if (!isActiveWindow())
            QApplication::alert(this);
    });
    connect(m_browser, &BrowserTab::linksCaptured, this, [this](const QStringList &urls, const QString &title) {
        CrawlOptions options;
        Q_UNUSED(title)
        m_crawler->addText(urls.join(QLatin1Char('\n')), options);
        m_tabs->setCurrentWidget(m_grabberView->parentWidget());
    });
    connect(browser, &BrowserService::manualDownload, this, [this](const QUrl &url, const QString &fileName, const QString &referer) {
        CrawledLink link;
        link.url = url.toString();
        link.name = fileName;
        link.pluginId = QStringLiteral("direct");
        link.availability = Availability::Online;
        if (!referer.isEmpty())
            link.extra.insert(QStringLiteral("headers"), QVariantMap{{QStringLiteral("Referer"), referer}});
        CrawlOptions options;
        options.autoStart = true;
        m_crawler->addCrawled({link}, options);
        notify(tr("Descarga añadida"), fileName);
    });

    connect(m_crawler, &LinkCrawler::busyChanged, this, [this](int crawls, int checks) {
        QStringList parts;
        if (crawls > 0)
            parts << tr("Rastreando %n contenedor(es)...", nullptr, crawls);
        if (checks > 0)
            parts << tr("Comprobando %n enlace(s)...", nullptr, checks);
        m_grabberStatus->setText(parts.join(QStringLiteral("  ")));
    });
    connect(m_crawler, &LinkCrawler::message, this, [this](const QString &text) {
        m_statusMessage->setText(text);
        statusBar()->showMessage(text, 8000);
    });
    connect(m_crawler, &LinkCrawler::autoStartRequested, this, [this](const QList<FilePackage *> &packages) {
        moveToDownloads(packages, true);
    });

    connect(m_social, &SocialTab::downloadRequested, this, [this](const QList<CrawledLink> &links, const CrawlOptions &options) {
        m_crawler->addCrawled(links, options);
        if (!options.autoStart)
            m_tabs->setCurrentWidget(m_grabberView->parentWidget());
    });
    connect(m_social, &SocialTab::openInBrowser, this, [this](const QUrl &url) {
        m_browser->openUrl(url);
        m_tabs->setCurrentWidget(m_browser);
    });

    connect(m_manager, &DownloadManager::runningChanged, this, [this](bool running) {
        m_startAction->setEnabled(!running);
        m_stopAction->setEnabled(running);
    });
    connect(m_manager, &DownloadManager::packageFinished, this, [this](FilePackage *package) {
        // Un solo archivo ya tiene su aviso de descarga completada
        if (package->links.size() > 1) {
            const QString folder = package->folder;
            popup(Toast::Done, tr("Paquete completado"), package->name,
                  [folder] { QDesktopServices::openUrl(QUrl::fromLocalFile(folder)); });
        }
        m_extractor->processPackage(package);
    });
    connect(m_manager, &DownloadManager::linkFinished, this, [this](const QString &name, const QString &path, qint64 size) {
        const QString message = size > 0 ? QStringLiteral("%1\n%2").arg(name, LinkUtils::formatBytes(size)) : name;
        m_statusMessage->setText(tr("Descarga completada: %1").arg(name));
        // Al pulsar el aviso se abre la carpeta con el archivo seleccionado
        popup(Toast::Done, tr("Descarga completada"), message, [path] {
            if (path.isEmpty())
                return;
#ifdef Q_OS_WIN
            QProcess::startDetached(QStringLiteral("explorer.exe"),
                                    {QStringLiteral("/select,"), QDir::toNativeSeparators(path)});
#else
            QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(path).absolutePath()));
#endif
        });
    });
    connect(m_manager, &DownloadManager::allFinished, this, &MainWindow::onAllFinished);
    connect(m_manager, &DownloadManager::notify, this, &MainWindow::notify);
    connect(m_manager, &DownloadManager::userNeeded, this, [this](const QString &message) {
        notify(tr("Se necesita tu ayuda"), message);
        int index = m_tabs->indexOf(m_browser);
        if (m_tabs->currentIndex() != index)
            m_tabs->setTabIcon(index, style()->standardIcon(QStyle::SP_MessageBoxWarning));
    });
    m_manager->setFileExistsHandler([this](const QString &path) {
        QMessageBox box(QMessageBox::Question, tr("El archivo ya existe"),
                        tr("«%1» ya existe en\n%2\n\n¿Qué quieres hacer?")
                            .arg(QFileInfo(path).fileName(), QDir::toNativeSeparators(QFileInfo(path).absolutePath())),
                        QMessageBox::NoButton, this);
        QPushButton *rename = box.addButton(tr("Renombrar"), QMessageBox::AcceptRole);
        QPushButton *overwrite = box.addButton(tr("Sobrescribir"), QMessageBox::DestructiveRole);
        box.addButton(tr("Omitir"), QMessageBox::RejectRole);
        box.setDefaultButton(rename);
        box.exec();
        if (box.clickedButton() == rename)
            return FileExistsAction::Rename;
        if (box.clickedButton() == overwrite)
            return FileExistsAction::Overwrite;
        return FileExistsAction::Skip;
    });

    connect(m_extractor, &ExtractionManager::notify, this, &MainWindow::notify);
    connect(m_extractor, &ExtractionManager::crcFailed, this, [this](const QList<DownloadLink *> &links) {
        if (Settings::instance()->restartOnCrcFail())
            m_manager->resetLinks(links);
    });
    connect(m_extractor, &ExtractionManager::packageProcessed, this, [this](FilePackage *package, bool ok) {
        if (ok && Settings::instance()->removeFinished() == 2) {
            m_manager->releaseLinks(package->links);
            m_downloads->removePackages({package});
        }
    });

    connect(m_cnl, &ClickNLoadServer::received, this, &MainWindow::onClickNLoad);
    connect(m_cnl, &ClickNLoadServer::dlcReceived, this, [this](const QByteArray &dlc, const CnlPackage &package) {
        openDlc(dlc, package.packageName.isEmpty() ? tr("Click'n'Load") : package.packageName, package.passwords);
        showNormal();
        raise();
        activateWindow();
    });
    connect(m_cnl, &ClickNLoadServer::error, this, [this](const QString &message) { notify(tr("Click'n'Load"), message); });

    connect(m_clipboard, &ClipboardMonitor::linksFound, this, [this](const QString &text, const QStringList &urls) {
        // Si todo lo copiado es nuevo se pasa el texto entero (puede traer contraseñas)
        const bool allNew = urls.size() == LinkUtils::extractUrls(text).size();
        m_crawler->addText(allNew ? text : urls.join(QLatin1Char('\n')));
        QString message = urls.first();
        if (urls.size() > 1)
            message += QLatin1Char('\n') + tr("y %n más", nullptr, int(urls.size() - 1));
        message += QLatin1Char('\n') + tr("Añadido al Capturador de enlaces");
        m_statusMessage->setText(tr("Portapapeles: %n enlace(s) nuevos", nullptr, int(urls.size())));
        popup(Toast::Link, urls.size() == 1 ? tr("Nuevo enlace detectado") : tr("%n enlaces nuevos detectados", nullptr, int(urls.size())),
              message, [this] { bringToFront(m_grabberView->parentWidget()); });
    });

    connect(Settings::instance(), &Settings::changed, this, &MainWindow::applySettings);
    connect(m_settingsPage, &SettingsPage::clearBrowserDataRequested, this, [] { BrowserService::instance()->clearCookies(); });
    connect(m_settingsPage, &SettingsPage::openInBrowser, this, [this](const QUrl &url) {
        m_browser->openUrl(url);
        m_tabs->setCurrentWidget(m_browser);
    });
    connect(m_settingsPage, &SettingsPage::restartRequested, this, [this] {
        m_restarting = true;
        m_quitting = true;
        close();
    });
}

void MainWindow::applySettings(const QString &key)
{
    Settings *s = Settings::instance();
    if (key == QStringLiteral("connection/speedLimit")) {
        SpeedLimiter::setLimit(qint64(s->speedLimitKiB()) * 1024);
    } else if (key == QStringLiteral("connection/proxy")) {
        Net::applyProxy(s->proxy());
    } else if (key == QStringLiteral("general/clipboardMonitor")) {
        m_clipboard->setEnabled(s->clipboardMonitor());
        if (m_clipboardAction && m_clipboardAction->isChecked() != s->clipboardMonitor())
            m_clipboardAction->setChecked(s->clipboardMonitor());
    } else if (key == QStringLiteral("browser/clickNLoad") || key == QStringLiteral("browser/clickNLoadPort")) {
        m_cnl->stop();
        if (s->clickNLoad()) {
            const quint16 port = quint16(s->clickNLoadPort());
            if (!m_cnl->start(port))
                m_statusCnl->setText(tr("Click'n'Load: puerto %1 ocupado (¿JDownloader abierto?)").arg(port));
            else
                m_statusCnl->setText(tr("Click'n'Load activo"));
        } else {
            m_cnl->stop();
            m_statusCnl->setText(QString());
        }
    }
}

void MainWindow::openArguments(const QStringList &arguments)
{
    QStringList texts;
    QStringList files;
    for (const QString &arg : arguments) {
        if (arg.contains(QStringLiteral("://")))
            texts << arg;
        else
            files << arg;
    }
    texts << openFiles(files);
    const QString text = texts.join(QLatin1Char('\n'));
    if (!LinkUtils::extractUrls(text).isEmpty())
        m_crawler->addText(text);
    if (!files.isEmpty() || !LinkUtils::extractUrls(text).isEmpty())
        m_tabs->setCurrentWidget(m_grabberView->parentWidget());
}

QString MainWindow::openFiles(const QStringList &paths)
{
    QStringList texts;
    for (const QString &path : paths) {
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly) || f.size() > 10 * 1024 * 1024)
            continue;
        const QByteArray data = f.readAll();
        if (path.endsWith(QStringLiteral(".dlc"), Qt::CaseInsensitive) || Dlc::looksLikeDlc(data))
            openDlc(data, QFileInfo(path).completeBaseName());
        else
            texts << QString::fromUtf8(data);
    }
    return texts.join(QLatin1Char('\n'));
}

void MainWindow::openDlc(const QByteArray &data, const QString &sourceName, const QStringList &extraPasswords)
{
    m_statusMessage->setText(tr("Descifrando contenedor DLC %1 ...").arg(sourceName));
    Dlc::decrypt(data, this, [this, sourceName, extraPasswords](const QList<Dlc::Package> &packages, const QString &error) {
        if (packages.isEmpty()) {
            const QString message = tr("No se pudo abrir el contenedor DLC %1: %2").arg(sourceName, error);
            m_statusMessage->setText(message);
            notify(tr("Contenedor DLC"), message);
            return;
        }
        int total = 0;
        for (const Dlc::Package &package : packages) {
            CrawlOptions options;
            options.packageName = package.name.isEmpty() ? sourceName : package.name;
            const QStringList passwords = package.passwords + extraPasswords;
            options.password = passwords.value(0);
            options.comment = package.comment;
            const QStringList urls = package.urls();
            total += int(urls.size());
            m_crawler->addUrls(urls, options);
        }
        const QString message = tr("Contenedor DLC %1: %n enlace(s) añadidos al Capturador", nullptr, total).arg(sourceName);
        m_statusMessage->setText(message);
        statusBar()->showMessage(message, 8000);
        m_tabs->setCurrentWidget(m_grabberView->parentWidget());
    });
}

void MainWindow::dragEnterEvent(QDragEnterEvent *event)
{
    if (event->mimeData()->hasUrls() || event->mimeData()->hasText())
        event->acceptProposedAction();
}

void MainWindow::dropEvent(QDropEvent *event)
{
    const QMimeData *mime = event->mimeData();
    QStringList files;
    QStringList texts;
    for (const QUrl &url : mime->urls()) {
        if (url.isLocalFile())
            files << url.toLocalFile();
        else
            texts << url.toString();
    }
    if (files.isEmpty() && texts.isEmpty() && mime->hasText())
        texts << mime->text();
    texts << openFiles(files);
    const QString text = texts.join(QLatin1Char('\n'));
    if (!LinkUtils::extractUrls(text).isEmpty())
        m_crawler->addText(text);
    m_tabs->setCurrentWidget(m_grabberView->parentWidget());
    event->acceptProposedAction();
}

void MainWindow::startupAutoStart()
{
    Settings *s = Settings::instance();
    const int mode = s->autoStart();
    const bool start = mode == 1 || (mode == 2 && s->wasRunning());
    if (!start || m_downloads->packages().isEmpty())
        return;
    if (!s->startCountdown()) {
        m_manager->start();
        return;
    }
    m_countdownLeft = qMax(1, s->countdownSeconds());
    m_countdownTimer = new QTimer(this);
    m_countdownTimer->setInterval(1000);
    m_countdownCancel->show();
    m_statusMessage->setText(tr("Las descargas empiezan en %1 s").arg(m_countdownLeft));
    connect(m_countdownTimer, &QTimer::timeout, this, [this] {
        if (--m_countdownLeft <= 0) {
            cancelCountdown();
            m_manager->start();
            return;
        }
        m_statusMessage->setText(tr("Las descargas empiezan en %1 s").arg(m_countdownLeft));
    });
    m_countdownTimer->start();
}

void MainWindow::cancelCountdown()
{
    if (!m_countdownTimer)
        return;
    m_countdownTimer->stop();
    m_countdownTimer->deleteLater();
    m_countdownTimer = nullptr;
    m_countdownCancel->hide();
    m_statusMessage->clear();
}

void MainWindow::showAddLinks(const QString &initial)
{
    QString text = initial;
    if (text.isEmpty()) {
        const QString clip = QApplication::clipboard()->text();
        if (!LinkUtils::extractUrls(clip).isEmpty())
            text = LinkUtils::extractUrls(clip).join(QLatin1Char('\n'));
    }
    AddLinksDialog dialog(text, this);
    if (dialog.exec() != QDialog::Accepted)
        return;
    m_clipboard->ignoreNext(QApplication::clipboard()->text());
    const CrawlOptions options = dialog.options();
    m_crawler->addText(dialog.text(), options);
    if (!options.autoStart)
        m_tabs->setCurrentWidget(m_grabberView->parentWidget());
}

void MainWindow::moveToDownloads(const QList<FilePackage *> &packages, bool start)
{
    if (packages.isEmpty())
        return;
    QList<FilePackage *> list = packages;
    for (FilePackage *p : std::as_const(list))
        LinkCrawler::mergeMirrors(m_grabber, p);
    // mergeMirrors no deja paquetes vacíos, pero por si acaso
    QList<FilePackage *> valid;
    for (FilePackage *p : std::as_const(list))
        if (m_grabber->packages().contains(p))
            valid << p;
    const QList<FilePackage *> taken = m_grabber->takePackages(valid);
    for (FilePackage *p : taken) {
        // Los enlaces fuera de línea no pasan a Descargas
        QList<DownloadLink *> keep;
        for (DownloadLink *l : std::as_const(p->links)) {
            if (l->availability == Availability::Offline) {
                delete l;
                continue;
            }
            l->state = LinkState::Idle;
            l->status.clear();
            keep << l;
        }
        p->links = keep;
        if (p->links.isEmpty()) {
            delete p;
            continue;
        }
        if (FilePackage *existing = m_downloads->findPackage(p->name, p->folder)) {
            QList<DownloadLink *> links = p->links;
            p->links.clear();
            delete p;
            existing->finishedNotified = false;
            m_downloads->addLinks(existing, links);
        } else {
            p->finishedNotified = false;
            m_downloads->addPackage(p);
        }
    }
    m_tabs->setCurrentWidget(m_downloadsView->parentWidget());
    if (start)
        m_manager->start();
}

void MainWindow::removeDownloads(const QList<DownloadLink *> &links, bool deleteFiles)
{
    m_manager->releaseLinks(links);
    if (deleteFiles) {
        for (const DownloadLink *l : links) {
            if (!l->filePath.isEmpty())
                QFile::remove(l->filePath);
            if (l->package && !l->name.isEmpty()) {
                const QString base = QDir(l->package->folder).filePath(l->name);
                QFile::remove(base + QStringLiteral(".part"));
                QFile::remove(base + QStringLiteral(".bdpart"));
            }
        }
    }
    m_downloads->removeLinks(links);
}

PackageView *MainWindow::currentView() const
{
    if (m_tabs->currentWidget() == m_grabberView->parentWidget())
        return m_grabberView;
    return m_downloadsView;
}

void MainWindow::moveSelection(int mode)
{
    PackageView *view = currentView();
    view->model()->moveItems(view->selectedPackages(), view->directlySelectedLinks(), PackageModel::MoveMode(mode));
}

void MainWindow::editPassword(const QList<FilePackage *> &packages, PackageModel *model)
{
    if (packages.isEmpty())
        return;
    bool ok = false;
    const QString pw = QInputDialog::getText(this, tr("Contraseña de extracción"), tr("Contraseña para %n paquete(s):", nullptr, int(packages.size())),
                                             QLineEdit::Normal, packages.first()->password, &ok);
    if (!ok)
        return;
    for (FilePackage *p : packages) {
        p->password = pw;
        model->packageChanged(p);
    }
    Q_EMIT model->structureChanged();
}

void MainWindow::buildDownloadsMenu(QMenu *menu)
{
    const QList<DownloadLink *> links = m_downloadsView->selectedLinks();
    const QList<FilePackage *> packages = m_downloadsView->touchedPackages();
    if (links.isEmpty())
        return;
    menu->addAction(style()->standardIcon(QStyle::SP_MediaPlay), tr("Iniciar"), this, [this, links] { m_manager->startLinks(links); });
    menu->addAction(style()->standardIcon(QStyle::SP_MediaStop), tr("Detener"), this, [this, links] { m_manager->stopLinks(links); });
    menu->addAction(style()->standardIcon(QStyle::SP_BrowserReload), tr("Reiniciar (borra lo descargado)"), this, [this, links] {
        if (QMessageBox::question(this, tr("Reiniciar"), tr("¿Volver a descargar %n enlace(s) desde cero?", nullptr, int(links.size())))
            == QMessageBox::Yes)
            m_manager->resetLinks(links);
    });
    menu->addSeparator();
    if (links.size() == 1 && !links.first()->filePath.isEmpty() && QFile::exists(links.first()->filePath)) {
        const QString path = links.first()->filePath;
        menu->addAction(tr("Abrir archivo"), this, [path] { QDesktopServices::openUrl(QUrl::fromLocalFile(path)); });
    }
    if (packages.size() == 1) {
        const QString folder = packages.first()->folder;
        menu->addAction(style()->standardIcon(QStyle::SP_DirOpenIcon), tr("Abrir carpeta"), this, [folder] {
            QDir().mkpath(folder);
            QDesktopServices::openUrl(QUrl::fromLocalFile(folder));
        });
    }
    menu->addAction(tr("Extraer ahora"), this, [this, packages] {
        for (FilePackage *p : packages)
            m_extractor->processPackage(p, true);
    });
    menu->addAction(tr("Contraseña de extracción..."), this, [this, packages] { editPassword(packages, m_downloads); });
    if (packages.size() == 1) {
        FilePackage *p = packages.first();
        menu->addAction(tr("Renombrar paquete"), this, [this, p] {
            bool ok = false;
            const QString name = QInputDialog::getText(this, tr("Renombrar paquete"), tr("Nombre:"), QLineEdit::Normal, p->name, &ok);
            if (ok && !name.trimmed().isEmpty()) {
                p->name = LinkUtils::sanitizeFileName(name);
                m_downloads->packageChanged(p);
                Q_EMIT m_downloads->structureChanged();
            }
        });
    }
    const bool allEnabled = std::all_of(links.begin(), links.end(), [](const DownloadLink *l) { return l->enabled; });
    menu->addAction(allEnabled ? tr("Desactivar") : tr("Activar"), this, [this, links, allEnabled] {
        if (allEnabled)
            m_manager->releaseLinks(links);
        for (DownloadLink *l : links) {
            l->enabled = !allEnabled;
            m_downloads->linkChanged(l);
        }
        Q_EMIT m_downloads->structureChanged();
    });
    menu->addAction(tr("Copiar URL"), this, [this, links] {
        QStringList urls;
        for (const DownloadLink *l : links)
            urls << l->url;
        m_clipboard->ignoreNext(urls.join(QLatin1Char('\n')));
        QApplication::clipboard()->setText(urls.join(QLatin1Char('\n')));
    });
    menu->addSeparator();
    QMenu *move = menu->addMenu(tr("Mover"));
    move->addAction(tr("Al principio"), this, [this] { moveSelection(PackageModel::Top); });
    move->addAction(tr("Subir"), this, [this] { moveSelection(PackageModel::Up); });
    move->addAction(tr("Bajar"), this, [this] { moveSelection(PackageModel::Down); });
    move->addAction(tr("Al final"), this, [this] { moveSelection(PackageModel::Bottom); });
    menu->addSeparator();
    menu->addAction(style()->standardIcon(QStyle::SP_TrashIcon), tr("Quitar de la lista"), this,
                    [this, links] { removeDownloads(links, false); });
    menu->addAction(tr("Quitar y borrar los archivos descargados"), this, [this, links] {
        if (QMessageBox::warning(this, tr("Borrar archivos"),
                                 tr("Se borrarán del disco los archivos de %n enlace(s). ¿Continuar?", nullptr, int(links.size())),
                                 QMessageBox::Yes | QMessageBox::No)
            == QMessageBox::Yes)
            removeDownloads(links, true);
    });
}

void MainWindow::buildGrabberMenu(QMenu *menu)
{
    const QList<DownloadLink *> links = m_grabberView->selectedLinks();
    const QList<FilePackage *> packages = m_grabberView->touchedPackages();
    if (links.isEmpty())
        return;
    menu->addAction(style()->standardIcon(QStyle::SP_MediaPlay), tr("Iniciar descargas"), this,
                    [this, packages] { moveToDownloads(packages, true); });
    menu->addAction(tr("Añadir a Descargas"), this, [this, packages] { moveToDownloads(packages, false); });
    menu->addAction(style()->standardIcon(QStyle::SP_BrowserReload), tr("Comprobar disponibilidad"), this,
                    [this, links] { m_crawler->recheck(links); });
    menu->addSeparator();
    menu->addAction(style()->standardIcon(QStyle::SP_DirOpenIcon), tr("Cambiar carpeta..."), this, [this, packages] {
        const QString dir = QFileDialog::getExistingDirectory(this, tr("Guardar en"), packages.first()->folder);
        if (dir.isEmpty())
            return;
        for (FilePackage *p : packages) {
            p->folder = packages.size() == 1 ? dir : QDir::cleanPath(dir + QLatin1Char('/') + p->name);
            m_grabber->packageChanged(p);
            for (DownloadLink *l : std::as_const(p->links))
                m_grabber->linkChanged(l);
        }
        Q_EMIT m_grabber->structureChanged();
    });
    menu->addAction(tr("Contraseña de extracción..."), this, [this, packages] { editPassword(packages, m_grabber); });
    if (packages.size() == 1) {
        FilePackage *p = packages.first();
        menu->addAction(tr("Renombrar paquete"), this, [this, p] {
            bool ok = false;
            const QString name = QInputDialog::getText(this, tr("Renombrar paquete"), tr("Nombre:"), QLineEdit::Normal, p->name, &ok);
            if (!ok || name.trimmed().isEmpty())
                return;
            const QString clean = LinkUtils::sanitizeFileName(name);
            // Si la carpeta terminaba en el nombre del paquete, se renombra también
            if (QFileInfo(p->folder).fileName() == p->name)
                p->folder = QDir::cleanPath(QFileInfo(p->folder).absolutePath() + QLatin1Char('/') + clean);
            p->name = clean;
            m_grabber->packageChanged(p);
            Q_EMIT m_grabber->structureChanged();
        });
    }
    if (links.size() == 1) {
        const QUrl url(links.first()->url);
        menu->addAction(tr("Abrir en el navegador integrado"), this, [this, url] {
            m_browser->openUrl(url);
            m_tabs->setCurrentWidget(m_browser);
        });
    }
    menu->addAction(tr("Copiar URL"), this, [this, links] {
        QStringList urls;
        for (const DownloadLink *l : links)
            urls << l->url;
        m_clipboard->ignoreNext(urls.join(QLatin1Char('\n')));
        QApplication::clipboard()->setText(urls.join(QLatin1Char('\n')));
    });
    menu->addSeparator();
    menu->addAction(style()->standardIcon(QStyle::SP_TrashIcon), tr("Quitar"), this, [this, links] { m_grabber->removeLinks(links); });
}

void MainWindow::onClickNLoad(const CnlPackage &package)
{
    if (m_filecrypt && m_filecrypt->consumeClickNLoad(package))
        return;
    CrawlOptions options;
    options.packageName = package.packageName;
    options.password = package.passwords.value(0);
    m_crawler->addUrls(package.urls, options);
    m_tabs->setCurrentWidget(m_grabberView->parentWidget());
    notify(tr("Click'n'Load"), tr("%n enlace(s) recibidos", nullptr, int(package.urls.size())));
    showNormal();
    raise();
    activateWindow();
}

void MainWindow::onAllFinished()
{
    m_statusMessage->setText(tr("Todas las descargas han terminado"));
    popup(Toast::Done, tr("Descargas terminadas"), tr("No quedan descargas pendientes"),
          [this] { bringToFront(m_downloadsView->parentWidget()); });
    if (!m_shutdownAction->isChecked())
        return;
    // Se espera a que termine la extracción
    if (m_extractor->isBusy()) {
        QTimer::singleShot(5000, this, &MainWindow::onAllFinished);
        return;
    }
    QMessageBox box(QMessageBox::Warning, tr("Apagar el equipo"), tr("Las descargas han terminado. El equipo se apagará en 60 s."),
                    QMessageBox::Cancel, this);
    int left = 60;
    QTimer timer;
    timer.setInterval(1000);
    connect(&timer, &QTimer::timeout, &box, [&box, &left] {
        if (--left <= 0) {
            box.done(QMessageBox::Ok);
            return;
        }
        box.setText(tr("Las descargas han terminado. El equipo se apagará en %1 s.").arg(left));
    });
    timer.start();
    if (box.exec() != QMessageBox::Ok)
        return;
    saveState();
#ifdef Q_OS_WIN
    QProcess::startDetached(QStringLiteral("shutdown"), {QStringLiteral("/s"), QStringLiteral("/t"), QStringLiteral("0")});
#else
    QProcess::startDetached(QStringLiteral("systemctl"), {QStringLiteral("poweroff")});
#endif
}

void MainWindow::notify(const QString &title, const QString &message)
{
    m_statusMessage->setText(QStringLiteral("%1: %2").arg(title, message.section(QLatin1Char('\n'), 0, 0)));
    const bool problem = title.contains(tr("ayuda")) || message.contains(tr("No se pudo")) || message.contains(tr("error"), Qt::CaseInsensitive);
    popup(problem ? Toast::Warning : Toast::Info, title, message);
}

void MainWindow::popup(int kind, const QString &title, const QString &message, std::function<void()> onClick)
{
    if (!Settings::instance()->notifications())
        return;
    if (!onClick)
        onClick = [this] { bringToFront(); };
    Toast::instance()->show(Toast::Kind(kind), title, message, std::move(onClick));
}

void MainWindow::bringToFront(QWidget *tab)
{
    if (tab)
        m_tabs->setCurrentWidget(tab);
    if (isMinimized())
        showNormal();
    else
        show();
    raise();
    activateWindow();
}

void MainWindow::updateStatus()
{
    double speed = 0;
    for (const FilePackage *p : m_downloads->packages())
        speed += p->totalSpeed();
    m_statusSpeed->setText(speed > 0 ? LinkUtils::formatSpeed(speed) : QString());

    // Progreso total de la lista de Descargas: bytes descargados / tamaño de todos los
    // enlaces activados (los terminados cuentan completos; los caídos no cuentan)
    qint64 total = 0, loaded = 0;
    int active = 0, waitingUser = 0;
    for (const FilePackage *p : m_downloads->packages()) {
        for (const DownloadLink *l : p->links) {
            if (!l->enabled || l->state == LinkState::Offline)
                continue;
            switch (l->state) {
            case LinkState::Queued:
            case LinkState::Resolving:
            case LinkState::Waiting:
            case LinkState::Downloading: ++active; break;
            case LinkState::WaitingUser: ++active; ++waitingUser; break;
            default: break;
            }
            const bool complete = l->state == LinkState::Finished || l->state == LinkState::Skipped
                                  || l->state == LinkState::Extracting || l->state == LinkState::Extracted
                                  || l->state == LinkState::ExtractFailed;
            if (l->size > 0) {
                total += l->size;
                loaded += complete ? l->size : qBound<qint64>(0, l->done, l->size);
            }
        }
    }
    const bool downloading = m_manager->isRunning() && active > 0;
    int percent = -1;
    if (!downloading) {
        m_taskbarProgress->update(TaskbarProgress::Hidden);
    } else if (total <= 0) {
        m_taskbarProgress->update(TaskbarProgress::Indeterminate);
    } else {
        // Escala fija para que Windows reciba valores pequeños aunque haya terabytes
        const quint64 value = quint64(double(loaded) / double(total) * 10000.0);
        // Amarillo si alguna descarga espera al usuario (captcha en el navegador)
        m_taskbarProgress->update(waitingUser > 0 ? TaskbarProgress::Paused : TaskbarProgress::Normal, value, 10000);
        percent = int(value / 100);
    }

    QStringList parts;
    if (percent >= 0)
        parts << QStringLiteral("%1%").arg(percent);
    if (speed > 0)
        parts << LinkUtils::formatSpeed(speed);
    const QString text = parts.join(QStringLiteral(" · "));
    setWindowTitle(text.isEmpty() ? QStringLiteral("BatDownloader") : QStringLiteral("BatDownloader — %1").arg(text));
    if (m_tray)
        m_tray->setToolTip(text.isEmpty() ? QStringLiteral("BatDownloader") : QStringLiteral("BatDownloader — %1").arg(text));
}

void MainWindow::saveState()
{
    QSettings().setValue(QStringLiteral("ui/geometry"), saveGeometry());
    m_store->save();
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    if (!m_quitting && Settings::instance()->closeToTray() && m_tray) {
        hide();
        event->ignore();
        return;
    }
    const bool running = m_manager->isRunning() && m_manager->activeCount() > 0;
    if (running
        && QMessageBox::question(this, tr("Salir"), tr("Hay descargas en curso. Se guardará lo descargado y se reanudará al volver. ¿Salir?"))
               != QMessageBox::Yes) {
        m_quitting = false;
        m_restarting = false;
        event->ignore();
        return;
    }
    const bool wasRunning = m_manager->isRunning();
    // Detener guarda el estado de los fragmentos (.bdpart) para reanudar
    m_manager->stop();
    Settings::instance()->setValue(QStringLiteral("general/wasRunning"), wasRunning);
    saveState();
    if (m_tray)
        m_tray->hide();
    event->accept();
    if (m_restarting)
        QProcess::startDetached(QCoreApplication::applicationFilePath(), {QStringLiteral("--restart")});
    QApplication::quit();
}
