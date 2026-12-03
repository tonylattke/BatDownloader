#include "PackageModel.h"

#include "LinkUtils.h"
#include "ui/FaviconCache.h"

#include <QColor>
#include <QDir>
#include <QFont>
#include <QSet>

#include <algorithm>

PackageModel::PackageModel(QObject *parent)
    : QAbstractItemModel(parent)
{
    connect(FaviconCache::instance(), &FaviconCache::iconReady, this, [this] {
        // Un icono nuevo puede servir para muchas filas: se repinta la columna Servidor
        for (int row = 0; row < m_packages.size(); ++row) {
            const QModelIndex p = index(row, Host);
            Q_EMIT dataChanged(p, p);
            const int n = m_packages[row]->links.size();
            if (n > 0)
                Q_EMIT dataChanged(index(0, Host, index(row, 0)), index(n - 1, Host, index(row, 0)));
        }
    });
}

PackageModel::~PackageModel()
{
    qDeleteAll(m_packages);
}

QModelIndex PackageModel::index(int row, int column, const QModelIndex &parent) const
{
    if (row < 0 || column < 0 || column >= ColumnCount)
        return {};
    if (!parent.isValid()) {
        if (row >= m_packages.size())
            return {};
        return createIndex(row, column, nullptr);
    }
    if (parent.internalPointer() != nullptr || parent.row() >= m_packages.size())
        return {};
    FilePackage *p = m_packages.at(parent.row());
    if (row >= p->links.size())
        return {};
    return createIndex(row, column, p);
}

QModelIndex PackageModel::parent(const QModelIndex &child) const
{
    if (!child.isValid() || child.internalPointer() == nullptr)
        return {};
    auto *p = static_cast<FilePackage *>(child.internalPointer());
    const int row = m_packages.indexOf(p);
    return row < 0 ? QModelIndex() : createIndex(row, 0, nullptr);
}

int PackageModel::rowCount(const QModelIndex &parent) const
{
    if (!parent.isValid())
        return m_packages.size();
    if (parent.internalPointer() != nullptr || parent.column() != 0)
        return 0;
    return parent.row() < m_packages.size() ? m_packages.at(parent.row())->links.size() : 0;
}

int PackageModel::columnCount(const QModelIndex &) const
{
    return ColumnCount;
}

FilePackage *PackageModel::packageAt(const QModelIndex &index) const
{
    if (!index.isValid())
        return nullptr;
    if (index.internalPointer())
        return static_cast<FilePackage *>(index.internalPointer());
    return index.row() < m_packages.size() ? m_packages.at(index.row()) : nullptr;
}

DownloadLink *PackageModel::linkAt(const QModelIndex &index) const
{
    if (!index.isValid() || !index.internalPointer())
        return nullptr;
    auto *p = static_cast<FilePackage *>(index.internalPointer());
    return index.row() < p->links.size() ? p->links.at(index.row()) : nullptr;
}

QModelIndex PackageModel::indexOf(FilePackage *package, int column) const
{
    const int row = m_packages.indexOf(package);
    return row < 0 ? QModelIndex() : index(row, column);
}

QModelIndex PackageModel::indexOf(DownloadLink *link, int column) const
{
    if (!link || !link->package)
        return {};
    const int prow = m_packages.indexOf(link->package);
    const int row = link->package->links.indexOf(link);
    if (prow < 0 || row < 0)
        return {};
    return createIndex(row, column, link->package);
}

FilePackage *PackageModel::package(const QString &id) const
{
    for (FilePackage *p : m_packages)
        if (p->id == id)
            return p;
    return nullptr;
}

FilePackage *PackageModel::findPackage(const QString &name, const QString &folder) const
{
    for (FilePackage *p : m_packages)
        if (p->name == name && QDir::cleanPath(p->folder) == QDir::cleanPath(folder))
            return p;
    return nullptr;
}

QList<DownloadLink *> PackageModel::allLinks() const
{
    QList<DownloadLink *> out;
    for (FilePackage *p : m_packages)
        out += p->links;
    return out;
}

QString PackageModel::statusText(const FilePackage *p) const
{
    if (!p->status.isEmpty())
        return p->status;
    int finished = 0, downloading = 0, failed = 0, enabled = 0, waitingUser = 0;
    for (const DownloadLink *l : p->links) {
        if (!l->enabled)
            continue;
        ++enabled;
        switch (l->state) {
        case LinkState::Finished:
        case LinkState::Skipped:
        case LinkState::Extracted:
            ++finished;
            break;
        case LinkState::Downloading:
        case LinkState::Resolving:
            ++downloading;
            break;
        case LinkState::WaitingUser:
            ++waitingUser;
            break;
        case LinkState::Failed:
        case LinkState::Offline:
        case LinkState::ExtractFailed:
            ++failed;
            break;
        default:
            break;
        }
    }
    if (enabled == 0)
        return {};
    if (waitingUser)
        return linkStateName(LinkState::WaitingUser);
    if (downloading)
        return tr("Descargando %1 de %2").arg(downloading).arg(enabled);
    if (finished == enabled)
        return linkStateName(LinkState::Finished);
    if (failed)
        return tr("%1 con errores").arg(failed);
    if (finished)
        return tr("%1 de %2 terminados").arg(finished).arg(enabled);
    return {};
}

QVariant PackageModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid())
        return {};
    DownloadLink *l = linkAt(index);
    FilePackage *p = packageAt(index);
    if (!p)
        return {};
    const int col = index.column();

    if (role == IsPackageRole)
        return l == nullptr;
    if (role == StateRole)
        return l ? int(l->state) : -1;

    if (role == ProgressRole) {
        const qint64 size = l ? l->size : p->totalSize();
        const qint64 done = l ? l->done : p->totalDone();
        if (l && (l->state == LinkState::Finished || l->state == LinkState::Extracted || l->state == LinkState::Extracting
                  || l->state == LinkState::ExtractFailed))
            return 1000;
        if (!l && p->isFinished())
            return 1000;
        if (size <= 0)
            return -1;
        return int(qBound(qint64(0), done * 1000 / size, qint64(1000)));
    }

    if (role == Qt::DecorationRole && col == Host) {
        const QString host = l ? l->host : (p->links.isEmpty() ? QString() : p->links.first()->host);
        return host.isEmpty() ? QVariant() : QVariant(FaviconCache::instance()->icon(host));
    }

    if (role == Qt::ForegroundRole && col == Status) {
        LinkState s = l ? l->state : LinkState::Idle;
        if (!l) {
            if (p->status.startsWith(linkStateName(LinkState::ExtractFailed)) || p->status.contains(tr("CRC incorrecto")))
                s = LinkState::Failed;
            else if (p->isFinished())
                s = LinkState::Finished;
        }
        switch (s) {
        case LinkState::Failed:
        case LinkState::Offline:
        case LinkState::ExtractFailed:
            return QColor(0xe8, 0x6f, 0x6f);
        case LinkState::Finished:
        case LinkState::Extracted:
            return QColor(0x7e, 0xc6, 0x7a);
        case LinkState::WaitingUser:
            return QColor(0xf5, 0xc5, 0x42);
        default:
            return {};
        }
    }
    if (role == Qt::ForegroundRole && col == Avail && l) {
        if (l->availability == Availability::Online)
            return QColor(0x7e, 0xc6, 0x7a);
        if (l->availability == Availability::Offline)
            return QColor(0xe8, 0x6f, 0x6f);
        return {};
    }
    if (role == Qt::ForegroundRole && l && !l->enabled)
        return QColor(0x6c, 0x73, 0x82);

    if (role == Qt::FontRole && !l && col == Name) {
        QFont f;
        f.setBold(true);
        return f;
    }

    if (role == Qt::TextAlignmentRole) {
        switch (col) {
        case Size:
        case Speed:
        case Remaining:
        case Done:
        case Connection:
            return int(Qt::AlignRight | Qt::AlignVCenter);
        default:
            return {};
        }
    }

    if (role == Qt::ToolTipRole) {
        if (col == Name && l)
            return l->url;
        if (col == Status)
            return data(index, Qt::DisplayRole);
        return {};
    }

    if (role != Qt::DisplayRole && role != Qt::EditRole)
        return {};

    if (l) {
        switch (col) {
        case Name: return l->name;
        case Size: return l->size >= 0 ? LinkUtils::formatBytes(l->size) : QString();
        case Host: return l->host;
        case Connection: return l->connections > 0 ? QString::number(l->connections) : QString();
        case Status: return l->status.isEmpty() ? linkStateName(l->state) : l->status;
        case Speed: return LinkUtils::formatSpeed(l->speed);
        case Remaining: return l->state == LinkState::Downloading ? LinkUtils::formatEta(l->eta) : QString();
        case Done: return l->done > 0 ? LinkUtils::formatBytes(l->done) : QString();
        case Progress: return {};
        case SaveTo: return QDir::toNativeSeparators(p->folder);
        case Avail: return availabilityText(l->availability);
        case Comment: return l->comment;
        default: return {};
        }
    }

    switch (col) {
    case Name: return p->name;
    case Size: {
        const qint64 size = p->totalSize();
        return QStringLiteral("[%1] %2").arg(p->links.size()).arg(size >= 0 ? LinkUtils::formatBytes(size) : tr("Desconocido"));
    }
    case Host: {
        QSet<QString> hosts;
        for (const DownloadLink *x : p->links)
            hosts.insert(x->host);
        return hosts.size() == 1 ? *hosts.begin() : QString();
    }
    case Connection: {
        const int c = p->activeConnections();
        return c > 0 ? QString::number(c) : QString();
    }
    case Status: return statusText(p);
    case Speed: return LinkUtils::formatSpeed(p->totalSpeed());
    case Remaining: {
        const double speed = p->totalSpeed();
        const qint64 size = p->totalSize();
        if (speed <= 0 || size < 0)
            return {};
        return LinkUtils::formatEta(qint64((size - p->totalDone()) / speed));
    }
    case Done: {
        const qint64 done = p->totalDone();
        return done > 0 ? LinkUtils::formatBytes(done) : QString();
    }
    case SaveTo: return QDir::toNativeSeparators(p->folder);
    case Avail: {
        int online = 0;
        for (const DownloadLink *x : p->links)
            if (x->availability == Availability::Online || x->availability == Availability::NeedsBrowser)
                ++online;
        return tr("%1/%2 en línea").arg(online).arg(p->links.size());
    }
    case Comment: return p->comment;
    default: return {};
    }
}

QVariant PackageModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (orientation != Qt::Horizontal || role != Qt::DisplayRole)
        return {};
    switch (section) {
    case Name: return tr("Nombre");
    case Size: return tr("Tamaño");
    case Host: return tr("Servidor");
    case Connection: return tr("Conexión");
    case Status: return tr("Estado");
    case Speed: return tr("Velocidad");
    case Remaining: return tr("Restante");
    case Done: return tr("Bytes descargados");
    case Progress: return tr("Progreso");
    case SaveTo: return tr("Guardar en");
    case Avail: return tr("Disponibilidad");
    case Comment: return tr("Comentario");
    default: return {};
    }
}

Qt::ItemFlags PackageModel::flags(const QModelIndex &index) const
{
    if (!index.isValid())
        return Qt::NoItemFlags;
    Qt::ItemFlags f = Qt::ItemIsEnabled | Qt::ItemIsSelectable;
    if (index.column() == Name || index.column() == Comment)
        f |= Qt::ItemIsEditable;
    return f;
}

bool PackageModel::setData(const QModelIndex &index, const QVariant &value, int role)
{
    if (role != Qt::EditRole || !index.isValid())
        return false;
    DownloadLink *l = linkAt(index);
    FilePackage *p = packageAt(index);
    const QString text = value.toString();
    if (index.column() == Name) {
        const QString clean = LinkUtils::sanitizeFileName(text);
        if (clean.isEmpty())
            return false;
        if (l) {
            // Con la descarga empezada el archivo ya tiene nombre en disco
            if (l->done > 0 && l->state != LinkState::Idle)
                return false;
            l->name = clean;
        } else {
            p->name = clean;
        }
    } else if (index.column() == Comment) {
        if (l)
            l->comment = text;
        else
            p->comment = text;
    } else {
        return false;
    }
    Q_EMIT dataChanged(index, index);
    Q_EMIT structureChanged();
    return true;
}

void PackageModel::addPackage(FilePackage *package, int row)
{
    if (row < 0 || row > m_packages.size())
        row = m_packages.size();
    beginInsertRows({}, row, row);
    m_packages.insert(row, package);
    for (DownloadLink *l : std::as_const(package->links)) {
        l->package = package;
        m_links.insert(l->id, l);
    }
    endInsertRows();
    Q_EMIT structureChanged();
}

void PackageModel::addLinks(FilePackage *package, const QList<DownloadLink *> &links)
{
    const int prow = m_packages.indexOf(package);
    if (prow < 0 || links.isEmpty())
        return;
    const int first = package->links.size();
    beginInsertRows(index(prow, 0), first, first + links.size() - 1);
    for (DownloadLink *l : links) {
        l->package = package;
        package->links << l;
        m_links.insert(l->id, l);
    }
    endInsertRows();
    packageChanged(package);
    Q_EMIT structureChanged();
}

void PackageModel::removeLinks(const QList<DownloadLink *> &links)
{
    QList<FilePackage *> emptied;
    for (DownloadLink *l : links) {
        FilePackage *p = l->package;
        const int prow = m_packages.indexOf(p);
        if (prow < 0)
            continue;
        const int row = p->links.indexOf(l);
        if (row < 0)
            continue;
        beginRemoveRows(index(prow, 0), row, row);
        p->links.removeAt(row);
        m_links.remove(l->id);
        endRemoveRows();
        delete l;
        if (p->links.isEmpty())
            emptied << p;
        else
            packageChanged(p);
    }
    if (!emptied.isEmpty())
        removePackages(emptied);
    Q_EMIT structureChanged();
}

void PackageModel::removePackages(const QList<FilePackage *> &packages)
{
    const QList<FilePackage *> taken = takePackages(packages);
    qDeleteAll(taken);
}

QList<FilePackage *> PackageModel::takePackages(const QList<FilePackage *> &packages)
{
    QList<FilePackage *> taken;
    for (FilePackage *p : packages) {
        const int row = m_packages.indexOf(p);
        if (row < 0)
            continue;
        beginRemoveRows({}, row, row);
        m_packages.removeAt(row);
        for (DownloadLink *l : std::as_const(p->links))
            m_links.remove(l->id);
        endRemoveRows();
        taken << p;
    }
    if (!taken.isEmpty())
        Q_EMIT structureChanged();
    return taken;
}

namespace {
// Mueve los elementos seleccionados de una lista manteniendo su orden relativo
template<typename T>
void moveInList(QList<T *> &list, const QList<T *> &selected, PackageModel::MoveMode mode)
{
    QSet<T *> sel(selected.begin(), selected.end());
    if (sel.isEmpty())
        return;
    switch (mode) {
    case PackageModel::Top:
    case PackageModel::Bottom: {
        QList<T *> chosen, rest;
        for (T *x : std::as_const(list))
            (sel.contains(x) ? chosen : rest) << x;
        list = mode == PackageModel::Top ? chosen + rest : rest + chosen;
        break;
    }
    case PackageModel::Up:
        for (int i = 1; i < list.size(); ++i)
            if (sel.contains(list[i]) && !sel.contains(list[i - 1]))
                list.swapItemsAt(i, i - 1);
        break;
    case PackageModel::Down:
        for (int i = list.size() - 2; i >= 0; --i)
            if (sel.contains(list[i]) && !sel.contains(list[i + 1]))
                list.swapItemsAt(i, i + 1);
        break;
    }
}
} // namespace

void PackageModel::moveItems(const QList<FilePackage *> &packages, const QList<DownloadLink *> &links, MoveMode mode)
{
    beginResetModel();
    moveInList(m_packages, packages, mode);
    QHash<FilePackage *, QList<DownloadLink *>> byPackage;
    for (DownloadLink *l : links)
        byPackage[l->package] << l;
    for (auto it = byPackage.begin(); it != byPackage.end(); ++it)
        moveInList(it.key()->links, it.value(), mode);
    endResetModel();
    Q_EMIT structureChanged();
}

void PackageModel::clear()
{
    beginResetModel();
    qDeleteAll(m_packages);
    m_packages.clear();
    m_links.clear();
    endResetModel();
    Q_EMIT structureChanged();
}

void PackageModel::linkChanged(DownloadLink *link)
{
    const QModelIndex first = indexOf(link, 0);
    if (!first.isValid())
        return;
    Q_EMIT dataChanged(first, indexOf(link, ColumnCount - 1));
    packageChanged(link->package);
}

void PackageModel::packageChanged(FilePackage *package)
{
    const QModelIndex first = indexOf(package, 0);
    if (first.isValid())
        Q_EMIT dataChanged(first, indexOf(package, ColumnCount - 1));
}

void PackageModel::refreshAll()
{
    if (m_packages.isEmpty())
        return;
    Q_EMIT dataChanged(index(0, 0), index(m_packages.size() - 1, ColumnCount - 1));
    for (int row = 0; row < m_packages.size(); ++row) {
        const int n = m_packages[row]->links.size();
        if (n > 0)
            Q_EMIT dataChanged(index(0, 0, index(row, 0)), index(n - 1, ColumnCount - 1, index(row, 0)));
    }
}
