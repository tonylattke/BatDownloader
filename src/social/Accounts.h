#pragma once

#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>
#include <QUrl>

// Cuentas de las redes sociales. La sesión se inicia en el navegador integrado
// (así funcionan los captchas y la verificación en dos pasos); sus cookies se
// pasan a yt-dlp y gallery-dl para descargar contenido privado, stories, etc.
namespace Accounts {

struct Platform {
    QString id;                 // "instagram", "x", "facebook"
    QString name;               // "Instagram"
    QStringList domains;        // dominios de sus cookies
    QByteArray sessionCookie;   // presente solo con la sesión iniciada
    QUrl loginUrl;
};

const QList<Platform> &platforms();
// Plataforma de un host (instagram.com, m.facebook.com, fb.watch...) o nullptr
const Platform *forHost(const QString &host);
const Platform *byId(const QString &id);

bool isLoggedIn(const Platform &platform);
// Borra las cookies de esa plataforma en el navegador integrado
void logout(const Platform &platform);

} // namespace Accounts
