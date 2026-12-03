#pragma once

#include "decrypter/LinkCrawler.h"

#include <QDialog>

class QCheckBox;
class QComboBox;
class QLineEdit;
class QPlainTextEdit;

// "Añadir enlaces": texto con enlaces (de cualquier tipo, también filecrypt o
// tweets), carpeta, nombre de paquete, contraseña de extracción y comentario.
class AddLinksDialog : public QDialog
{
    Q_OBJECT
public:
    explicit AddLinksDialog(const QString &initialText, QWidget *parent = nullptr);

    QString text() const;
    CrawlOptions options() const;
    bool startNow() const;

private:
    QPlainTextEdit *m_text;
    QComboBox *m_folder;
    QLineEdit *m_package;
    QLineEdit *m_password;
    QLineEdit *m_comment;
    QCheckBox *m_extract;
    QCheckBox *m_start;
};
