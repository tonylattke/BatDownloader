#include "Net.h"

#include "app/Settings.h"

#include <QCoreApplication>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QNetworkRequest>
#include <QPointer>

namespace Net {

namespace {
QString &browserUa()
{
    static QString ua = QStringLiteral(
        "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/126.0.0.0 Safari/537.36");
    return ua;
}

Response collect(QNetworkReply *reply)
{
    Response r;
    r.status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    r.finalUrl = reply->url();
    r.error = reply->error();
    r.errorString = reply->errorString();
    r.headers = reply->rawHeaderPairs();
    return r;
}

void run(QNetworkReply *reply, QObject *context, ResponseFn done, bool headersOnly)
{
    QPointer<QObject> guard(context);
    const bool hasContext = context != nullptr;
    if (headersOnly) {
        QObject::connect(reply, &QNetworkReply::metaDataChanged, reply, [reply] {
            // Basta con las cabeceras: se corta para no bajar el archivo
            const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            if (status >= 200 && status < 300)
                reply->setProperty("bdHeadersDone", true), reply->abort();
        });
    }
    QObject::connect(reply, &QNetworkReply::finished, reply, [reply, guard, hasContext, done, headersOnly] {
        reply->deleteLater();
        if (hasContext && !guard)
            return;
        Response r = collect(reply);
        if (headersOnly && reply->property("bdHeadersDone").toBool()) {
            r.error = QNetworkReply::NoError;
            r.errorString.clear();
        } else {
            r.body = reply->readAll();
        }
        done(r);
    });
}
} // namespace

QNetworkAccessManager *nam()
{
    static QNetworkAccessManager *manager = [] {
        auto *m = new QNetworkAccessManager(QCoreApplication::instance());
        m->setRedirectPolicy(QNetworkRequest::NoLessSafeRedirectPolicy);
        return m;
    }();
    return manager;
}

QString userAgent()
{
    const QString custom = Settings::instance()->userAgent().trimmed();
    return custom.isEmpty() ? browserUa() : custom;
}

void setBrowserUserAgent(const QString &ua)
{
    if (!ua.isEmpty())
        browserUa() = ua;
}

QNetworkRequest request(const QUrl &url, const QVariantMap &headers)
{
    QNetworkRequest req(url);
    req.setHeader(QNetworkRequest::UserAgentHeader, userAgent());
    req.setRawHeader("Accept-Language", "es-ES,es;q=0.9,en;q=0.8");
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setTransferTimeout(qMax(10, Settings::instance()->timeoutSeconds()) * 1000);
    for (auto it = headers.begin(); it != headers.end(); ++it)
        req.setRawHeader(it.key().toUtf8(), it.value().toString().toUtf8());
    return req;
}

void applyProxy(const QString &proxy)
{
    const QString text = proxy.trimmed();
    if (text.isEmpty()) {
        nam()->setProxy(QNetworkProxy(QNetworkProxy::DefaultProxy));
        return;
    }
    const QUrl url = QUrl::fromUserInput(text);
    const QString scheme = url.scheme().toLower();
    QNetworkProxy p(scheme.startsWith(QStringLiteral("socks")) ? QNetworkProxy::Socks5Proxy : QNetworkProxy::HttpProxy,
                    url.host(), quint16(url.port(scheme.startsWith(QStringLiteral("socks")) ? 1080 : 8080)),
                    url.userName(), url.password());
    nam()->setProxy(p);
}

QByteArray Response::header(const QByteArray &name) const
{
    for (const auto &h : headers)
        if (h.first.compare(name, Qt::CaseInsensitive) == 0)
            return h.second;
    return {};
}

void get(const QUrl &url, QObject *context, ResponseFn done, const QVariantMap &headers)
{
    run(nam()->get(request(url, headers)), context, std::move(done), false);
}

void post(const QUrl &url, const QByteArray &body, const QByteArray &contentType, QObject *context, ResponseFn done,
          const QVariantMap &headers)
{
    QNetworkRequest req = request(url, headers);
    req.setHeader(QNetworkRequest::ContentTypeHeader, contentType);
    run(nam()->post(req, body), context, std::move(done), false);
}

void probe(const QUrl &url, QObject *context, ResponseFn done, const QVariantMap &headers)
{
    QNetworkRequest req = request(url, headers);
    req.setRawHeader("Range", "bytes=0-0");
    run(nam()->get(req), context, std::move(done), true);
}

} // namespace Net
