#pragma once

#include <QByteArray>
#include <QHash>
#include <QString>

#include <atomic>

namespace Crc32 {

// CRC32 (el de zip/SFV) acumulativo: empezar con crc = 0
quint32 update(quint32 crc, const char *data, qint64 size);

// CRC32 de un archivo; -1 si no se puede leer o si *cancel pasa a true
qint64 ofFile(const QString &path, const std::atomic<bool> *cancel = nullptr);

// Contenido de un .sfv: nombre de archivo -> CRC esperado
QHash<QString, quint32> parseSfv(const QByteArray &content);

} // namespace Crc32
