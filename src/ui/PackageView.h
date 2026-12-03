#pragma once

#include <QList>
#include <QWidget>

#include <functional>

class PackageModel;
class QMenu;
class QSortFilterProxyModel;
class QTreeView;
struct DownloadLink;
struct FilePackage;

// Árbol paquete -> enlaces con filtro por nombre, columnas que se pueden
// ocultar (clic derecho en la cabecera) y menú contextual definido por quien la usa.
class PackageView : public QWidget
{
    Q_OBJECT
public:
    PackageView(PackageModel *model, const QString &settingsKey, const QList<int> &hiddenByDefault, QWidget *parent = nullptr);
    ~PackageView() override;

    QTreeView *tree() const { return m_tree; }
    PackageModel *model() const { return m_model; }

    // Enlaces seleccionados; un paquete seleccionado cuenta con todos sus enlaces
    QList<DownloadLink *> selectedLinks() const;
    // Paquetes seleccionados directamente
    QList<FilePackage *> selectedPackages() const;
    // Paquetes seleccionados o que contienen algún enlace seleccionado
    QList<FilePackage *> touchedPackages() const;
    // Solo los enlaces seleccionados directamente (para mover dentro del paquete)
    QList<DownloadLink *> directlySelectedLinks() const;

    void setFilter(const QString &text);
    void setMenuBuilder(std::function<void(QMenu *menu)> builder) { m_menuBuilder = std::move(builder); }

Q_SIGNALS:
    void linkActivated(DownloadLink *link);
    void deletePressed();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void restoreExpansion();
    void saveHeader() const;

    PackageModel *m_model;
    QSortFilterProxyModel *m_proxy;
    QTreeView *m_tree;
    QString m_settingsKey;
    std::function<void(QMenu *)> m_menuBuilder;
};
