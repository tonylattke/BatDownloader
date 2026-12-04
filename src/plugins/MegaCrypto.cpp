#include "MegaCrypto.h"

#include "third_party/Aes128.h"

#include <QCoreApplication>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>

namespace MegaCrypto {

QByteArray fromBase64Url(const QString &text)
{
    QString t = text.trimmed();
    t.replace(QLatin1Char('-'), QLatin1Char('+')).replace(QLatin1Char('_'), QLatin1Char('/'));
    t.remove(QLatin1Char(','));
    while (t.size() % 4)
        t += QLatin1Char('=');
    return QByteArray::fromBase64(t.toLatin1());
}

QByteArray fileAesKey(const QByteArray &key32)
{
    if (key32.size() != 32)
        return key32.size() == 16 ? key32 : QByteArray();
    QByteArray k(16, Qt::Uninitialized);
    for (int i = 0; i < 16; ++i)
        k[i] = char(key32[i] ^ key32[i + 16]);
    return k;
}

QByteArray fileIv(const QByteArray &key32)
{
    if (key32.size() != 32)
        return {};
    return key32.mid(16, 8) + QByteArray(8, '\0');
}

QString decryptName(const QString &attrBase64, const QByteArray &aesKey, bool *ok)
{
    if (ok)
        *ok = false;
    QByteArray data = fromBase64Url(attrBase64);
    if (aesKey.size() != 16 || data.isEmpty())
        return {};
    if (data.size() % 16)
        data.append(QByteArray(16 - data.size() % 16, '\0'));
    QByteArray plain = Aes128::decryptCbc(aesKey, QByteArray(16, '\0'), data);
    if (!plain.startsWith("MEGA{"))
        return {};
    plain = plain.mid(4);
    while (!plain.isEmpty() && plain.back() == '\0')
        plain.chop(1);
    const QJsonObject o = QJsonDocument::fromJson(plain).object();
    if (ok)
        *ok = true;
    return o.value(QStringLiteral("n")).toString();
}

QString decryptFile(const QString &input, const QString &output, const QByteArray &key32,
                                std::atomic<qint64> *done, const std::atomic<bool> *cancel)
{
    const Aes128::Ctr ctr(fileAesKey(key32), fileIv(key32));
    if (!ctr.isValid())
        return QCoreApplication::translate("MegaPlugin", "Clave de MEGA no válida");
    QFile in(input);
    QFile out(output);
    if (!in.open(QIODevice::ReadOnly))
        return QCoreApplication::translate("MegaPlugin", "No se pudo abrir %1").arg(input);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return QCoreApplication::translate("MegaPlugin", "No se puede escribir en %1").arg(output);
    QByteArray buffer(4 * 1024 * 1024, Qt::Uninitialized);
    qint64 offset = 0;
    for (;;) {
        if (cancel && cancel->load())
            return QCoreApplication::translate("MegaPlugin", "Cancelado");
        const qint64 n = in.read(buffer.data(), buffer.size());
        if (n < 0)
            return QCoreApplication::translate("MegaPlugin", "Error al leer %1").arg(input);
        if (n == 0)
            break;
        ctr.apply(buffer.data(), n, offset);
        if (out.write(buffer.constData(), n) != n)
            return QCoreApplication::translate("MegaPlugin", "Error al escribir en disco: %1").arg(out.errorString());
        offset += n;
        if (done)
            done->store(offset);
    }
    if (!out.flush())
        return QCoreApplication::translate("MegaPlugin", "Error al escribir en disco: %1").arg(out.errorString());
    return {};
}

// Clave de un nodo de una carpeta pública: "propietario:claveCifrada[/...]", cifrada
// bloque a bloque (AES-ECB) con la clave de la carpeta
QByteArray decryptNodeKey(const QString &k, const QByteArray &folderKey)
{
    for (const QString &part : k.split(QLatin1Char('/'), Qt::SkipEmptyParts)) {
        const QString enc = part.section(QLatin1Char(':'), 1);
        const QByteArray data = fromBase64Url(enc);
        if (data.isEmpty() || data.size() % 16 != 0 || (data.size() != 16 && data.size() != 32))
            continue;
        QByteArray out;
        for (int i = 0; i < data.size(); i += 16)
            out += Aes128::decryptBlock(folderKey, data.mid(i, 16));
        return out;
    }
    return {};
}

} // namespace MegaCrypto
