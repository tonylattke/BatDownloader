#pragma once

#include <QUrl>

#include <QWidget>

class QCheckBox;
class QComboBox;
class QFormLayout;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QSpinBox;
class QStackedWidget;

// Pestaña "Opciones": lista de secciones a la izquierda, como JDownloader.
// Cada control guarda su valor al momento (no hay botón Aplicar).
class SettingsPage : public QWidget
{
    Q_OBJECT
public:
    explicit SettingsPage(QWidget *parent = nullptr);

Q_SIGNALS:
    void clearBrowserDataRequested();
    void restartRequested();
    void openInBrowser(const QUrl &url);

private:
    QFormLayout *addSection(const QString &title, const QIcon &icon, const QString &description);
    void addHeading(QFormLayout *form, const QString &text);

    QCheckBox *check(const QString &key, const QString &text);
    QSpinBox *spin(const QString &key, int min, int max, const QString &suffix = {});
    QComboBox *combo(const QString &key, const QStringList &items);
    QLineEdit *line(const QString &key, const QString &placeholder = {});
    QPlainTextEdit *text(const QString &key);
    QWidget *folderPicker(const QString &key);

    void buildGeneral();
    void buildConnection();
    void buildExtractor();
    void buildBrowser();
    void buildSocial();
    void buildTools();
    void buildInterface();
    void buildAccounts();

    QListWidget *m_list;
    QStackedWidget *m_stack;
};
