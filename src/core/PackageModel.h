#pragma once

#include "DownloadLink.h"

#include <QAbstractItemModel>
#include <QHash>

// Árbol paquete -> enlaces. Lo usan la lista de Descargas y el Capturador de Enlaces.
// El modelo es dueño de los paquetes y enlaces.
class PackageModel : public QAbstractItemModel
{
    Q_OBJECT
public:
    enum Column {
        Name,
        Size,
        Host,
        Connection,
        Status,
        Speed,
        Remaining,
        Done,
        Progress,
        SaveTo,
        Avail,
        Comment,
        ColumnCount
    };
    enum Role {
        ProgressRole = Qt::UserRole + 1, // 0..1000 o -1 si es desconocido
        IsPackageRole,
        StateRole,
    };
    enum MoveMode { Top, Up, Down, Bottom };

    explicit PackageModel(QObject *parent = nullptr);
    ~PackageModel() override;

    // QAbstractItemModel
    QModelIndex index(int row, int column, const QModelIndex &parent = {}) const override;
    QModelIndex parent(const QModelIndex &child) const override;
    int rowCount(const QModelIndex &parent = {}) const override;
    int columnCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role = Qt::DisplayRole) const override;
    Qt::ItemFlags flags(const QModelIndex &index) const override;
    bool setData(const QModelIndex &index, const QVariant &value, int role = Qt::EditRole) override;

    const QList<FilePackage *> &packages() const { return m_packages; }
    FilePackage *packageAt(const QModelIndex &index) const;   // paquete de la fila o del enlace
    DownloadLink *linkAt(const QModelIndex &index) const;     // nullptr si es un paquete
    QModelIndex indexOf(FilePackage *package, int column = 0) const;
    QModelIndex indexOf(DownloadLink *link, int column = 0) const;

    DownloadLink *link(const QString &id) const { return m_links.value(id); }
    FilePackage *package(const QString &id) const;
    FilePackage *findPackage(const QString &name, const QString &folder) const;
    QList<DownloadLink *> allLinks() const;

    // Estructura
    void addPackage(FilePackage *package, int row = -1);      // toma posesión
    void addLinks(FilePackage *package, const QList<DownloadLink *> &links); // toma posesión
    void removeLinks(const QList<DownloadLink *> &links);      // borra los paquetes que queden vacíos
    void removePackages(const QList<FilePackage *> &packages);
    QList<FilePackage *> takePackages(const QList<FilePackage *> &packages); // los quita sin borrarlos
    void moveItems(const QList<FilePackage *> &packages, const QList<DownloadLink *> &links, MoveMode mode);
    void clear();

    // Avisos de cambios en los datos
    void linkChanged(DownloadLink *link);
    void packageChanged(FilePackage *package);
    void refreshAll();

Q_SIGNALS:
    void structureChanged(); // para guardar la lista

private:
    QString statusText(const FilePackage *p) const;
    QList<FilePackage *> m_packages;
    QHash<QString, DownloadLink *> m_links;
};
