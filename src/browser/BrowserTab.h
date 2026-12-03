#pragma once

#include <QWidget>

class BrowserPage;
class QLabel;
class QLineEdit;
class QTabWidget;
class QToolButton;
class QWebEngineView;

// Pestaña "Navegador": un navegador sencillo con pestañas. Aquí el usuario
// resuelve Cloudflare y los captchas de filecrypt y de los hosters gratis.
class BrowserTab : public QWidget
{
    Q_OBJECT
public:
    explicit BrowserTab(QWidget *parent = nullptr);

    void addPage(BrowserPage *page, bool focus, const QString &banner);
    void closePages(const QString &requestId);
    void openUrl(const QUrl &url);

Q_SIGNALS:
    void requestClosed(const QString &requestId);
    void linksCaptured(const QStringList &urls, const QString &title);
    void attention(); // una página nueva necesita al usuario: MainWindow muestra esta pestaña

private:
    QWebEngineView *currentView() const;
    void closeTab(int index);
    void updateBar();
    void captureLinks();

    QTabWidget *m_tabs;
    QLineEdit *m_address;
    QLabel *m_banner;
    QToolButton *m_back;
    QToolButton *m_forward;
    QToolButton *m_reload;
};
