// Pruebas de las partes puras: AES (Click'n'Load), contenedores DLC, CRC32/SFV y utilidades de enlaces.
#include "core/Crc32.h"
#include "core/LinkUtils.h"
#include "decrypter/DlcContainer.h"
#include "plugins/MegaCrypto.h"
#include "third_party/Aes128.h"

#include <QTemporaryDir>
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

    void aesEncryptAndCtr()
    {
        // FIPS-197 C.1 (cifrado) y NIST SP 800-38A F.5.1 (CTR), también a trozos desalineados
        const QByteArray key = QByteArray::fromHex("000102030405060708090a0b0c0d0e0f");
        QCOMPARE(Aes128::encryptBlock(key, QByteArray::fromHex("00112233445566778899aabbccddeeff")).toHex(),
                 QByteArray("69c4e0d86a7b0430d8cdb78070b4c55a"));
        const Aes128::Ctr ctr(QByteArray::fromHex("2b7e151628aed2a6abf7158809cf4f3c"),
                              QByteArray::fromHex("f0f1f2f3f4f5f6f7f8f9fafbfcfdfeff"));
        QByteArray data = QByteArray::fromHex("6bc1bee22e409f96e93d7e117393172aae2d8a571e03ac9c9eb76fac45af8e51");
        ctr.apply(data.data(), 7, 0);
        ctr.apply(data.data() + 7, 20, 7);
        ctr.apply(data.data() + 27, 5, 27);
        QCOMPARE(data.toHex(), QByteArray("874d6191b620e3261bef6864990db6ce9806f66b7970fdff8617187bb9fffdff"));
    }

    void megaCrypto()
    {
        // Vectores generados con la biblioteca cryptography de Python
        const QByteArray key32 = QByteArray::fromHex("101112131415161718191a1b1c1d1e1f202122232425262728292a2b2c2d2e2f");
        QCOMPARE(MegaCrypto::fromBase64Url(QStringLiteral("EBESExQVFhcYGRobHB0eHyAhIiMkJSYnKCkqKywtLi8")), key32);
        bool ok = false;
        QCOMPARE(MegaCrypto::decryptName(QStringLiteral("GY3qiFYCRo_88h08E6Vwx4eM_YHQ2ZqBXrg35QcCLCI"),
                                         MegaCrypto::fileAesKey(key32), &ok),
                 QStringLiteral("prueba.bin"));
        QVERIFY(ok);
        // Clave del nodo cifrada con la de la carpeta
        const QByteArray folderKey = MegaCrypto::fromBase64Url(QStringLiteral("oKGio6SlpqeoqaqrrK2urw"));
        QCOMPARE(MegaCrypto::decryptNodeKey(QStringLiteral("owner123:hN-YiER8rI156hI5cqIKc_TKCfhIPWFt8S1uKaaQh9g"), folderKey),
                 key32);
        // Archivo cifrado con AES-CTR
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString in = dir.filePath(QStringLiteral("a.part")), out = dir.filePath(QStringLiteral("a.tmp"));
        QFile f(in);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(QByteArray::fromBase64(
            "mJbDXtS5MNA3i7DdLsptQP+T8cTttXivzgrDUm94om0HmKOtTaDp6a742pIAtvPr39oU7qTxfASf7Vz8t+euwA6ZXbyW2MeZ5Yb0"
            "OpC1XQd1XTYJ4HZGdmPDZn49Pif602Q6tBH88mS3e81hMghjuncGVfMQynLyvtZthAGcOIL+xWlL6mXEQXFL+uH+jVpAfbj9tTig"
            "JjTnXHNtEJfA3C0MWqV96CLwq4GyWcrTDil1Oe2KH04i/abOcqxKMqIYqUXK6vtFbIBiEjleM80Ida8TFSMrApexSgrr3NiJH9mP"
            "jLgpVbXkd4uiOEr3I4oC9hOcQy1pUu/+OjHk/mkfToWQaR0dMOQkliknYDQG6r+79Pdjx4lzN6cLUHaeU4eQ9Db2D59oDiHBj5ur"
            "pU7juah2zMRE6/ruyMuWpXPg6R2Q6gKcb826u1gXGcyJUvppc5PV6du8TmitDcVGcO78Kp4XpPKIyGrTXYltCeThZe/S9FOgPQCV"
            "PcJCqLwDG/DhBrIV/O66oAal7pfwE2fYDxSr2HqN3aw3QgJ+9+rq4Cev8F87rlNBAcrJ5J0sr/raXdmGuZCqWdZKBpq+FxEtkTG1"
            "6+SgGvqVmF6vW4MazqOYmuqe9GvyMFllsUurFL9mvDTHf/WWTZ1LKhsadtyDwjC3IdymNsz3Juh/5oYAqM6QzkPbjyFjwU9LC6eG"
            "hag4wVAC8QkB4SIS8I7RgT+IrAVa+vVLYdWrFQzbmWmp30hnIoVnN6XgtmmKu746CaYcc9JKd1s+skVmBlr3i+i+O+MTiFBG9EAC"
            "XbP42+BVBbcT3KKFb4C44lnUg7/XFv3QLQHKZ95puqFZo1gRABisNuPfusBAhM6zehc4cKqx4m0dlUAQn5DxnZwr/vwCStATA/UQ"
            "4SZ6N1EUvCClLghf4GUVw8EM93HJVhHP6P0Te/HoeTWjm53E2YulNgbqSTY70+KDCUTkwOuqk8GjilaKjMtkjVt8upi8YH0Wwl06"
            "ICcpo3jwKoGSnKEEXur3+HXdSvUnVSe72/VLxfgK9iV4Dowrhm8pvYxNjtlX/Ft/bsjW1WcrRaax09cpw/qX8fT17wxqhy88KPTy"
            "yDXOp/bICWIuZBrcZ68VZedBBx4OtXzvj0FHGNKKKkibjfF90IL4dc39WWpWIjkVc/eyq1H4eW+FA2gwinre6njSVlELpN+Jasi7"
            "XwAY+aBdW6NdplM40eocQlT5/02y/+qaEG/fsVk0vWrp9dsCaJUfpnJV/gLub5o2aK3/GUoE8p9jQwkLWS5hoh8bWE/OdiC8I/M4"
            "ad3JEBMlUuAypkPn/F/VypiDMGBIbzEvfA=="));
        f.close();
        std::atomic<qint64> done{0};
        std::atomic<bool> cancel{false};
        QCOMPARE(MegaCrypto::decryptFile(in, out, key32, &done, &cancel), QString());
        QFile r(out);
        QVERIFY(r.open(QIODevice::ReadOnly));
        const QByteArray plain = r.readAll();
        QCOMPARE(plain.size(), 1000);
        for (int i = 0; i < plain.size(); ++i)
            QCOMPARE(quint8(plain[i]), quint8((i * 7 + 3) % 256));
        QCOMPARE(done.load(), qint64(1000));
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
