#include "ClickNLoadServer.h"

#include "browser/BrowserService.h"
#include "core/LinkUtils.h"
#include "third_party/Aes128.h"

#include <QHostAddress>
#include <QPointer>
#include <QRegularExpression>
#include <QTcpServer>
#include <QTcpSocket>
#include <QUrlQuery>

namespace {
QHash<QString, QString> parseForm(const QByteArray &body)
{
    QByteArray b = body;
    b.replace('+', "%20");
    QUrlQuery q(QString::fromLatin1(b));
    QHash<QString, QString> out;
    for (const auto &item : q.queryItems(QUrl::FullyDecoded))
        out.insert(item.first, item.second);
    return out;
}
} // namespace

ClickNLoadServer::ClickNLoadServer(QObject *parent)
    : QObject(parent)
    , m_server(new QTcpServer(this))
{
    connect(m_server, &QTcpServer::newConnection, this, [this] {
        while (QTcpSocket *socket = m_server->nextPendingConnection()) {
            connect(socket, &QTcpSocket::readyRead, this, [this, socket] { onReadyRead(socket); });
            connect(socket, &QTcpSocket::disconnected, this, [this, socket] {
                m_buffers.remove(socket);
                socket->deleteLater();
            });
        }
    });
}

bool ClickNLoadServer::start(quint16 port)
{
    if (m_server->isListening())
        return true;
    // Solo en local: ninguna otra máquina de la red puede mandar enlaces
    return m_server->listen(QHostAddress::LocalHost, port);
}

void ClickNLoadServer::stop()
{
    m_server->close();
}

bool ClickNLoadServer::isListening() const
{
    return m_server->isListening();
}

QStringList ClickNLoadServer::decryptLinks(const QByteArray &keyHex, const QString &cryptedBase64)
{
    const QByteArray key = QByteArray::fromHex(keyHex);
    QString b64 = cryptedBase64.trimmed();
    b64.replace(QLatin1Char(' '), QLatin1Char('+'));
    const QByteArray data = QByteArray::fromBase64(b64.toLatin1());
    if (key.size() != 16 || data.isEmpty() || data.size() % 16 != 0)
        return {};
    QByteArray plain = Aes128::decryptCbc(key, key, data);
    plain.replace('\0', "");
    QStringList urls;
    for (const QByteArray &line : plain.split('\n')) {
        const QString url = QString::fromUtf8(line).trimmed();
        if (url.startsWith(QStringLiteral("http"), Qt::CaseInsensitive) || url.startsWith(QStringLiteral("ftp"), Qt::CaseInsensitive))
            urls << url;
    }
    return urls;
}

QString ClickNLoadServer::quickKeyFromJk(const QString &jk)
{
    static const QRegularExpression re(QStringLiteral(R"(return\s*['"]([0-9a-fA-F]{32})['"])"));
    const auto m = re.match(jk);
    if (m.hasMatch())
        return m.captured(1);
    static const QRegularExpression bare(QStringLiteral(R"(^\s*([0-9a-fA-F]{32})\s*$)"));
    const auto b = bare.match(jk);
    return b.hasMatch() ? b.captured(1) : QString();
}

void ClickNLoadServer::keyFromJk(const QString &jk, QObject *context, std::function<void(const QString &)> done)
{
    const QString quick = quickKeyFromJk(jk);
    if (!quick.isEmpty()) {
        done(quick);
        return;
    }
    // La función puede estar ofuscada: se ejecuta en una página vacía
    const QString script = QStringLiteral("(function(){ try { %1\n; return String(f()); } catch (e) { return ''; } })()").arg(jk);
    BrowserService::instance()->evaluate(script, context, [done](const QVariant &v) { done(v.toString().trimmed()); });
}

void ClickNLoadServer::onReadyRead(QTcpSocket *socket)
{
    QByteArray &buffer = m_buffers[socket];
    buffer += socket->readAll();
    if (buffer.size() > 8 * 1024 * 1024) {
        socket->abort();
        return;
    }
    const int headerEnd = buffer.indexOf("\r\n\r\n");
    if (headerEnd < 0)
        return;
    const QByteArray head = buffer.left(headerEnd);
    const QList<QByteArray> lines = head.split('\n');
    const QList<QByteArray> requestLine = lines.value(0).trimmed().split(' ');
    if (requestLine.size() < 2) {
        socket->abort();
        return;
    }
    qint64 length = 0;
    for (const QByteArray &line : lines) {
        const int colon = line.indexOf(':');
        if (colon > 0 && line.left(colon).trimmed().toLower() == "content-length")
            length = line.mid(colon + 1).trimmed().toLongLong();
    }
    if (buffer.size() < headerEnd + 4 + length)
        return; // falta parte del cuerpo
    const QByteArray body = buffer.mid(headerEnd + 4, length);
    const QByteArray method = requestLine.at(0).toUpper();
    const QString path = QString::fromLatin1(requestLine.at(1)).section(QLatin1Char('?'), 0, 0);
    m_buffers.remove(socket);
    handle(socket, method, path, body);
}

void ClickNLoadServer::reply(QTcpSocket *socket, int status, const QByteArray &body, const QByteArray &contentType)
{
    const QByteArray statusText = status == 200 ? "OK" : status == 404 ? "Not Found" : "Error";
    QByteArray out = "HTTP/1.1 " + QByteArray::number(status) + ' ' + statusText + "\r\n";
    out += "Content-Type: " + contentType + "\r\n";
    out += "Access-Control-Allow-Origin: *\r\n";
    out += "Content-Length: " + QByteArray::number(body.size()) + "\r\n";
    out += "Connection: close\r\n\r\n";
    out += body;
    socket->write(out);
    socket->disconnectFromHost();
}

void ClickNLoadServer::handle(QTcpSocket *socket, const QByteArray &method, const QString &path, const QByteArray &body)
{
    const QString p = path.toLower();
    if (method == "OPTIONS") {
        reply(socket, 200, {});
        return;
    }
    if (p == QStringLiteral("/jdcheck.js")) {
        reply(socket, 200, "jdownloader=true;\nvar version='18507';\n", "text/javascript");
        return;
    }
    if (p == QStringLiteral("/crossdomain.xml")) {
        reply(socket, 200,
              "<?xml version=\"1.0\"?>\n<!DOCTYPE cross-domain-policy SYSTEM \"http://www.macromedia.com/xml/dtds/cross-domain-policy.dtd\">\n"
              "<cross-domain-policy><allow-access-from domain=\"*\" /></cross-domain-policy>\n",
              "text/xml");
        return;
    }
    if (p == QStringLiteral("/") || p == QStringLiteral("/flash") || p == QStringLiteral("/flash/")) {
        reply(socket, 200, "JDownloader\r\n");
        return;
    }
    if (method != "POST" && method != "GET") {
        reply(socket, 404, "unsupported\r\n");
        return;
    }
    const QHash<QString, QString> form = parseForm(body);
    CnlPackage package;
    package.packageName = form.value(QStringLiteral("package"));
    package.source = form.value(QStringLiteral("source"));
    package.passwords = LinkUtils::nonEmptyLines(form.value(QStringLiteral("passwords")));

    if (p == QStringLiteral("/flash/add")) {
        package.urls = LinkUtils::extractUrls(form.value(QStringLiteral("urls")));
        reply(socket, 200, "success\r\n");
        if (!package.urls.isEmpty())
            Q_EMIT received(package);
        return;
    }
    if (p == QStringLiteral("/flash/addcrypted2")) {
        const QString jk = form.value(QStringLiteral("jk"));
        const QString crypted = form.value(QStringLiteral("crypted"));
        reply(socket, 200, "success\r\n");
        QPointer<ClickNLoadServer> self(this);
        keyFromJk(jk, this, [self, crypted, package](const QString &key) mutable {
            if (!self)
                return;
            package.urls = decryptLinks(key.toLatin1(), crypted);
            if (package.urls.isEmpty()) {
                Q_EMIT self->error(tr("Click'n'Load: no se pudieron descifrar los enlaces"));
                return;
            }
            Q_EMIT self->received(package);
        });
        return;
    }
    if (p == QStringLiteral("/flash/addcrypted")) {
        const QString crypted = form.value(QStringLiteral("crypted"));
        if (crypted.trimmed().isEmpty()) {
            reply(socket, 200, "failed\r\n");
            return;
        }
        reply(socket, 200, "success\r\n");
        Q_EMIT dlcReceived(crypted.toLatin1(), package);
        return;
    }
    reply(socket, 404, "not found\r\n");
}
