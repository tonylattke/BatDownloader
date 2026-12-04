#pragma once

#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>

#include <functional>

class QObject;

// Contenedores DLC (los .dlc de JDownloader que generan filecrypt, ncrypt...).
//
// Formato: texto base64 = datos cifrados + 88 caracteres finales de "clave DLC".
// La clave real solo la conoce el servicio de JDownloader: se le envía la clave
// DLC y devuelve <rc>...</rc>, que descifrado con una clave fija (AES-128-CBC)
// da la clave AES de los datos (clave = IV). Lo descifrado es base64 de un XML:
//   <dlc><header>...</header><content>
//     <package name="b64" passwords="b64" comment="b64">
//       <file><url>b64</url><filename>b64</filename><size>b64</size></file>...
namespace Dlc {

struct File {
    QString url;
    QString name;
    qint64 size = -1;
};

struct Package {
    QString name;
    QStringList passwords;
    QString comment;
    QList<File> files;

    QStringList urls() const;
};

// ¿Parece un contenedor DLC? (base64 largo, sin URLs en claro)
bool looksLikeDlc(const QByteArray &data);

// Separa el contenedor en datos cifrados (ya decodificados) y clave DLC (88 caracteres)
bool split(const QByteArray &container, QByteArray *encrypted, QByteArray *dlcKey);

// Descifra los datos con la respuesta del servicio (el cuerpo entero, con <rc>)
// y devuelve el XML ("" y error si no se puede)
QByteArray decryptWithServiceReply(const QByteArray &encrypted, const QByteArray &serviceReply, QString *error);

// Lee los paquetes del XML descifrado
QList<Package> parseXml(const QByteArray &xml, QString *error);

// Todo el proceso: pide la clave al servicio de JDownloader y descifra.
// Si context se destruye antes de terminar, no se llama a done.
void decrypt(const QByteArray &container, QObject *context,
             std::function<void(const QList<Package> &packages, const QString &error)> done);

} // namespace Dlc
