// Pruebas de las partes puras: AES (Click'n'Load), contenedores DLC, CRC32/SFV y utilidades de enlaces.
#include "core/Crc32.h"
#include "core/LinkUtils.h"
#include "decrypter/DlcContainer.h"
#include "third_party/Aes128.h"

#include <QTest>

class TestCore : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void aesFips197()
    {
        // FIPS-197, apéndice C.1
        const QByteArray key = QByteArray::fromHex("000102030405060708090a0b0c0d0e0f");
        const QByteArray cipher = QByteArray::fromHex("69c4e0d86a7b0430d8cdb78070b4c55a");
        QCOMPARE(Aes128::decryptBlock(key, cipher).toHex(), QByteArray("00112233445566778899aabbccddeeff"));
    }

    void aesCbc()
    {
        // CBC con dos bloques: el primero se combina con el IV y el segundo con el primer bloque cifrado
        const QByteArray key = QByteArray::fromHex("000102030405060708090a0b0c0d0e0f");
        const QByteArray c1 = QByteArray::fromHex("69c4e0d86a7b0430d8cdb78070b4c55a");
        const QByteArray iv = QByteArray::fromHex("0f0e0d0c0b0a09080706050403020100");
        const QByteArray plain = Aes128::decryptCbc(key, iv, c1 + c1);
        QCOMPARE(plain.size(), 32);
        QByteArray p1 = QByteArray::fromHex("00112233445566778899aabbccddeeff");
        QByteArray expected1 = p1, expected2 = p1;
        for (int i = 0; i < 16; ++i) {
            expected1[i] = char(p1[i] ^ iv[i]);
            expected2[i] = char(p1[i] ^ c1[i]);
        }
        QCOMPARE(plain.left(16), expected1);
        QCOMPARE(plain.mid(16), expected2);
        QVERIFY(Aes128::decryptCbc(key, iv, QByteArray(15, 'x')).isEmpty());
    }

    void crc32()
    {
        QCOMPARE(Crc32::update(0, "123456789", 9), quint32(0xCBF43926));
        const auto sfv = Crc32::parseSfv("; comentario\r\nGame.part1.rar 1A2B3C4D\r\nnombre con espacios.rar  deadbeef\n");
        QCOMPARE(sfv.size(), 2);
        QCOMPARE(sfv.value(QStringLiteral("Game.part1.rar")), quint32(0x1A2B3C4D));
        QCOMPARE(sfv.value(QStringLiteral("nombre con espacios.rar")), quint32(0xDEADBEEF));
    }

    void extractUrls()
    {
        const QStringList urls = LinkUtils::extractUrls(
            QStringLiteral("mira https://a.com/x.rar, y (https://b.com/y). Repetido: https://a.com/x.rar\n"
                           "https://filecrypt.cc/Container/56731F2F31.html"));
        QCOMPARE(urls, QStringList({QStringLiteral("https://a.com/x.rar"), QStringLiteral("https://b.com/y"),
                                    QStringLiteral("https://filecrypt.cc/Container/56731F2F31.html")}));
        // Paréntesis que forman parte de la URL
        QCOMPARE(LinkUtils::extractUrls(QStringLiteral("https://en.wikipedia.org/wiki/Foo_(bar)")),
                 QStringList({QStringLiteral("https://en.wikipedia.org/wiki/Foo_(bar)")}));
    }

    void fileNames()
    {
        QCOMPARE(LinkUtils::fileNameFromUrl(QUrl(QStringLiteral("https://rapidgator.net/file/abc123/Game.part1.rar.html"))),
                 QStringLiteral("Game.part1.rar"));
        QCOMPARE(LinkUtils::fileNameFromUrl(QUrl(QStringLiteral("https://example.com/files/My%20File.zip?x=1"))),
                 QStringLiteral("My File.zip"));
        QCOMPARE(LinkUtils::fileNameFromUrl(QUrl(QStringLiteral("https://1fichier.com/?abc"))), QStringLiteral("1fichier.com"));
        QCOMPARE(LinkUtils::sanitizeFileName(QStringLiteral("a:b*c?.txt. ")), QStringLiteral("a_b_c_.txt"));
    }

    void contentDisposition()
    {
        QCOMPARE(LinkUtils::parseContentDisposition("attachment; filename=\"a b.zip\""), QStringLiteral("a b.zip"));
        QCOMPARE(LinkUtils::parseContentDisposition("attachment; filename*=UTF-8''%C3%B1and%C3%BA.rar"),
                 QString::fromUtf8("ñandú.rar"));
        QCOMPARE(LinkUtils::parseContentDisposition("inline; filename=plain.7z"), QStringLiteral("plain.7z"));
        QCOMPARE(LinkUtils::parseContentDisposition(""), QString());
    }

    void packageNames()
    {
        QCOMPARE(LinkUtils::packageNameFromFile(QStringLiteral("Game.part01.rar")), QStringLiteral("Game"));
        QCOMPARE(LinkUtils::packageNameFromFile(QStringLiteral("Game.7z.001")), QStringLiteral("Game"));
        QCOMPARE(LinkUtils::packageNameFromFile(QStringLiteral("Backup.tar.gz")), QStringLiteral("Backup"));
        QCOMPARE(LinkUtils::packageNameFromFile(QStringLiteral("video.mp4")), QStringLiteral("video"));
        QVERIFY(LinkUtils::isArchiveFile(QStringLiteral("x.part3.rar")));
        QVERIFY(!LinkUtils::isArchiveFile(QStringLiteral("Zelda.iso")));
    }

    void archives()
    {
        const QStringList paths = {
            QStringLiteral("D:/dl/Game.part2.rar"), QStringLiteral("D:/dl/Game.part1.rar"), QStringLiteral("D:/dl/other.zip"),
            QStringLiteral("D:/dl/movie.mkv"),      QStringLiteral("D:/dl/old.r00"),        QStringLiteral("D:/dl/old.rar"),
            QStringLiteral("D:/dl/Split.7z.002"),   QStringLiteral("D:/dl/Split.7z.001"),   QStringLiteral("D:/dl/Lonely.part2.rar"),
        };
        const QList<LinkUtils::ArchiveSet> sets = LinkUtils::findArchives(paths);
        QCOMPARE(sets.size(), 4); // Lonely no tiene primer volumen
        QCOMPARE(sets[0].first, QStringLiteral("D:/dl/Game.part1.rar"));
        QCOMPARE(sets[0].volumes.size(), 2);
        QCOMPARE(sets[1].first, QStringLiteral("D:/dl/other.zip"));
        QCOMPARE(sets[2].first, QStringLiteral("D:/dl/old.rar"));
        QCOMPARE(sets[2].volumes.size(), 2);
        QCOMPARE(sets[3].first, QStringLiteral("D:/dl/Split.7z.001"));
    }

    void dlcContainer()
    {
        // Contenedor generado con una clave conocida (00112233...ff); la respuesta del
        // servicio es esa clave cifrada con la clave fija del servicio (AES-128-CBC)
        const QByteArray container =
            "yR6C5rNCsxR/pLB3pnoOyBamitz3zJRU/4bMpIvfIssDp/68XZwNLe8uQeO2v84xJvxSznTCoKcc/sZUb3Qvla4LWO1px0k4ACKh"
            "wk60c/erNmPM6G4IqB/outGCJtG9fhAUaXvjWq2KNeymQGS5T2bdGSv1plXUZ2L4t4laVQmuZ2fS05l4KGWTZmCqF46SUISeqpbr"
            "NGlUQ+/x4NtO1Jvp/LUD437LLo+mmEEmwC8riHqd8WEbjkdONQUr3AuziuieubRZ09pQyWKCJbK7KPkZTKAy+z2OWyrLZtVLyfWx"
            "C6DqpGu3NUzEOZS+DzXVrusuFNipjQMBisxJpryrcQ0+ao1/TtQmoY/iUW/eF76fXOHw1Uchmd2YWvo2x8OEG7QR3JWUL9p1B/P0"
            "V5iPnXXneqvLorYDg+teJZoRG0ntD4odeEGjnXDD+a4r0q1rELTOCcI41fWLTMb1LcHx911xDvkBWgcx8lxRa/oCgxJS6reoUui4"
            "BA6g6+LE8UobRWGr31/Mzvtdl1D7wmS0trcnNj7n7hDXlmbn1uESXXWgw+Y0nMpzLPKEB4n9PJxI5Zd+s8h0uB40cs1p24kNWaTf"
            "Lb+xN7UlnJyF1U4tPhhpPj9CAESRICJS7oQkegJZcs/qOCcwE5+8/+ksGdfw7dMscnTlXj2xOPZbiUm6f8duz3+j97+StKZVjFrF"
            "4gHQ12u71WJVRZWyJd/Xeqpj01haaEX0ePVTs+SLU9B/kiOMPLDPMXQpFT6afTF0p2CmHa2lxtdJWZ6Dl/zCrRpDGben3Z1BHP8h"
            "IlCKZmcjr8w9hsuXfjvn29ghgYNYhMuNJGSqrOV1bJFrIG5607StdBRp60+lWm6vUbQC9UrOKsg=AAAAAAAAAAAAAAAAAAAAAAAA"
            "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA==";
        QVERIFY(Dlc::looksLikeDlc(container));
        QVERIFY(!Dlc::looksLikeDlc("https://example.com/a\nhttps://example.com/b"));
        QByteArray encrypted, key;
        QVERIFY(Dlc::split(container + "\r\n", &encrypted, &key));
        QCOMPARE(key.size(), 88);
        QCOMPARE(encrypted.size() % 16, 0);

        QString error;
        QVERIFY(Dlc::decryptWithServiceReply(encrypted, "<rc></rc>", &error).isEmpty());
        QVERIFY(!error.isEmpty());

        error.clear();
        const QByteArray xml = Dlc::decryptWithServiceReply(encrypted, "<rc>P2Ag05MCdsubEgYy456Buw==</rc>", &error);
        QVERIFY2(!xml.isEmpty(), qPrintable(error));
        const QList<Dlc::Package> packages = Dlc::parseXml(xml, &error);
        QCOMPARE(packages.size(), 1);
        const Dlc::Package &p = packages.first();
        QCOMPARE(p.name, QStringLiteral("Mi paquete"));
        QCOMPARE(p.comment, QStringLiteral("hola"));
        QCOMPARE(p.passwords, QStringList({QStringLiteral("clave1"), QStringLiteral("clave2")}));
        QCOMPARE(p.files.size(), 2);
        QCOMPARE(p.files[0].url, QStringLiteral("https://rapidgator.net/file/abc/archivo.part1.rar.html"));
        QCOMPARE(p.files[0].name, QStringLiteral("archivo.part1.rar"));
        QCOMPARE(p.files[0].size, qint64(1048576));
        QCOMPARE(p.urls().last(), QStringLiteral("https://ddownload.com/xyz123"));
    }

    void dlcPlainXml()
    {
        // Algunos generadores dejan las URL sin codificar
        const QByteArray xml = "<dlc><content><package name=\"UGFxdWV0ZQ==\"><file><url>https://a.com/x</url></file>"
                               "<file><url>aHR0cHM6Ly9iLmNvbS95</url></file></package></content></dlc>";
        QString error;
        const QList<Dlc::Package> packages = Dlc::parseXml(xml, &error);
        QCOMPARE(packages.size(), 1);
        QCOMPARE(packages[0].name, QStringLiteral("Paquete"));
        QCOMPARE(packages[0].urls(), QStringList({QStringLiteral("https://a.com/x"), QStringLiteral("https://b.com/y")}));
    }

    void formatting()
    {
        QVERIFY(LinkUtils::formatBytes(1024).endsWith(QStringLiteral("KiB")));
        QCOMPARE(LinkUtils::formatEta(3725), QStringLiteral("1h 02m"));
        QCOMPARE(LinkUtils::regexLines(QStringLiteral("##comentario\n.*sample/.*\n\n.*\\.jpe?g")),
                 QStringList({QStringLiteral(".*sample/.*"), QStringLiteral(".*\\.jpe?g")}));
    }
};

QTEST_GUILESS_MAIN(TestCore)
#include "test_core.moc"
