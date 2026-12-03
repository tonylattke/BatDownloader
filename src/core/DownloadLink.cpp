#include "DownloadLink.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QUuid>

QString newId()
{
    return QUuid::createUuid().toString(QUuid::Id128);
}

QString linkStateName(LinkState s)
{
    auto tr = [](const char *t) { return QCoreApplication::translate("LinkState", t); };
    switch (s) {
    case LinkState::Idle: return {};
    case LinkState::Queued: return tr("En cola");
    case LinkState::Resolving: return tr("Resolviendo enlace...");
    case LinkState::WaitingUser: return tr("Esperando al usuario en el Navegador");
    case LinkState::Waiting: return tr("Esperando");
    case LinkState::Downloading: return tr("Descargando");
    case LinkState::Paused: return tr("Detenido");
    case LinkState::Finished: return tr("Terminado");
    case LinkState::Skipped: return tr("Omitido: el archivo ya existe");
    case LinkState::Failed: return tr("Error");
    case LinkState::Offline: return tr("Archivo no disponible");
    case LinkState::Extracting: return tr("Extrayendo...");
    case LinkState::Extracted: return tr("Extracción correcta");
    case LinkState::ExtractFailed: return tr("Error de extracción");
    }
    return {};
}

QString availabilityText(Availability a)
{
    auto tr = [](const char *t) { return QCoreApplication::translate("Availability", t); };
    switch (a) {
    case Availability::Unknown: return tr("Desconocido");
    case Availability::Checking: return tr("Comprobando...");
    case Availability::Online: return tr("En línea");
    case Availability::Offline: return tr("Fuera de línea");
    case Availability::NeedsBrowser: return tr("Gratis (navegador)");
    }
    return {};
}

QJsonObject DownloadLink::toJson() const
{
    QJsonObject o;
    o[QStringLiteral("id")] = id;
    o[QStringLiteral("url")] = url;
    if (!mirrors.isEmpty())
        o[QStringLiteral("mirrors")] = QJsonArray::fromStringList(mirrors);
    if (!pluginId.isEmpty())
        o[QStringLiteral("plugin")] = pluginId;
    o[QStringLiteral("name")] = name;
    o[QStringLiteral("size")] = double(size);
    o[QStringLiteral("done")] = double(done);
    o[QStringLiteral("host")] = host;
    o[QStringLiteral("state")] = int(state);
    o[QStringLiteral("availability")] = int(availability);
    o[QStringLiteral("status")] = status;
    if (!comment.isEmpty())
        o[QStringLiteral("comment")] = comment;
    if (!filePath.isEmpty())
        o[QStringLiteral("filePath")] = filePath;
    if (!extra.isEmpty())
        o[QStringLiteral("extra")] = QJsonObject::fromVariantMap(extra);
    o[QStringLiteral("enabled")] = enabled;
    return o;
}

DownloadLink *DownloadLink::fromJson(const QJsonObject &o)
{
    auto *l = new DownloadLink;
    l->id = o.value(QStringLiteral("id")).toString();
    if (l->id.isEmpty())
        l->id = newId();
    l->url = o.value(QStringLiteral("url")).toString();
    for (const QJsonValue &v : o.value(QStringLiteral("mirrors")).toArray())
        l->mirrors << v.toString();
    l->pluginId = o.value(QStringLiteral("plugin")).toString();
    l->name = o.value(QStringLiteral("name")).toString();
    l->size = qint64(o.value(QStringLiteral("size")).toDouble(-1));
    l->done = qint64(o.value(QStringLiteral("done")).toDouble(0));
    l->host = o.value(QStringLiteral("host")).toString();
    l->state = LinkState(o.value(QStringLiteral("state")).toInt(0));
    l->availability = Availability(o.value(QStringLiteral("availability")).toInt(0));
    l->status = o.value(QStringLiteral("status")).toString();
    l->comment = o.value(QStringLiteral("comment")).toString();
    l->filePath = o.value(QStringLiteral("filePath")).toString();
    l->extra = o.value(QStringLiteral("extra")).toObject().toVariantMap();
    l->enabled = o.value(QStringLiteral("enabled")).toBool(true);
    // Lo que estaba en marcha al cerrar queda detenido (se reanuda al iniciar)
    switch (l->state) {
    case LinkState::Resolving:
    case LinkState::WaitingUser:
    case LinkState::Downloading:
        l->state = LinkState::Paused;
        l->status = linkStateName(LinkState::Paused);
        break;
    case LinkState::Queued:
    case LinkState::Waiting:
        l->state = LinkState::Idle;
        l->status.clear();
        break;
    case LinkState::Extracting:
        l->state = LinkState::Finished;
        l->status = linkStateName(LinkState::Finished);
        break;
    default:
        break;
    }
    if (l->availability == Availability::Checking)
        l->availability = Availability::Unknown;
    return l;
}

FilePackage::~FilePackage()
{
    qDeleteAll(links);
}

qint64 FilePackage::totalSize() const
{
    qint64 total = 0;
    for (const DownloadLink *l : links) {
        if (!l->enabled)
            continue;
        if (l->size < 0)
            return -1;
        total += l->size;
    }
    return total;
}

qint64 FilePackage::totalDone() const
{
    qint64 total = 0;
    for (const DownloadLink *l : links)
        if (l->enabled)
            total += l->done;
    return total;
}

double FilePackage::totalSpeed() const
{
    double total = 0;
    for (const DownloadLink *l : links)
        total += l->speed;
    return total;
}

int FilePackage::activeConnections() const
{
    int total = 0;
    for (const DownloadLink *l : links)
        total += l->connections;
    return total;
}

bool FilePackage::isFinished() const
{
    bool any = false;
    for (const DownloadLink *l : links) {
        if (!l->enabled)
            continue;
        any = true;
        switch (l->state) {
        case LinkState::Finished:
        case LinkState::Skipped:
        case LinkState::Extracting:
        case LinkState::Extracted:
        case LinkState::ExtractFailed:
            break;
        default:
            return false;
        }
    }
    return any;
}

QJsonObject FilePackage::toJson() const
{
    QJsonObject o;
    o[QStringLiteral("id")] = id;
    o[QStringLiteral("name")] = name;
    o[QStringLiteral("folder")] = folder;
    if (!password.isEmpty())
        o[QStringLiteral("password")] = password;
    if (!comment.isEmpty())
        o[QStringLiteral("comment")] = comment;
    if (!status.isEmpty())
        o[QStringLiteral("status")] = status;
    o[QStringLiteral("extract")] = extract;
    o[QStringLiteral("expanded")] = expanded;
    o[QStringLiteral("finishedNotified")] = finishedNotified;
    QJsonArray arr;
    for (const DownloadLink *l : links)
        arr.append(l->toJson());
    o[QStringLiteral("links")] = arr;
    return o;
}

FilePackage *FilePackage::fromJson(const QJsonObject &o)
{
    auto *p = new FilePackage;
    p->id = o.value(QStringLiteral("id")).toString();
    if (p->id.isEmpty())
        p->id = newId();
    p->name = o.value(QStringLiteral("name")).toString();
    p->folder = o.value(QStringLiteral("folder")).toString();
    p->password = o.value(QStringLiteral("password")).toString();
    p->comment = o.value(QStringLiteral("comment")).toString();
    p->status = o.value(QStringLiteral("status")).toString();
    if (p->status == linkStateName(LinkState::Extracting))
        p->status.clear();
    p->extract = o.value(QStringLiteral("extract")).toBool(true);
    p->expanded = o.value(QStringLiteral("expanded")).toBool(false);
    p->finishedNotified = o.value(QStringLiteral("finishedNotified")).toBool(false);
    for (const QJsonValue &v : o.value(QStringLiteral("links")).toArray()) {
        DownloadLink *l = DownloadLink::fromJson(v.toObject());
        l->package = p;
        p->links << l;
    }
    return p;
}
