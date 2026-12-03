#pragma once

#include <QByteArray>
#include <QList>
#include <QNetworkReply>
#include <QPair>
#include <QString>
#include <QUrl>
#include <QVariantMap>

#include <functional>

class QNetworkAccessManager;
class QNetworkRequest;
class QObject;

// Red compartida: un QNetworkAccessManager para toda la aplicación, con las
// cookies del navegador integrado y el mismo User-Agent (Cloudflare liga su
// cookie de acceso al User-Agent).
namespace Net {

QNetworkAccessManager *nam();

QString userAgent();
void setBrowserUserAgent(const QString &ua);

// Petición con User-Agent, tiempo de espera y cabeceras extra ("Nombre" -> "valor")
QNetworkRequest request(const QUrl &url, const QVariantMap &headers = {});

void applyProxy(const QString &proxy);

struct Response {
    int status = 0;
    QByteArray body;
    QUrl finalUrl;
    QNetworkReply::NetworkError error = QNetworkReply::NoError;
    QString errorString;
    QList<QPair<QByteArray, QByteArray>> headers;

    bool ok() const { return error == QNetworkReply::NoError && status >= 200 && status < 400; }
    QByteArray header(const QByteArray &name) const;
    QString text() const { return QString::fromUtf8(body); }
};

using ResponseFn = std::function<void(const Response &)>;

// GET/POST que devuelven todo el cuerpo. Si context se destruye antes, no se llama a done.
void get(const QUrl &url, QObject *context, ResponseFn done, const QVariantMap &headers = {});
void post(const QUrl &url, const QByteArray &body, const QByteArray &contentType, QObject *context, ResponseFn done,
          const QVariantMap &headers = {});

// Lee solo las cabeceras (GET con Range: bytes=0-0, que los hosters aceptan mejor que HEAD)
void probe(const QUrl &url, QObject *context, ResponseFn done, const QVariantMap &headers = {});

} // namespace Net
