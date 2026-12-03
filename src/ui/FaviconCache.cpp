#include "FaviconCache.h"

#include "core/Net.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QPixmap>
#include <QStandardPaths>
#include <QUrl>

FaviconCache *FaviconCache::instance()
{
    static FaviconCache *cache = new FaviconCache;
    return cache;
}

FaviconCache::FaviconCache()
    : QObject(QCoreApplication::instance())
{
    m_dir = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + QStringLiteral("/favicons");
    QDir().mkpath(m_dir);
}

QIcon FaviconCache::icon(const QString &host)
{
    if (host.isEmpty())
        return {};
    auto it = m_icons.constFind(host);
    if (it != m_icons.constEnd())
        return *it;
    const QString path = m_dir + QLatin1Char('/') + host + QStringLiteral(".png");
    if (QFile::exists(path)) {
        QIcon icon(path);
        m_icons.insert(host, icon);
        return icon;
    }
    m_icons.insert(host, QIcon()); // no se vuelve a pedir en esta sesión
    fetch(host);
    return {};
}

void FaviconCache::fetch(const QString &host)
{
    if (m_pending.contains(host))
        return;
    m_pending.insert(host);
    const QUrl url(QStringLiteral("https://%1/favicon.ico").arg(host));
    Net::get(url, this, [this, host](const Net::Response &r) {
        m_pending.remove(host);
        if (!r.ok() || r.body.isEmpty())
            return;
        QImage image;
        if (!image.loadFromData(r.body))
            return;
        image = image.scaled(16, 16, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        const QString path = m_dir + QLatin1Char('/') + host + QStringLiteral(".png");
        image.save(path, "PNG");
        m_icons.insert(host, QIcon(QPixmap::fromImage(image)));
        Q_EMIT iconReady(host);
    });
}
