#include "Aes128.h"

#include <cstdint>
#include <cstring>

namespace {

const uint8_t sbox[256] = {
    0x63, 0x7c, 0x77, 0x7b, 0xf2, 0x6b, 0x6f, 0xc5, 0x30, 0x01, 0x67, 0x2b, 0xfe, 0xd7, 0xab, 0x76,
    0xca, 0x82, 0xc9, 0x7d, 0xfa, 0x59, 0x47, 0xf0, 0xad, 0xd4, 0xa2, 0xaf, 0x9c, 0xa4, 0x72, 0xc0,
    0xb7, 0xfd, 0x93, 0x26, 0x36, 0x3f, 0xf7, 0xcc, 0x34, 0xa5, 0xe5, 0xf1, 0x71, 0xd8, 0x31, 0x15,
    0x04, 0xc7, 0x23, 0xc3, 0x18, 0x96, 0x05, 0x9a, 0x07, 0x12, 0x80, 0xe2, 0xeb, 0x27, 0xb2, 0x75,
    0x09, 0x83, 0x2c, 0x1a, 0x1b, 0x6e, 0x5a, 0xa0, 0x52, 0x3b, 0xd6, 0xb3, 0x29, 0xe3, 0x2f, 0x84,
    0x53, 0xd1, 0x00, 0xed, 0x20, 0xfc, 0xb1, 0x5b, 0x6a, 0xcb, 0xbe, 0x39, 0x4a, 0x4c, 0x58, 0xcf,
    0xd0, 0xef, 0xaa, 0xfb, 0x43, 0x4d, 0x33, 0x85, 0x45, 0xf9, 0x02, 0x7f, 0x50, 0x3c, 0x9f, 0xa8,
    0x51, 0xa3, 0x40, 0x8f, 0x92, 0x9d, 0x38, 0xf5, 0xbc, 0xb6, 0xda, 0x21, 0x10, 0xff, 0xf3, 0xd2,
    0xcd, 0x0c, 0x13, 0xec, 0x5f, 0x97, 0x44, 0x17, 0xc4, 0xa7, 0x7e, 0x3d, 0x64, 0x5d, 0x19, 0x73,
    0x60, 0x81, 0x4f, 0xdc, 0x22, 0x2a, 0x90, 0x88, 0x46, 0xee, 0xb8, 0x14, 0xde, 0x5e, 0x0b, 0xdb,
    0xe0, 0x32, 0x3a, 0x0a, 0x49, 0x06, 0x24, 0x5c, 0xc2, 0xd3, 0xac, 0x62, 0x91, 0x95, 0xe4, 0x79,
    0xe7, 0xc8, 0x37, 0x6d, 0x8d, 0xd5, 0x4e, 0xa9, 0x6c, 0x56, 0xf4, 0xea, 0x65, 0x7a, 0xae, 0x08,
    0xba, 0x78, 0x25, 0x2e, 0x1c, 0xa6, 0xb4, 0xc6, 0xe8, 0xdd, 0x74, 0x1f, 0x4b, 0xbd, 0x8b, 0x8a,
    0x70, 0x3e, 0xb5, 0x66, 0x48, 0x03, 0xf6, 0x0e, 0x61, 0x35, 0x57, 0xb9, 0x86, 0xc1, 0x1d, 0x9e,
    0xe1, 0xf8, 0x98, 0x11, 0x69, 0xd9, 0x8e, 0x94, 0x9b, 0x1e, 0x87, 0xe9, 0xce, 0x55, 0x28, 0xdf,
    0x8c, 0xa1, 0x89, 0x0d, 0xbf, 0xe6, 0x42, 0x68, 0x41, 0x99, 0x2d, 0x0f, 0xb0, 0x54, 0xbb, 0x16};

uint8_t invSbox[256];
bool invReady = false;

void prepareInverse()
{
    if (invReady)
        return;
    for (int i = 0; i < 256; ++i)
        invSbox[sbox[i]] = uint8_t(i);
    invReady = true;
}

uint8_t xtime(uint8_t x)
{
    return uint8_t((x << 1) ^ ((x & 0x80) ? 0x1b : 0x00));
}

uint8_t mul(uint8_t x, uint8_t y)
{
    uint8_t r = 0;
    while (y) {
        if (y & 1)
            r ^= x;
        x = xtime(x);
        y >>= 1;
    }
    return r;
}

// 11 claves de ronda de 16 bytes
void expandKey(const uint8_t *key, uint8_t *roundKeys)
{
    static const uint8_t rcon[10] = {0x01, 0x02, 0x04, 0x08, 0x10, 0x20, 0x40, 0x80, 0x1b, 0x36};
    std::memcpy(roundKeys, key, 16);
    for (int i = 4; i < 44; ++i) {
        uint8_t t[4];
        std::memcpy(t, roundKeys + (i - 1) * 4, 4);
        if (i % 4 == 0) {
            const uint8_t first = t[0];
            t[0] = uint8_t(sbox[t[1]] ^ rcon[i / 4 - 1]);
            t[1] = sbox[t[2]];
            t[2] = sbox[t[3]];
            t[3] = sbox[first];
        }
        for (int j = 0; j < 4; ++j)
            roundKeys[i * 4 + j] = uint8_t(roundKeys[(i - 4) * 4 + j] ^ t[j]);
    }
}

void addRoundKey(uint8_t *state, const uint8_t *roundKey)
{
    for (int i = 0; i < 16; ++i)
        state[i] ^= roundKey[i];
}

// El estado se guarda por columnas: state[c*4 + r]
void invShiftRows(uint8_t *s)
{
    uint8_t t;
    // fila 1: rotar a la derecha 1
    t = s[13]; s[13] = s[9]; s[9] = s[5]; s[5] = s[1]; s[1] = t;
    // fila 2: rotar 2
    t = s[2]; s[2] = s[10]; s[10] = t;
    t = s[6]; s[6] = s[14]; s[14] = t;
    // fila 3: rotar a la derecha 3 (= izquierda 1)
    t = s[3]; s[3] = s[7]; s[7] = s[11]; s[11] = s[15]; s[15] = t;
}

void invSubBytes(uint8_t *s)
{
    for (int i = 0; i < 16; ++i)
        s[i] = invSbox[s[i]];
}

void invMixColumns(uint8_t *s)
{
    for (int c = 0; c < 4; ++c) {
        uint8_t *col = s + c * 4;
        const uint8_t a0 = col[0], a1 = col[1], a2 = col[2], a3 = col[3];
        col[0] = uint8_t(mul(a0, 14) ^ mul(a1, 11) ^ mul(a2, 13) ^ mul(a3, 9));
        col[1] = uint8_t(mul(a0, 9) ^ mul(a1, 14) ^ mul(a2, 11) ^ mul(a3, 13));
        col[2] = uint8_t(mul(a0, 13) ^ mul(a1, 9) ^ mul(a2, 14) ^ mul(a3, 11));
        col[3] = uint8_t(mul(a0, 11) ^ mul(a1, 13) ^ mul(a2, 9) ^ mul(a3, 14));
    }
}

void decryptRaw(const uint8_t *roundKeys, uint8_t *state)
{
    addRoundKey(state, roundKeys + 160);
    for (int round = 9; round >= 1; --round) {
        invShiftRows(state);
        invSubBytes(state);
        addRoundKey(state, roundKeys + round * 16);
        invMixColumns(state);
    }
    invShiftRows(state);
    invSubBytes(state);
    addRoundKey(state, roundKeys);
}

// --- Cifrado con tablas T (una búsqueda por byte y ronda) ---
struct EncTables {
    uint32_t te[4][256];
    EncTables()
    {
        for (int i = 0; i < 256; ++i) {
            const uint8_t s = sbox[i];
            const uint8_t s2 = xtime(s);
            const uint8_t s3 = uint8_t(s2 ^ s);
            const uint32_t w = (uint32_t(s2) << 24) | (uint32_t(s) << 16) | (uint32_t(s) << 8) | s3;
            te[0][i] = w;
            te[1][i] = (w >> 8) | (w << 24);
            te[2][i] = (w >> 16) | (w << 16);
            te[3][i] = (w >> 24) | (w << 8);
        }
    }
};

const EncTables &encTables()
{
    static const EncTables tables; // inicialización segura entre hilos (C++11)
    return tables;
}

uint32_t load32(const uint8_t *p)
{
    return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | p[3];
}

void store32(uint8_t *p, uint32_t v)
{
    p[0] = uint8_t(v >> 24);
    p[1] = uint8_t(v >> 16);
    p[2] = uint8_t(v >> 8);
    p[3] = uint8_t(v);
}

void expandKeyWords(const uint8_t *key, uint32_t *rk)
{
    uint8_t bytes[176];
    expandKey(key, bytes);
    for (int i = 0; i < 44; ++i)
        rk[i] = load32(bytes + i * 4);
}

void encryptRaw(const uint32_t *rk, const uint8_t *in, uint8_t *out)
{
    const EncTables &T = encTables();
    uint32_t s0 = load32(in) ^ rk[0], s1 = load32(in + 4) ^ rk[1], s2 = load32(in + 8) ^ rk[2], s3 = load32(in + 12) ^ rk[3];
    for (int r = 1; r < 10; ++r) {
        const uint32_t *k = rk + r * 4;
        const uint32_t t0 = T.te[0][s0 >> 24] ^ T.te[1][(s1 >> 16) & 0xff] ^ T.te[2][(s2 >> 8) & 0xff] ^ T.te[3][s3 & 0xff] ^ k[0];
        const uint32_t t1 = T.te[0][s1 >> 24] ^ T.te[1][(s2 >> 16) & 0xff] ^ T.te[2][(s3 >> 8) & 0xff] ^ T.te[3][s0 & 0xff] ^ k[1];
        const uint32_t t2 = T.te[0][s2 >> 24] ^ T.te[1][(s3 >> 16) & 0xff] ^ T.te[2][(s0 >> 8) & 0xff] ^ T.te[3][s1 & 0xff] ^ k[2];
        const uint32_t t3 = T.te[0][s3 >> 24] ^ T.te[1][(s0 >> 16) & 0xff] ^ T.te[2][(s1 >> 8) & 0xff] ^ T.te[3][s2 & 0xff] ^ k[3];
        s0 = t0; s1 = t1; s2 = t2; s3 = t3;
    }
    const uint32_t *k = rk + 40;
    auto last = [](uint32_t a, uint32_t b, uint32_t c, uint32_t d) {
        return (uint32_t(sbox[a >> 24]) << 24) | (uint32_t(sbox[(b >> 16) & 0xff]) << 16)
               | (uint32_t(sbox[(c >> 8) & 0xff]) << 8) | uint32_t(sbox[d & 0xff]);
    };
    store32(out, last(s0, s1, s2, s3) ^ k[0]);
    store32(out + 4, last(s1, s2, s3, s0) ^ k[1]);
    store32(out + 8, last(s2, s3, s0, s1) ^ k[2]);
    store32(out + 12, last(s3, s0, s1, s2) ^ k[3]);
}

} // namespace

namespace Aes128 {

QByteArray decryptBlock(const QByteArray &key, const QByteArray &block)
{
    if (key.size() != 16 || block.size() != 16)
        return {};
    prepareInverse();
    uint8_t roundKeys[176];
    expandKey(reinterpret_cast<const uint8_t *>(key.constData()), roundKeys);
    QByteArray out = block;
    decryptRaw(roundKeys, reinterpret_cast<uint8_t *>(out.data()));
    return out;
}

QByteArray decryptCbc(const QByteArray &key, const QByteArray &iv, const QByteArray &data)
{
    if (key.size() != 16 || iv.size() != 16 || data.isEmpty() || data.size() % 16 != 0)
        return {};
    prepareInverse();
    uint8_t roundKeys[176];
    expandKey(reinterpret_cast<const uint8_t *>(key.constData()), roundKeys);
    QByteArray out(data.size(), Qt::Uninitialized);
    uint8_t prev[16];
    std::memcpy(prev, iv.constData(), 16);
    for (int offset = 0; offset < data.size(); offset += 16) {
        uint8_t block[16];
        std::memcpy(block, data.constData() + offset, 16);
        uint8_t state[16];
        std::memcpy(state, block, 16);
        decryptRaw(roundKeys, state);
        for (int i = 0; i < 16; ++i)
            out[offset + i] = char(state[i] ^ prev[i]);
        std::memcpy(prev, block, 16);
    }
    return out;
}

QByteArray encryptBlock(const QByteArray &key, const QByteArray &block)
{
    if (key.size() != 16 || block.size() != 16)
        return {};
    uint32_t rk[44];
    expandKeyWords(reinterpret_cast<const uint8_t *>(key.constData()), rk);
    QByteArray out(16, Qt::Uninitialized);
    encryptRaw(rk, reinterpret_cast<const uint8_t *>(block.constData()), reinterpret_cast<uint8_t *>(out.data()));
    return out;
}

Ctr::Ctr(const QByteArray &key, const QByteArray &iv)
{
    std::memset(m_roundKeys, 0, sizeof(m_roundKeys));
    std::memset(m_iv, 0, sizeof(m_iv));
    if (key.size() != 16 || iv.size() != 16)
        return;
    expandKeyWords(reinterpret_cast<const uint8_t *>(key.constData()), m_roundKeys);
    std::memcpy(m_iv, iv.constData(), 16);
    m_valid = true;
}

void Ctr::apply(char *data, qint64 size, qint64 offset) const
{
    if (!m_valid || size <= 0 || offset < 0)
        return;
    // Contador inicial = iv + offset/16 (suma de 128 bits)
    uint64_t hi = (uint64_t(load32(m_iv)) << 32) | load32(m_iv + 4);
    uint64_t lo = (uint64_t(load32(m_iv + 8)) << 32) | load32(m_iv + 12);
    const uint64_t add = uint64_t(offset / 16);
    const uint64_t before = lo;
    lo += add;
    if (lo < before)
        ++hi;
    int skip = int(offset % 16);
    uint8_t counter[16];
    uint8_t stream[16];
    qint64 pos = 0;
    while (pos < size) {
        store32(counter, uint32_t(hi >> 32));
        store32(counter + 4, uint32_t(hi));
        store32(counter + 8, uint32_t(lo >> 32));
        store32(counter + 12, uint32_t(lo));
        encryptRaw(m_roundKeys, counter, stream);
        const int n = int(qMin<qint64>(16 - skip, size - pos));
        for (int i = 0; i < n; ++i)
            data[pos + i] = char(uint8_t(data[pos + i]) ^ stream[skip + i]);
        pos += n;
        skip = 0;
        if (++lo == 0)
            ++hi;
    }
}

} // namespace Aes128
