#include "Accounts.h"

#include "browser/BrowserService.h"

#include <QDateTime>
#include <QNetworkCookie>

namespace Accounts {

const QList<Platform> &platforms()
{
    static const QList<Platform> list = {
        {QStringLiteral("instagram"), QStringLiteral("Instagram"), {QStringLiteral("instagram.com")}, "sessionid",
         QUrl(QStringLiteral("https://www.instagram.com/accounts/login/"))},
        {QStringLiteral("facebook"), QStringLiteral("Facebook"), {QStringLiteral("facebook.com")}, "c_user",
         QUrl(QStringLiteral("https://www.facebook.com/login/"))},
        {QStringLiteral("x"), QStringLiteral("X"), {QStringLiteral("x.com"), QStringLiteral("twitter.com")}, "auth_token",
         QUrl(QStringLiteral("https://x.com/i/flow/login"))},
    };
    return list;
}

const Platform *forHost(const QString &rawHost)
{
    QString host = rawHost.toLower();
    if (host.startsWith(QStringLiteral("www.")))
        host.remove(0, 4);
    // Dominios cortos de Facebook (fb.watch, fb.com, fb.me)
    if (host == QStringLiteral("fb.watch") || host == QStringLiteral("fb.com") || host == QStringLiteral("fb.me")
        || host.endsWith(QStringLiteral(".fb.com")))
        return byId(QStringLiteral("facebook"));
    for (const Platform &p : platforms())
        for (const QString &d : p.domains)
            if (host == d || host.endsWith(QLatin1Char('.') + d))
                return &p;
    return nullptr;
}

const Platform *byId(const QString &id)
{
    for (const Platform &p : platforms())
        if (p.id == id)
            return &p;
    return nullptr;
}

bool isLoggedIn(const Platform &platform)
{
    CookieJar *jar = BrowserService::instance()->cookieJar();
    if (!jar)
        return false;
    const QDateTime now = QDateTime::currentDateTimeUtc();
    for (const QNetworkCookie &c : jar->cookies()) {
        if (c.name() != platform.sessionCookie || c.value().isEmpty())
            continue;
        if (!c.isSessionCookie() && c.expirationDate().isValid() && c.expirationDate() < now)
            continue;
        QString d = c.domain();
        if (d.startsWith(QLatin1Char('.')))
            d.remove(0, 1);
        for (const QString &want : platform.domains)
            if (d == want || d.endsWith(QLatin1Char('.') + want))
                return true;
    }
    return false;
}

void logout(const Platform &platform)
{
    BrowserService::instance()->deleteCookies(platform.domains);
}

} // namespace Accounts
