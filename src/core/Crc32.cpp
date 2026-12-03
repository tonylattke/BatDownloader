#include "Crc32.h"

#include <QFile>
#include <QRegularExpression>

namespace Crc32 {

namespace {
const quint32 *table()
{
    static quint32 t[256];
    static bool ready = false;
    if (!ready) {
        for (quint32 i = 0; i < 256; ++i) {
            quint32 c = i;
            for (int k = 0; k < 8; ++k)
                c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
            t[i] = c;
        }
        ready = true;
    }
    return t;
}
} // namespace

quint32 update(quint32 crc, const char *data, qint64 size)
{
    const quint32 *t = table();
    crc = ~crc;
    for (qint64 i = 0; i < size; ++i)
        crc = t[(crc ^ quint8(data[i])) & 0xFF] ^ (crc >> 8);
    return ~crc;
}

qint64 ofFile(const QString &path, const std::atomic<bool> *cancel)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return -1;
    QByteArray buffer(4 * 1024 * 1024, Qt::Uninitialized);
    quint32 crc = 0;
    while (true) {
        if (cancel && cancel->load())
            return -1;
        const qint64 n = file.read(buffer.data(), buffer.size());
        if (n < 0)
            return -1;
        if (n == 0)
            break;
        crc = update(crc, buffer.constData(), n);
    }
    return qint64(crc);
}

QHash<QString, quint32> parseSfv(const QByteArray &content)
{
    QHash<QString, quint32> result;
    static const QRegularExpression line(QStringLiteral(R"(^(.+?)\s+([0-9A-Fa-f]{8})\s*$)"));
    for (const QByteArray &raw : content.split('\n')) {
        const QString l = QString::fromUtf8(raw).trimmed();
        if (l.isEmpty() || l.startsWith(QLatin1Char(';')))
            continue;
        const auto m = line.match(l);
        if (m.hasMatch())
            result.insert(m.captured(1).trimmed(), m.captured(2).toUInt(nullptr, 16));
    }
    return result;
}

} // namespace Crc32
