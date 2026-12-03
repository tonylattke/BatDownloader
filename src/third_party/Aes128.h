#pragma once

#include <QByteArray>

// AES-128 mínimo (solo descifrado ECB/CBC), suficiente para Click'n'Load 2:
// los enlaces llegan cifrados con AES-128-CBC usando la clave también como IV.
// Implementación propia basada en FIPS-197 (dominio público, como tiny-AES).
namespace Aes128 {

// Descifra un bloque de 16 bytes
QByteArray decryptBlock(const QByteArray &key, const QByteArray &block);

// AES-128-CBC sin quitar relleno (los datos de CNL vienen rellenos con ceros).
// key e iv deben medir 16 bytes y data un múltiplo de 16; si no, devuelve vacío.
QByteArray decryptCbc(const QByteArray &key, const QByteArray &iv, const QByteArray &data);

} // namespace Aes128
