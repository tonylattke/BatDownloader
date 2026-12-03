#include "QueueStore.h"

#include "PackageModel.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>

QueueStore::QueueStore(PackageModel *downloads, PackageModel *grabber, QObject *parent)
    : QObject(parent)
    , m_downloads(downloads)
    , m_grabber(grabber)
{
    m_debounce.setSingleShot(true);
    m_debounce.setInterval(1500);
    connect(&m_debounce, &QTimer::timeout, this, &QueueStore::save);
    m_periodic.setInterval(30000);
    connect(&m_periodic, &QTimer::timeout, this, &QueueStore::save);
    m_periodic.start();
    connect(downloads, &PackageModel::structureChanged, this, &QueueStore::scheduleSave);
    connect(grabber, &PackageModel::structureChanged, this, &QueueStore::scheduleSave);
}

QString QueueStore::path(const QString &name)
{
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    QDir().mkpath(dir);
    return dir + QLatin1Char('/') + name;
}

void QueueStore::load()
{
    loadInto(m_downloads, path(QStringLiteral("downloads.json")));
    loadInto(m_grabber, path(QStringLiteral("linkgrabber.json")));
}

void QueueStore::save()
{
    m_debounce.stop();
    saveFrom(m_downloads, path(QStringLiteral("downloads.json")));
    saveFrom(m_grabber, path(QStringLiteral("linkgrabber.json")));
}

void QueueStore::scheduleSave()
{
    m_debounce.start();
}

void QueueStore::loadInto(PackageModel *model, const QString &file)
{
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly))
        return;
    const QJsonArray arr = QJsonDocument::fromJson(f.readAll()).object().value(QStringLiteral("packages")).toArray();
    for (const QJsonValue &v : arr) {
        FilePackage *p = FilePackage::fromJson(v.toObject());
        if (p->links.isEmpty()) {
            delete p;
            continue;
        }
        model->addPackage(p);
    }
}

void QueueStore::saveFrom(PackageModel *model, const QString &file)
{
    QJsonArray arr;
    for (const FilePackage *p : model->packages())
        arr.append(p->toJson());
    QJsonObject root;
    root[QStringLiteral("version")] = 1;
    root[QStringLiteral("packages")] = arr;
    QSaveFile f(file);
    if (!f.open(QIODevice::WriteOnly))
        return;
    f.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    f.commit();
}
