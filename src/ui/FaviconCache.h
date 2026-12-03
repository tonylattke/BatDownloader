#pragma once

#include <QHash>
#include <QIcon>
#include <QObject>
#include <QSet>

// Iconos de los servidores (columna Servidor). Se piden al propio host
// (https://host/favicon.ico) y se guardan en disco para la próxima vez.
class FaviconCache : public QObject
{
    Q_OBJECT
public:
    static FaviconCache *instance();
    QIcon icon(const QString &host);

Q_SIGNALS:
    void iconReady(const QString &host);

private:
    FaviconCache();
    void fetch(const QString &host);
    QString m_dir;
    QHash<QString, QIcon> m_icons;
    QSet<QString> m_pending;
};
