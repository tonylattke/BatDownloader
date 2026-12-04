// Parte de red de DlcContainer.h (aparte para que las pruebas no dependan de Qt Network)
#include "DlcContainer.h"

#include <QCoreApplication>

#include "core/Net.h"

#include <QUrl>

namespace Dlc {

void decrypt(const QByteArray &container, QObject *context,
             std::function<void(const QList<Package> &packages, const QString &error)> done)
{
    QByteArray encrypted, dlcKey;
    if (!split(container, &encrypted, &dlcKey)) {
        done({}, QCoreApplication::translate("Dlc", "El archivo no es un contenedor DLC válido"));
        return;
    }
    // La clave lleva + / =: hay que codificarla (pyLoad la manda sin codificar)
    const QUrl url(QStringLiteral("http://service.jdownloader.org/dlcrypt/service.php?srcType=dlc&destType=pylo&data=")
                       + QString::fromLatin1(QUrl::toPercentEncoding(QString::fromLatin1(dlcKey))));
    Net::get(url, context, [encrypted, done](const Net::Response &response) {
        if (!response.ok()) {
            done({}, QCoreApplication::translate("Dlc", "No se pudo contactar con el servicio DLC de JDownloader: %1")
                         .arg(response.errorString.isEmpty() ? QString::number(response.status) : response.errorString));
            return;
        }
        QString error;
        const QByteArray xml = decryptWithServiceReply(encrypted, response.body, &error);
        if (xml.isEmpty()) {
            done({}, error);
            return;
        }
        const QList<Package> packages = parseXml(xml, &error);
        done(packages, packages.isEmpty() ? error : QString());
    });
}

} // namespace Dlc
