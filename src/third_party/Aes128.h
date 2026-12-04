#pragma once

#include <QByteArray>

#include <cstdint>

// AES-128 mínimo: descifrado ECB/CBC (Click'n'Load 2, DLC, atributos de Mega) y
// cifrado de bloques con tablas, usado en modo CTR para descifrar archivos de Mega.
// Implementación propia basada en FIPS-197 (dominio público, como tiny-AES).
namespace Aes128 {

// Descifra un bloque de 16 bytes
QByteArray decryptBlock(const QByteArray &key, const QByteArray &block);

// AES-128-CBC sin quitar relleno (los datos de CNL vienen rellenos con ceros).
// key e iv deben medir 16 bytes y data un múltiplo de 16; si no, devuelve vacío.
QByteArray decryptCbc(const QByteArray &key, const QByteArray &iv, const QByteArray &data);

// Cifra un bloque de 16 bytes
QByteArray encryptBlock(const QByteArray &key, const QByteArray &block);

// AES-128-CTR (cifrar y descifrar son la misma operación). El contador es un
// entero de 128 bits big-endian que empieza en iv y aumenta uno por bloque.
// Se puede aplicar a trozos en cualquier orden indicando su posición.
class Ctr
{
public:
    Ctr(const QByteArray &key, const QByteArray &iv);
    bool isValid() const { return m_valid; }
    // data está en la posición offset (bytes) del flujo
    void apply(char *data, qint64 size, qint64 offset) const;

private:
    uint32_t m_roundKeys[44];
    uint8_t m_iv[16];
    bool m_valid = false;
};

} // namespace Aes128
