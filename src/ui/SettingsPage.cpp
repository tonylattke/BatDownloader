#include "SettingsPage.h"

#include "app/Language.h"
#include "app/Settings.h"
#include "browser/BrowserService.h"
#include "social/Accounts.h"
#include "extract/ToolManager.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStyle>
#include <QVBoxLayout>

SettingsPage::SettingsPage(QWidget *parent)
    : QWidget(parent)
{
    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    m_list = new QListWidget(this);
    m_list->setObjectName(QStringLiteral("sidebar"));
    m_list->setFixedWidth(210);
    m_list->setIconSize(QSize(20, 20));
    m_stack = new QStackedWidget(this);
    layout->addWidget(m_list);
    layout->addWidget(m_stack, 1);
    connect(m_list, &QListWidget::currentRowChanged, m_stack, &QStackedWidget::setCurrentIndex);

    buildGeneral();
    buildConnection();
    buildExtractor();
    buildBrowser();
    buildSocial();
    buildAccounts();
    buildTools();
    buildInterface();
    m_list->setCurrentRow(0);
}

QFormLayout *SettingsPage::addSection(const QString &title, const QIcon &icon, const QString &description)
{
    auto *item = new QListWidgetItem(icon, title, m_list);
    item->setSizeHint(QSize(0, 34));
    auto *scroll = new QScrollArea(m_stack);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    auto *page = new QWidget(scroll);
    auto *v = new QVBoxLayout(page);
    v->setContentsMargins(20, 14, 20, 14);
    auto *head = new QLabel(QStringLiteral("<b style='font-size:14px'>%1</b>").arg(title.toHtmlEscaped()), page);
    v->addWidget(head);
    if (!description.isEmpty()) {
        auto *desc = new QLabel(description, page);
        desc->setWordWrap(true);
        desc->setStyleSheet(QStringLiteral("color:#6c7382;"));
        v->addWidget(desc);
    }
    auto *form = new QFormLayout;
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    form->setLabelAlignment(Qt::AlignLeft);
    form->setHorizontalSpacing(24);
    v->addLayout(form);
    v->addStretch(1);
    scroll->setWidget(page);
    m_stack->addWidget(scroll);
    return form;
}

void SettingsPage::addHeading(QFormLayout *form, const QString &text)
{
    auto *label = new QLabel(QStringLiteral("<b><u>%1</u></b>").arg(text.toHtmlEscaped()));
    label->setContentsMargins(0, 12, 0, 2);
    form->addRow(label);
}

QCheckBox *SettingsPage::check(const QString &key, const QString &text)
{
    auto *c = new QCheckBox(text);
    c->setChecked(Settings::instance()->value(key).toBool());
    connect(c, &QCheckBox::toggled, this, [key](bool on) { Settings::instance()->setValue(key, on); });
    return c;
}

QSpinBox *SettingsPage::spin(const QString &key, int min, int max, const QString &suffix)
{
    auto *s = new QSpinBox;
    s->setRange(min, max);
    s->setSuffix(suffix);
    s->setValue(Settings::instance()->value(key).toInt());
    s->setMaximumWidth(160);
    connect(s, &QSpinBox::valueChanged, this, [key](int value) { Settings::instance()->setValue(key, value); });
    return s;
}

QComboBox *SettingsPage::combo(const QString &key, const QStringList &items)
{
    auto *c = new QComboBox;
    c->addItems(items);
    c->setCurrentIndex(qBound(0, Settings::instance()->value(key).toInt(), int(items.size()) - 1));
    connect(c, &QComboBox::currentIndexChanged, this, [key](int index) { Settings::instance()->setValue(key, index); });
    return c;
}

QLineEdit *SettingsPage::line(const QString &key, const QString &placeholder)
{
    auto *e = new QLineEdit;
    e->setText(Settings::instance()->value(key).toString());
    e->setPlaceholderText(placeholder);
    connect(e, &QLineEdit::textChanged, this, [key](const QString &t) { Settings::instance()->setValue(key, t); });
    return e;
}

QPlainTextEdit *SettingsPage::text(const QString &key)
{
    auto *e = new QPlainTextEdit;
    e->setPlainText(Settings::instance()->value(key).toString());
    e->setMinimumHeight(140);
    connect(e, &QPlainTextEdit::textChanged, this, [key, e] { Settings::instance()->setValue(key, e->toPlainText()); });
    return e;
}

QWidget *SettingsPage::folderPicker(const QString &key)
{
    auto *box = new QWidget;
    auto *h = new QHBoxLayout(box);
    h->setContentsMargins(0, 0, 0, 0);
    QLineEdit *edit = line(key);
    edit->setText(QDir::toNativeSeparators(edit->text()));
    auto *browse = new QPushButton(tr("Explorar"), box);
    connect(browse, &QPushButton::clicked, this, [this, edit] {
        QString start = edit->text();
        start.remove(QStringLiteral("<jd:packagename>"), Qt::CaseInsensitive);
        const QString dir = QFileDialog::getExistingDirectory(this, tr("Elegir carpeta"), start);
        if (!dir.isEmpty())
            edit->setText(QDir::toNativeSeparators(dir));
    });
    h->addWidget(edit, 1);
    h->addWidget(browse);
    return box;
}

void SettingsPage::buildGeneral()
{
    QFormLayout *f = addSection(tr("General"), style()->standardIcon(QStyle::SP_DirHomeIcon),
                                tr("Carpeta de descargas, límites de conexión y comportamiento al iniciar."));
    addHeading(f, tr("Carpeta de descargas"));
    f->addRow(tr("Carpeta por defecto (solo afecta a los enlaces nuevos)"), folderPicker(QStringLiteral("general/downloadFolder")));

    addHeading(f, tr("Gestor de descargas"));
    f->addRow(tr("Máximas descargas paralelas"), spin(QStringLiteral("general/maxParallel"), 1, 20));
    auto *perHostRow = new QWidget;
    auto *h = new QHBoxLayout(perHostRow);
    h->setContentsMargins(0, 0, 0, 0);
    QCheckBox *perHost = check(QStringLiteral("general/perHostEnabled"), QString());
    QSpinBox *perHostSpin = spin(QStringLiteral("general/maxPerHost"), 1, 20);
    perHostSpin->setEnabled(perHost->isChecked());
    connect(perHost, &QCheckBox::toggled, perHostSpin, &QSpinBox::setEnabled);
    h->addWidget(perHost);
    h->addWidget(perHostSpin);
    h->addStretch(1);
    f->addRow(tr("Máximas descargas paralelas por servidor"), perHostRow);
    f->addRow(tr("Máximo de fragmentos por descarga"), spin(QStringLiteral("general/maxChunks"), 1, 16));
    f->addRow(tr("Quitar de la lista las descargas terminadas"),
              combo(QStringLiteral("general/removeFinished"),
                    {tr("Nunca"), tr("Inmediatamente"), tr("Cuando termina el paquete")}));
    f->addRow(tr("Si el archivo ya existe"),
              combo(QStringLiteral("general/fileExists"),
                    {tr("Preguntar para cada archivo"), tr("Sobrescribir"), tr("Omitir"), tr("Renombrar automáticamente")}));

    addHeading(f, tr("Autoiniciar descargas"));
    f->addRow(tr("Al abrir la aplicación"),
              combo(QStringLiteral("general/autoStart"),
                    {tr("Nunca"), tr("Siempre"), tr("Solo si estaban descargándose al cerrar")}));
    auto *countdownRow = new QWidget;
    auto *c = new QHBoxLayout(countdownRow);
    c->setContentsMargins(0, 0, 0, 0);
    c->addWidget(check(QStringLiteral("general/countdown"), QString()));
    c->addWidget(spin(QStringLiteral("general/countdownSecs"), 1, 120, tr(" s")));
    c->addStretch(1);
    f->addRow(tr("Mostrar cuenta atrás"), countdownRow);

    addHeading(f, tr("Capturador de Enlaces"));
    f->addRow(tr("Agrupar archivos sueltos en el paquete «Varios»"), check(QStringLiteral("general/groupSingles"), QString()));
    f->addRow(tr("Vigilar el portapapeles y capturar los enlaces copiados"), check(QStringLiteral("general/clipboardMonitor"), QString()));

    addHeading(f, tr("Integridad"));
    f->addRow(tr("Comprobar SFV/CRC cuando sea posible"), check(QStringLiteral("general/checkCrc"), QString()));
    f->addRow(tr("Volver a descargar si falla la comprobación SFV/CRC"), check(QStringLiteral("general/restartOnCrcFail"), QString()));
}

void SettingsPage::buildConnection()
{
    QFormLayout *f = addSection(tr("Conexión"), style()->standardIcon(QStyle::SP_DriveNetIcon),
                                tr("Límite de velocidad, proxy y reintentos."));
    f->addRow(tr("Límite de velocidad (0 = sin límite)"), spin(QStringLiteral("connection/speedLimit"), 0, 10000000, tr(" KiB/s")));
    f->addRow(tr("Reintentos por enlace"), spin(QStringLiteral("connection/retries"), 0, 20));
    f->addRow(tr("Tiempo de espera sin datos"), spin(QStringLiteral("connection/timeout"), 10, 600, tr(" s")));
    f->addRow(tr("Proxy (http://usuario:clave@host:puerto o socks5://host:puerto)"),
              line(QStringLiteral("connection/proxy"), tr("Sin proxy (el del sistema)")));
    f->addRow(tr("User-Agent"), line(QStringLiteral("connection/userAgent"), tr("El mismo que el navegador integrado (recomendado)")));
}

void SettingsPage::buildExtractor()
{
    QFormLayout *f = addSection(tr("Extractor de Archivos"), style()->standardIcon(QStyle::SP_DriveFDIcon),
                                tr("Extrae con 7-Zip los formatos habituales (rar, zip, 7z, tar...), también multiparte y con contraseña."));
    f->addRow(tr("Activado"), check(QStringLiteral("extract/enabled"), QString()));
    f->addRow(tr("Extraer archivos al finalizar la descarga"), check(QStringLiteral("extract/autoExtract"), QString()));

    addHeading(f, tr("Carpeta de extracción"));
    f->addRow(tr("Extraer a otra carpeta"), check(QStringLiteral("extract/toOtherFolder"), QString()));
    f->addRow(tr("Extraer en (<jd:packagename> = nombre del paquete)"), folderPicker(QStringLiteral("extract/folder")));
    f->addRow(tr("Crear una subcarpeta con el nombre del archivo"), check(QStringLiteral("extract/createSubfolder"), QString()));

    addHeading(f, tr("Otros"));
    f->addRow(tr("Eliminar los archivos comprimidos tras la extracción"),
              combo(QStringLiteral("extract/deleteArchives"),
                    {tr("No eliminar los archivos"), tr("Mover a la papelera"), tr("Eliminar definitivamente")}));
    f->addRow(tr("Quitar de la lista los enlaces de los comprimidos extraídos"), check(QStringLiteral("extract/deleteLinks"), QString()));
    f->addRow(tr("Si el archivo extraído ya existe"),
              combo(QStringLiteral("extract/ifExists"), {tr("Sobrescribir"), tr("Omitir"), tr("Renombrar automáticamente")}));

    addHeading(f, tr("Exclusiones"));
    f->addRow(new QLabel(tr("No extraer los archivos que coincidan con estas expresiones regulares (una por línea):")));
    f->addRow(text(QStringLiteral("extract/exclude")));

    addHeading(f, tr("Lista de contraseñas"));
    f->addRow(new QLabel(tr("Contraseñas que se prueban en cada archivo cifrado (una por línea):")));
    f->addRow(text(QStringLiteral("extract/passwords")));
}

void SettingsPage::buildBrowser()
{
    QFormLayout *f = addSection(tr("Navegador y Click'n'Load"), style()->standardIcon(QStyle::SP_DesktopIcon),
                                tr("El navegador integrado sirve para pasar Cloudflare y los captchas de filecrypt y de los "
                                   "hosters gratis. Sus cookies se comparten con las descargas y con yt-dlp/gallery-dl, así que "
                                   "basta con iniciar sesión en Instagram o X una vez en la pestaña Navegador."));
    f->addRow(tr("Pasar las descargas capturadas en el navegador al motor propio (reanudables)"),
              check(QStringLiteral("browser/handOff"), QString()));
    f->addRow(tr("Servidor Click'n'Load en 127.0.0.1:9666"), check(QStringLiteral("browser/clickNLoad"), QString()));
    auto *clear = new QPushButton(tr("Borrar cookies del navegador integrado"));
    connect(clear, &QPushButton::clicked, this, [this] {
        if (QMessageBox::question(this, tr("Borrar cookies"),
                                  tr("Se cerrarán las sesiones iniciadas en el navegador integrado (Instagram, X, hosters...). ¿Continuar?"))
            == QMessageBox::Yes)
            Q_EMIT clearBrowserDataRequested();
    });
    f->addRow(QString(), clear);
}

void SettingsPage::buildSocial()
{
    QFormLayout *f = addSection(tr("Redes sociales"), style()->standardIcon(QStyle::SP_MediaPlay),
                                tr("Descargas de X/Twitter, Instagram, YouTube, TikTok y otros sitios de vídeo."));
    f->addRow(tr("Calidad por defecto"),
              combo(QStringLiteral("social/quality"),
                    {tr("Mejor calidad"), tr("Hasta 1080p"), tr("Hasta 720p"), tr("Hasta 480p"), tr("Solo audio (MP3)")}));
    f->addRow(tr("Subcarpeta dentro de la carpeta de descargas"), line(QStringLiteral("social/subfolder")));
    f->addRow(tr("Plantilla de nombre de yt-dlp"), line(QStringLiteral("social/template")));
    f->addRow(tr("Si no hay sesión en el navegador integrado, usar las cookies de"),
              combo(QStringLiteral("social/cookieSource"),
                    {tr("Ninguno (solo el navegador integrado)"), QStringLiteral("Firefox"), QStringLiteral("Chrome"),
                     QStringLiteral("Edge"), QStringLiteral("Brave"), QStringLiteral("Opera"), QStringLiteral("Vivaldi"),
                     QStringLiteral("Chromium")}));
    auto *cookieHint = new QLabel(tr("Para stories de Instagram y contenido privado hace falta sesión iniciada. Lo más fiable es "
                                     "iniciarla en la pestaña Navegador. Con Chrome, Edge y otros basados en Chromium, Windows "
                                     "cifra las cookies y yt-dlp puede no leerlas (ciérralos antes); Firefox funciona sin problemas."));
    cookieHint->setWordWrap(true);
    cookieHint->setStyleSheet(QStringLiteral("color:#6c7382;"));
    f->addRow(cookieHint);
}

void SettingsPage::buildAccounts()
{
    QFormLayout *f = addSection(
        tr("Cuentas"), style()->standardIcon(QStyle::SP_DialogApplyButton),
        tr("Inicia sesión en tus redes sociales para descargar stories, perfiles completos, álbumes, grupos y contenido "
           "privado o solo para seguidores. La sesión se abre en el navegador integrado (así funcionan los captchas y la "
           "verificación en dos pasos) y BatDownloader nunca ve tu contraseña: solo usa las cookies de la sesión."));
    for (const Accounts::Platform &platform : Accounts::platforms()) {
        const QString id = platform.id;
        auto *row = new QWidget;
        auto *h = new QHBoxLayout(row);
        h->setContentsMargins(0, 0, 0, 0);
        auto *state = new QLabel(row);
        auto *login = new QPushButton(tr("Iniciar sesión"), row);
        auto *logout = new QPushButton(tr("Cerrar sesión"), row);
        h->addWidget(state, 1);
        h->addWidget(login);
        h->addWidget(logout);
        auto refresh = [id, state, login, logout] {
            const Accounts::Platform *p = Accounts::byId(id);
            const bool on = p && Accounts::isLoggedIn(*p);
            state->setText(on ? QStringLiteral("<span style='color:#a8d07a'>● %1</span>").arg(tr("Sesión iniciada"))
                              : QStringLiteral("<span style='color:#6c7382'>○ %1</span>").arg(tr("Sin sesión")));
            login->setText(on ? tr("Abrir") : tr("Iniciar sesión"));
            logout->setEnabled(on);
        };
        refresh();
        connect(BrowserService::instance(), &BrowserService::cookiesChanged, state, refresh);
        connect(login, &QPushButton::clicked, this, [this, id] {
            if (const Accounts::Platform *p = Accounts::byId(id))
                Q_EMIT openInBrowser(Accounts::isLoggedIn(*p) ? QUrl(QStringLiteral("https://") + p->domains.first()) : p->loginUrl);
        });
        connect(logout, &QPushButton::clicked, this, [this, id] {
            const Accounts::Platform *p = Accounts::byId(id);
            if (!p)
                return;
            if (QMessageBox::question(this, tr("Cerrar sesión"),
                                      tr("¿Cerrar la sesión de %1 en BatDownloader? Tu cuenta no se ve afectada.").arg(p->name))
                == QMessageBox::Yes)
                Accounts::logout(*p);
        });
        f->addRow(platform.name, row);
    }
    auto *hint = new QLabel(tr("Si prefieres no iniciar sesión aquí, en Opciones › Redes sociales puedes usar las cookies de "
                               "tu navegador habitual (Firefox recomendado)."));
    hint->setWordWrap(true);
    hint->setStyleSheet(QStringLiteral("color:#6c7382;"));
    f->addRow(hint);
}

void SettingsPage::buildTools()
{
    QFormLayout *f = addSection(tr("Herramientas externas"), style()->standardIcon(QStyle::SP_ComputerIcon),
                                tr("Programas que usa BatDownloader. Deja la ruta vacía para buscarlos automáticamente "
                                   "(carpeta tools junto al ejecutable, datos de la aplicación y PATH)."));
    for (ToolManager::Tool tool : {ToolManager::YtDlp, ToolManager::GalleryDl, ToolManager::Ffmpeg, ToolManager::SevenZip}) {
        addHeading(f, ToolManager::displayName(tool));
        const QString key = QStringLiteral("tools/") + ToolManager::key(tool);
        auto *row = new QWidget;
        auto *h = new QHBoxLayout(row);
        h->setContentsMargins(0, 0, 0, 0);
        QLineEdit *edit = line(key, tr("Automático"));
        auto *browse = new QPushButton(tr("Explorar"), row);
        h->addWidget(edit, 1);
        h->addWidget(browse);
        auto *version = new QLabel(row);
        version->setStyleSheet(QStringLiteral("color:#6c7382;"));
        version->setTextInteractionFlags(Qt::TextSelectableByMouse);
        auto refresh = [version, tool, this] {
            version->setText(tr("Comprobando..."));
            ToolManager::instance()->version(tool, version, [version](const QString &v) { version->setText(v); });
        };
        connect(browse, &QPushButton::clicked, this, [this, edit] {
            const QString file = QFileDialog::getOpenFileName(this, tr("Elegir programa"), edit->text());
            if (!file.isEmpty())
                edit->setText(QDir::toNativeSeparators(file));
        });
        connect(edit, &QLineEdit::editingFinished, this, refresh);
        connect(ToolManager::instance(), &ToolManager::toolsChanged, version, refresh);
        f->addRow(tr("Ruta"), row);
        auto *statusRow = new QWidget;
        auto *s = new QHBoxLayout(statusRow);
        s->setContentsMargins(0, 0, 0, 0);
        s->addWidget(version, 1);
        if (ToolManager::canDownload(tool)) {
            auto *update = new QPushButton(tr("Descargar / actualizar"), statusRow);
            connect(update, &QPushButton::clicked, this, [this, tool, update] {
                update->setEnabled(false);
                update->setText(tr("Descargando..."));
                ToolManager::instance()->download(tool, [this, update](bool ok, const QString &message) {
                    update->setEnabled(true);
                    update->setText(tr("Descargar / actualizar"));
                    if (ok)
                        QMessageBox::information(this, tr("Herramientas externas"), message);
                    else
                        QMessageBox::warning(this, tr("Herramientas externas"), message);
                });
            });
            s->addWidget(update);
        }
        f->addRow(tr("Versión"), statusRow);
        refresh();
    }
}

void SettingsPage::buildInterface()
{
    QFormLayout *f = addSection(tr("Interfaz"), style()->standardIcon(QStyle::SP_TitleBarNormalButton), {});
    auto *language = new QComboBox;
    const QString current = Language::current();
    for (const Language::Info &info : Language::available()) {
        language->addItem(info.name, info.code);
        if (info.code == current)
            language->setCurrentIndex(language->count() - 1);
    }
    connect(language, &QComboBox::currentIndexChanged, this, [this, language](int) {
        const QString code = language->currentData().toString();
        if (code == Settings::instance()->value(QStringLiteral("ui/language")).toString())
            return;
        Settings::instance()->setValue(QStringLiteral("ui/language"), code);
        // En los dos idiomas: quien lo cambia puede no entender el actual
        const auto answer = QMessageBox::question(
            this, tr("Idioma") + QStringLiteral(" / Language"),
            tr("El nuevo idioma se aplicará al reiniciar BatDownloader. ¿Reiniciar ahora?")
                + QStringLiteral("\n\nThe new language will be applied when BatDownloader restarts. Restart now?"));
        if (answer == QMessageBox::Yes)
            Q_EMIT restartRequested();
    });
    f->addRow(tr("Idioma") + QStringLiteral(" / Language"), language);
    f->addRow(tr("Al cerrar la ventana, seguir en el área de notificación"), check(QStringLiteral("ui/closeToTray"), QString()));
    f->addRow(tr("Mostrar avisos emergentes (enlace copiado, descarga completada, captcha pendiente...)"), check(QStringLiteral("ui/notifications"), QString()));
}
