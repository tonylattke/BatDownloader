#pragma once

#include <QHash>
#include <QNetworkCookie>
#include <QNetworkCookieJar>
#include <QObject>
#include <QPointer>
#include <QUrl>
#include <QVariant>
#include <QWebEnginePage>

#include <functional>

class QWebEngineDownloadRequest;
class QWebEngineProfile;
class BrowserTab;
class QTimer;

// Tarro de cookies que refleja el del navegador integrado: así el motor HTTP y
// las herramientas externas usan la misma sesión (Cloudflare, inicio de sesión en Instagram...)
class CookieJar : public QNetworkCookieJar
{
    Q_OBJECT
public:
    using QNetworkCookieJar::QNetworkCookieJar;
    QList<QNetworkCookie> cookies() const { return allCookies(); }
    void clear() { setAllCookies({}); }
    // cookies.txt (formato Netscape) solo con las cookies de esos dominios
    bool exportNetscape(const QString &path, const QStringList &domains) const;
};

// Página del navegador integrado. requestId une la página (y sus ventanas
// emergentes) con la petición que la abrió (un enlace que espera su descarga,
// un contenedor de filecrypt...).
class BrowserPage : public QWebEnginePage
{
    Q_OBJECT
public:
    BrowserPage(QWebEngineProfile *profile, const QString &requestId, QObject *parent = nullptr);
    QString requestId() const { return m_requestId; }

protected:
    QWebEnginePage *createWindow(WebWindowType type) override;

private:
    QString m_requestId;
};

class BrowserService : public QObject
{
    Q_OBJECT
public:
    static BrowserService *instance();
    void init();       // crea el perfil (después de QApplication)
    void shutdown();   // borra las páginas ocultas antes que el perfil

    QWebEngineProfile *profile() const { return m_profile; }
    CookieJar *cookieJar() const { return m_jar; }
    void setTab(BrowserTab *tab);

    // Abre una pestaña visible del navegador integrado
    BrowserPage *openTab(const QUrl &url, const QString &requestId = {}, bool focus = true, const QString &banner = {});
    void closeRequest(const QString &requestId);
    void clearCookies();
    // Borra las cookies de esos dominios (y subdominios): cierra la sesión en esos sitios
    void deleteCookies(const QStringList &domains);

    // Abre url y espera a que el usuario llegue a la descarga (captcha, espera,
    // botón "Free download"...). La primera descarga que salga de esa pestaña
    // (o de sus ventanas emergentes) se entrega a onDownload, que decide si la
    // acepta en el navegador o la cancela para pasarla al motor propio.
    void captureDownload(const QString &requestId, const QUrl &url, const QString &banner,
                         std::function<void(QWebEngineDownloadRequest *)> onDownload);
    void cancelCapture(const QString &requestId);

    // Evalúa JavaScript en una página vacía oculta (p. ej. la función jk de Click'n'Load)
    void evaluate(const QString &script, QObject *context, std::function<void(const QVariant &)> done);

    QWebEnginePage *createPopup(BrowserPage *opener);

Q_SIGNALS:
    void attentionNeeded(const QString &message);
    // Las cookies han cambiado (inicio o cierre de sesión); agrupado, como mucho dos veces por segundo
    void cookiesChanged();
    // El usuario cerró la pestaña de una petición
    void requestClosed(const QString &requestId);
    // Descarga iniciada a mano en el navegador integrado (sin petición asociada)
    void manualDownload(const QUrl &url, const QString &fileName, const QString &referer);

private:
    BrowserService();
    void onDownloadRequested(QWebEngineDownloadRequest *download);
    void flushEvaluations();

    QWebEngineProfile *m_profile = nullptr;
    CookieJar *m_jar = nullptr;
    QTimer *m_cookiesTimer = nullptr;
    QPointer<BrowserTab> m_tab;
    QHash<QString, std::function<void(QWebEngineDownloadRequest *)>> m_captures;

    struct Evaluation {
        QString script;
        QPointer<QObject> context;
        bool hasContext = false;
        std::function<void(const QVariant &)> done;
    };
    QPointer<QWebEnginePage> m_evalPage;
    bool m_evalReady = false;
    QList<Evaluation> m_evalQueue;
};
