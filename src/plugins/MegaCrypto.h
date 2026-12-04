#pragma once

#include <QByteArray>
#include <QString>

#include <atomic>

// Criptografía de MEGA (sin red, para poder probarla aparte)
namespace MegaCrypto {

QByteArray fromBase64Url(const QString &text);
// Clave AES del archivo: las dos mitades de la clave de 32 bytes, combinadas con XOR
QByteArray fileAesKey(const QByteArray &key32);
// Contador inicial de AES-CTR: bytes 16..23 de la clave y 8 ceros
QByteArray fileIv(const QByteArray &key32);
// Atributos "MEGA{"n":"nombre"}" cifrados con AES-CBC (IV cero); ok = la clave es la buena
QString decryptName(const QString &attrBase64, const QByteArray &aesKey, bool *ok = nullptr);
// Descifra un archivo descargado (input) en output; "" si todo fue bien
QString decryptFile(const QString &input, const QString &output, const QByteArray &key32,
                    std::atomic<qint64> *done, const std::atomic<bool> *cancel);
// Clave de un nodo de una carpeta pública ("propietario:clave"), cifrada con la de la carpeta
QByteArray decryptNodeKey(const QString &k, const QByteArray &folderKey);

} // namespace MegaCrypto
