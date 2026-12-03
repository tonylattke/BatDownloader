#include "AddLinksDialog.h"

#include "app/Settings.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSettings>
#include <QVBoxLayout>

AddLinksDialog::AddLinksDialog(const QString &initialText, QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(tr("Añadir enlaces"));
    resize(720, 520);
    auto *layout = new QVBoxLayout(this);

    auto *hint = new QLabel(tr("Pega enlaces de cualquier tipo: archivos directos, hosters, contenedores de filecrypt, "
                               "carpetas de gofile, tweets, posts de Instagram, vídeos de YouTube..."),
                            this);
    hint->setWordWrap(true);
    layout->addWidget(hint);

    m_text = new QPlainTextEdit(this);
    m_text->setPlainText(initialText);
    m_text->setPlaceholderText(QStringLiteral("https://filecrypt.cc/Container/...\nhttps://x.com/usuario/status/...\nhttps://www.instagram.com/p/..."));
    layout->addWidget(m_text, 1);

    auto *form = new QFormLayout;
    m_folder = new QComboBox(this);
    m_folder->setEditable(true);
    QStringList history = QSettings().value(QStringLiteral("ui/folderHistory")).toStringList();
    const QString def = QDir::toNativeSeparators(Settings::instance()->downloadFolder());
    history.removeAll(def);
    history.prepend(def);
    m_folder->addItems(history.mid(0, 10));
    auto *browse = new QPushButton(tr("Explorar"), this);
    connect(browse, &QPushButton::clicked, this, [this] {
        const QString dir = QFileDialog::getExistingDirectory(this, tr("Carpeta de descarga"), m_folder->currentText());
        if (!dir.isEmpty())
            m_folder->setCurrentText(QDir::toNativeSeparators(dir));
    });
    auto *folderRow = new QHBoxLayout;
    folderRow->addWidget(m_folder, 1);
    folderRow->addWidget(browse);
    form->addRow(tr("Guardar en"), folderRow);

    m_package = new QLineEdit(this);
    m_package->setPlaceholderText(tr("Automático"));
    form->addRow(tr("Nombre del paquete"), m_package);
    m_password = new QLineEdit(this);
    m_password->setPlaceholderText(tr("Opcional: se prueba también la lista de contraseñas"));
    form->addRow(tr("Contraseña de extracción"), m_password);
    m_comment = new QLineEdit(this);
    form->addRow(tr("Comentario"), m_comment);
    m_extract = new QCheckBox(tr("Extraer los archivos al terminar"), this);
    m_extract->setChecked(Settings::instance()->autoExtract());
    form->addRow(QString(), m_extract);
    m_start = new QCheckBox(tr("Empezar a descargar sin pasar por el Capturador de Enlaces"), this);
    m_start->setChecked(QSettings().value(QStringLiteral("ui/addLinksStartNow"), false).toBool());
    form->addRow(QString(), m_start);
    layout->addLayout(form);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    buttons->button(QDialogButtonBox::Ok)->setText(tr("Continuar"));
    buttons->button(QDialogButtonBox::Ok)->setObjectName(QStringLiteral("primary"));
    connect(buttons, &QDialogButtonBox::accepted, this, [this] {
        QStringList history;
        history << m_folder->currentText();
        for (int i = 0; i < m_folder->count(); ++i)
            if (!history.contains(m_folder->itemText(i)))
                history << m_folder->itemText(i);
        QSettings().setValue(QStringLiteral("ui/folderHistory"), history.mid(0, 10));
        QSettings().setValue(QStringLiteral("ui/addLinksStartNow"), m_start->isChecked());
        accept();
    });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);
    m_text->setFocus();
}

QString AddLinksDialog::text() const
{
    return m_text->toPlainText();
}

CrawlOptions AddLinksDialog::options() const
{
    CrawlOptions o;
    o.folder = QDir::fromNativeSeparators(m_folder->currentText().trimmed());
    o.packageName = m_package->text().trimmed();
    o.password = m_password->text();
    o.comment = m_comment->text().trimmed();
    o.extract = m_extract->isChecked();
    o.autoStart = m_start->isChecked();
    return o;
}

bool AddLinksDialog::startNow() const
{
    return m_start->isChecked();
}
