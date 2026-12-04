#include "DlcContainer.h"

#include <QCoreApplication>

#include "third_party/Aes128.h"

#include <QRegularExpression>
#include <QXmlStreamReader>

namespace Dlc {
namespace {
// Clave e IV fijos con los que el servicio cifra la clave de cada contenedor
// (los mismos que usan pyLoad y otros clientes de JDownloader)
const QByteArray kServiceKey = QByteArrayLiteral("cb99b5cbc24db398");
const QByteArray kServiceIv = QByteArrayLiteral("9bc24cb995cb8db3");
constexpr int kDlcKeyLength = 88;

QByteArray cleanBase64(QByteArray b64)
{
    b64 = b64.trimmed();
    b64.replace(' ', '+'); // por si llegó por un formulario
    QByteArray out;
    out.reserve(b64.size());
    for (char c : std::as_const(b64))
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '+' || c == '/' || c == '=')
            out += c;
    return out;
}

// Los valores del XML van en base64, pero algunos generadores los dejan en claro
QString decodeValue(const QString &value)
{
    const QString v = value.trimmed();
    if (v.isEmpty())
        return {};
    const auto result = QByteArray::fromBase64Encoding(v.toLatin1(), QByteArray::AbortOnBase64DecodingErrors);
    if (!result)
        return v;
    const QString text = QString::fromUtf8(*result);
    for (const QChar c : text)
        if (c.unicode() < 0x20 && c != QLatin1Char('\n') && c != QLatin1Char('\r') && c != QLatin1Char('\t'))
            return v; // binario: no era base64 de texto
    return text.trimmed();
}

QString decodeUrl(const QString &value)
{
    const QString decoded = decodeValue(value);
    if (decoded.contains(QStringLiteral("://")))
        return decoded;
    return value.trimmed().contains(QStringLiteral("://")) ? value.trimmed() : QString();
}

// "{"clave1","clave2"}", una por línea o separadas por comas
QStringList parsePasswords(const QString &text)
{
    QStringList out;
    if (text.isEmpty())
        return out;
    static const QRegularExpression quoted(QStringLiteral("\"([^\"]*)\""));
    auto it = quoted.globalMatch(text);
    while (it.hasNext()) {
        const QString pw = it.next().captured(1).trimmed();
        if (!pw.isEmpty() && !out.contains(pw))
            out << pw;
    }
    if (!out.isEmpty())
        return out;
    QString plain = text;
    plain.remove(QLatin1Char('{')).remove(QLatin1Char('}'));
    for (const QString &part : plain.split(QRegularExpression(QStringLiteral("[,\\n\\r]")), Qt::SkipEmptyParts)) {
        const QString pw = part.trimmed();
        if (!pw.isEmpty() && !out.contains(pw))
            out << pw;
    }
    return out;
}
} // namespace

QStringList Package::urls() const
{
    QStringList out;
    for (const File &f : files)
        if (!f.url.isEmpty() && !out.contains(f.url))
            out << f.url;
    return out;
}

bool looksLikeDlc(const QByteArray &data)
{
    const QByteArray b64 = cleanBase64(data);
    if (b64.size() < kDlcKeyLength + 32 || data.contains("://"))
        return false;
    // Casi todo el contenido debe ser base64
    return b64.size() * 10 >= data.trimmed().size() * 9;
}

bool split(const QByteArray &container, QByteArray *encrypted, QByteArray *dlcKey)
{
    QByteArray b64 = cleanBase64(container);
    if (b64.size() <= kDlcKeyLength)
        return false;
    const QByteArray key = b64.right(kDlcKeyLength);
    b64.chop(kDlcKeyLength);
    while (b64.size() % 4)
        b64 += '=';
    const QByteArray data = QByteArray::fromBase64(b64);
    if (data.isEmpty() || data.size() % 16 != 0)
        return false;
    if (encrypted)
        *encrypted = data;
    if (dlcKey)
        *dlcKey = key;
    return true;
}

QByteArray decryptWithServiceReply(const QByteArray &encrypted, const QByteArray &serviceReply, QString *error)
{
    static const QRegularExpression rcRe(QStringLiteral("<rc>\\s*([^<]*?)\\s*</rc>"));
    const QRegularExpressionMatch m = rcRe.match(QString::fromLatin1(serviceReply));
    const QByteArray rc = m.hasMatch() ? QByteArray::fromBase64(cleanBase64(m.captured(1).toLatin1())) : QByteArray();
    if (rc.size() < 16) {
        if (error)
            *error = QCoreApplication::translate("Dlc", "El servicio de JDownloader no devolvió la clave del contenedor "
                                    "(puede haber alcanzado su límite de peticiones; inténtalo más tarde)");
        return {};
    }
    const QByteArray key = Aes128::decryptCbc(kServiceKey, kServiceIv, rc.left(16));
    QByteArray plain = Aes128::decryptCbc(key, key, encrypted);
    // Relleno del cifrado: ceros o PKCS#7, en cualquier caso bytes de control al final
    while (!plain.isEmpty() && quint8(plain.back()) < 0x20)
        plain.chop(1);
    const auto xml = QByteArray::fromBase64Encoding(cleanBase64(plain), QByteArray::AbortOnBase64DecodingErrors);
    if (!xml || !xml.decoded.contains("<dlc")) {
        if (error)
            *error = QCoreApplication::translate("Dlc", "No se pudo descifrar el contenedor DLC (clave incorrecta o archivo dañado)");
        return {};
    }
    return xml.decoded;
}

QList<Package> parseXml(const QByteArray &xml, QString *error)
{
    QList<Package> packages;
    QXmlStreamReader r(xml);
    Package *current = nullptr;
    File file;
    bool inFile = false;
    while (!r.atEnd()) {
        r.readNext();
        if (r.isStartElement()) {
            const auto name = r.name();
            if (name == QLatin1String("package")) {
                Package p;
                const auto attrs = r.attributes();
                p.name = decodeValue(attrs.value(QLatin1String("name")).toString());
                p.passwords = parsePasswords(decodeValue(attrs.value(QLatin1String("passwords")).toString()));
                p.comment = decodeValue(attrs.value(QLatin1String("comment")).toString());
                packages << p;
                current = &packages.last();
            } else if (name == QLatin1String("file")) {
                file = File();
                inFile = true;
            } else if (inFile && name == QLatin1String("url")) {
                file.url = decodeUrl(r.readElementText());
            } else if (inFile && name == QLatin1String("filename")) {
                file.name = decodeValue(r.readElementText());
            } else if (inFile && name == QLatin1String("size")) {
                bool ok = false;
                const qint64 size = decodeValue(r.readElementText()).toLongLong(&ok);
                if (ok && size > 0)
                    file.size = size;
            }
        } else if (r.isEndElement()) {
            if (r.name() == QLatin1String("file")) {
                inFile = false;
                if (!file.url.isEmpty()) {
                    if (!current) {
                        packages << Package();
                        current = &packages.last();
                    }
                    current->files << file;
                }
            } else if (r.name() == QLatin1String("package")) {
                current = nullptr;
            }
        }
    }
    if (r.hasError() && error)
        *error = QCoreApplication::translate("Dlc", "XML del contenedor DLC no válido: %1").arg(r.errorString());
    // Paquetes vacíos fuera
    QList<Package> out;
    for (const Package &p : std::as_const(packages))
        if (!p.files.isEmpty())
            out << p;
    if (out.isEmpty() && error && error->isEmpty())
        *error = QCoreApplication::translate("Dlc", "El contenedor DLC no contiene enlaces");
    return out;
}

} // namespace Dlc
