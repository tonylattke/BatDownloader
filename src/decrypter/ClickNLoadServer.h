#pragma once

#include <QByteArray>
#include <QHash>
#include <QObject>
#include <QStringList>

#include <functional>

class QTcpServer;
class QTcpSocket;

struct CnlPackage {
    QStringList urls;
    QString packageName;
    QStringList passwords;
    QString source;   // página que envió los enlaces
};

// Servidor Click'n'Load 2 (127.0.0.1:9666), compatible con el de JDownloader.
// filecrypt y otras webs envían aquí los enlaces cifrados al pulsar el botón
// "Click'n'Load", tanto desde el navegador integrado como desde el del sistema.
class ClickNLoadServer : public QObject
{
    Q_OBJECT
public:
    explicit ClickNLoadServer(QObject *parent = nullptr);

    bool start(quint16 port = 9666);
    void stop();
    bool isListening() const;

    // Descifra el campo "crypted" con la clave en hexadecimal (AES-128-CBC, IV = clave)
    static QStringList decryptLinks(const QByteArray &keyHex, const QString &cryptedBase64);
    // Clave hexadecimal de la función jk si se puede leer sin ejecutarla ("" si no)
    static QString quickKeyFromJk(const QString &jk);
    // Igual, pero ejecutando jk en una página oculta si hace falta
    static void keyFromJk(const QString &jk, QObject *context, std::function<void(const QString &keyHex)> done);

Q_SIGNALS:
    void received(const CnlPackage &package);
    // /flash/addcrypted: un contenedor DLC (se descifra fuera, ver Dlc::decrypt)
    void dlcReceived(const QByteArray &dlc, const CnlPackage &package);
    void error(const QString &message);

private:
    void onReadyRead(QTcpSocket *socket);
    void handle(QTcpSocket *socket, const QByteArray &method, const QString &path, const QByteArray &body);
    void reply(QTcpSocket *socket, int status, const QByteArray &body, const QByteArray &contentType = "text/html");

    QTcpServer *m_server;
    QHash<QTcpSocket *, QByteArray> m_buffers;
};
